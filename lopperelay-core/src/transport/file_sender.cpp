#include "transport/file_sender.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#include "crypto/sha256.h"
#include "util/path.h"

namespace fs = std::filesystem;

namespace lopperelay {
namespace transport {
namespace {

SendResult Fail(SendResult result, const std::string& error)
{
    result.ok = false;
    result.error = error;
    return result;
}

}  // namespace

SendResult SendFile(link::IPeerSession& session,
                    const std::string& jobId,
                    const std::string& path,
                    const std::string& name,
                    const std::atomic<bool>& cancel,
                    const SendProgress& progress,
                    const AckWaiter& waitAck,
                    const PermitWaiter& waitPermit)
{
    SendResult result;
    result.ok = false;

    std::error_code ec;
    const fs::path source = util::PathFromUtf8(path);
    if (!fs::is_regular_file(source, ec)) return Fail(result, "文件不存在或不是普通文件");

    const std::uint64_t total = static_cast<std::uint64_t>(fs::file_size(source, ec));
    if (ec) return Fail(result, "读不到文件大小");

    std::ifstream in(source, std::ios::binary);
    if (!in) return Fail(result, "打不开文件");

    FileOffer offer;
    offer.id = jobId;
    // 传文件夹时调用方会给 "文件夹/子目录/文件"：对端据此建出同样的目录树
    offer.name = name.empty() ? util::PathToUtf8(source.filename()) : name;
    offer.size = total;

    std::string message;

    // 共享组：先问一句"能不能发"，对方同意了才真的推数据。
    // 免确认的组（自建组）不传 waitPermit，直接走下面的 Offer。
    if (waitPermit) {
        if (!EncodeRequest(offer, &message) || !session.Send(message)) {
            return Fail(result, "对端连接已断（发送请求失败）");
        }
        const AckResult permit = waitPermit(jobId, 30000);
        if (!permit.ok) {
            return Fail(result, permit.reason.empty() ? "对方没有同意接收" : permit.reason);
        }
    }

    if (!EncodeOffer(offer, &message) || !session.Send(message)) {
        return Fail(result, "对端连接已断（发送文件信息失败）");
    }

    crypto::Sha256Stream hash;
    std::vector<char> buffer(kDataChunk);
    std::uint64_t offset = 0;

    while (offset < total) {
        if (cancel.load()) {
            // 告诉对端别等了，它会把半截临时文件删掉
            std::string abort;
            if (EncodeAbort(jobId, "发送方取消", &abort)) session.Send(abort);
            result.canceled = true;
            result.error = "已取消";
            result.sent = offset;
            return result;
        }

        const std::size_t want =
            static_cast<std::size_t>(std::min<std::uint64_t>(kDataChunk, total - offset));
        in.read(buffer.data(), static_cast<std::streamsize>(want));
        const std::streamsize got = in.gcount();
        if (got <= 0) return Fail(result, "读文件失败");

        hash.Update(buffer.data(), static_cast<std::size_t>(got));
        if (!EncodeData(jobId, offset, buffer.data(), static_cast<std::size_t>(got), &message) ||
            !session.Send(message)) {
            result.sent = offset;
            return Fail(result, "对端连接已断（传输中断）");
        }

        offset += static_cast<std::uint64_t>(got);
        result.sent = offset;
        if (progress) progress(offset, total);
    }

    std::uint8_t digest[32] = {0};
    hash.Final(digest);
    if (!EncodeEnd(jobId, digest, &message) || !session.Send(message)) {
        return Fail(result, "对端连接已断（发送结束标记失败）");
    }

    // 等对端确认"我收到了、而且校验通过"。
    // 不等的话，磁盘满、校验失败这些事发送方一无所知，进度条会显示成功而文件不在。
    const AckResult ack = waitAck ? waitAck(jobId, 30000) : AckResult();
    if (!ack.ok) {
        return Fail(result, ack.reason.empty() ? "对端在 30 秒内没有回执" : ack.reason);
    }

    result.ok = true;
    return result;
}

}  // namespace transport
}  // namespace lopperelay
