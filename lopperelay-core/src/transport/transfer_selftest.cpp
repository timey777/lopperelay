#include "transport/transfer_selftest.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "link/peer_session.h"
#include "transport/clipboard_sync.h"
#include "transport/mic_bridge.h"
#include "transport/file_receiver.h"
#include "transport/ulaw.h"
#include "format/transfer_rows.h"
#include "transport/transfer_service.h"
#include "transport/wire.h"
#include "util/path.h"

namespace fs = std::filesystem;

namespace lopperelay {
namespace transport {
namespace {

bool Fail(std::string* report, const std::string& message)
{
    if (report) *report = "传输自检：" + message;
    return false;
}

bool TestWire(std::string* report)
{
    FileOffer offer;
    offer.id = "j0001";
    offer.name = "报告 final.pdf";
    offer.size = 1234567;

    std::string message;
    if (!EncodeOffer(offer, &message)) return Fail(report, "Offer 编不出来");
    FileOffer back;
    if (!DecodeOffer(message, &back)) return Fail(report, "Offer 解不回来");
    if (back.id != offer.id || back.name != offer.name || back.size != offer.size) {
        return Fail(report, "Offer 过一趟变了");
    }

    const std::string chunk = std::string("hello\0world", 11);  // 故意带 0 字节
    if (!EncodeData("j0001", 65536, chunk.data(), chunk.size(), &message)) {
        return Fail(report, "Data 编不出来");
    }
    std::string id, data;
    std::uint64_t offset = 0;
    if (!DecodeData(message, &id, &offset, &data)) return Fail(report, "Data 解不回来");
    if (id != "j0001" || offset != 65536 || data != chunk) return Fail(report, "Data 过一趟变了");

    std::uint8_t digest[32];
    for (int i = 0; i < 32; ++i) digest[i] = static_cast<std::uint8_t>(i * 7);
    if (!EncodeEnd("j0001", digest, &message)) return Fail(report, "End 编不出来");
    std::string endId;
    std::uint8_t endDigest[32] = {0};
    if (!DecodeEnd(message, &endId, endDigest)) return Fail(report, "End 解不回来");
    for (int i = 0; i < 32; ++i) {
        if (endDigest[i] != digest[i]) return Fail(report, "End 的摘要过一趟变了");
    }

    // Request 与 Offer 负载相同但类型不同：两边都要能解，且不能被当成对方
    if (!EncodeRequest(offer, &message)) return Fail(report, "Request 编不出来");
    FileOffer reqBack;
    if (!DecodeRequest(message, &reqBack)) return Fail(report, "Request 解不回来");
    if (DecodeOffer(message, &reqBack)) return Fail(report, "Request 被当成了 Offer");
    if (reqBack.id != offer.id || reqBack.name != offer.name || reqBack.size != offer.size) {
        return Fail(report, "Request 过一趟变了");
    }

    if (!EncodePermit("j0001", false, "暂时不方便", &message)) return Fail(report, "Permit 编不出来");
    std::string permitId, permitReason;
    bool permitOk = true;
    if (!DecodePermit(message, &permitId, &permitOk, &permitReason)) {
        return Fail(report, "Permit 解不回来");
    }
    if (permitOk || permitReason != "暂时不方便" || permitId != "j0001") {
        return Fail(report, "Permit 的拒绝原因丢了");
    }

    if (!EncodeAck("j0001", false, "磁盘满", &message)) return Fail(report, "Ack 编不出来");
    std::string ackId, reason;
    bool ok = true;
    if (!DecodeAck(message, &ackId, &ok, &reason)) return Fail(report, "Ack 解不回来");
    if (ok || reason != "磁盘满") return Fail(report, "Ack 的失败原因丢了");

    ClipMessage clip;
    clip.kind = ClipKind::Link;
    clip.text = "https://example.com/a?b=1";
    if (!EncodeClip(clip, &message)) return Fail(report, "Clip 编不出来");
    ClipMessage clipBack;
    if (!DecodeClip(message, &clipBack)) return Fail(report, "Clip 解不回来");
    if (clipBack.kind != ClipKind::Link || clipBack.text != clip.text) {
        return Fail(report, "Clip 过一趟变了");
    }
    return true;
}

bool TestSafeFileName(std::string* report)
{
    // 目标不是"变成某个好看的字符串"，而是"绝不能带路径分隔符、不能以点开头"
    const std::string escaped = SafeFileName("../../etc/passwd");
    if (escaped.find('/') != std::string::npos || escaped.find('\\') != std::string::npos) {
        return Fail(report, "路径分隔符没削掉：" + escaped);
    }
    if (!escaped.empty() && escaped[0] == '.') {
        return Fail(report, "处理完还是以点开头：" + escaped);
    }
    // 注意：不要求消掉所有的点。"/" 被换成下划线之后，".." 已经只是一串普通字符，
    // 它不再有任何"上一级目录"的含义 —— 真正的危险是分隔符，不是点。
    if (SafeFileName("a/b\\c:d.txt") != "a_b_c_d.txt") {
        return Fail(report, "非法字符没替换：" + SafeFileName("a/b\\c:d.txt"));
    }
    if (SafeFileName("..").empty()) return Fail(report, "全点名字没兜底");
    if (SafeFileName("").empty()) return Fail(report, "空名字没兜底");
    return true;
}

std::string MakeTempDir(const char* tag);
bool WritePatternFile(const std::string& path, std::size_t bytes);

bool TestSafeRelativePath(std::string* report)
{    // 传文件夹：结构要留住，越界/盘符要削掉
    if (SafeRelativePath("folder/sub/file.txt") != "folder/sub/file.txt") {
        return Fail(report, "目录结构没保留");
    }
    const std::string escape = SafeRelativePath("../../etc/passwd");
    if (!escape.empty() && escape[0] == '/') return Fail(report, "绝对路径没削：" + escape);
    if (escape.find("..") != std::string::npos) return Fail(report, "上跳段没削：" + escape);
    if (escape.find('\\') != std::string::npos || escape.find(':') != std::string::npos) {
        return Fail(report, "非法字符没处理：" + escape);
    }
    if (SafeRelativePath("C:\\Windows\\x.txt").find(':') != std::string::npos) {
        return Fail(report, "盘符没削");
    }
    if (SafeRelativePath("").empty()) return Fail(report, "空路径没兜底");
    return true;
}

bool TestDirectoryEnqueue(std::string* report)
{
    const std::string dir = MakeTempDir("dir-enqueue");
    const fs::path root = util::PathFromUtf8(dir);
    std::error_code ec;
    fs::create_directories(root / "sub", ec);
    if (!WritePatternFile(util::PathToUtf8(root / "top.txt"), 16) ||
        !WritePatternFile(util::PathToUtf8(root / "sub" / "inner.txt"), 16)) {
        return Fail(report, "写测试文件失败");
    }

    TransferService service;
    const std::string id = service.Enqueue(dir, "peer-dir", "设备");
    if (id.empty()) return Fail(report, "目录入队返回空 id");

    const auto jobs = service.jobs();
    if (jobs.size() != 2) {
        return Fail(report, "目录里的文件数不对：" + std::to_string(jobs.size()));
    }
    const std::string folder = util::PathToUtf8(root.filename());
    bool hasTop = false, hasInner = false;
    for (const auto& job : jobs) {
        if (job.fileName == folder + "/top.txt") hasTop = true;
        if (job.fileName == folder + "/sub/inner.txt") hasInner = true;
    }
    if (!hasTop || !hasInner) return Fail(report, "相对路径没带上目录名");
    // 发送那一侧直接用 job.fileName 当 FileOffer.name（见 TakeNext / SendFile），
    // 所以上面两条断言成立就说明对端能拿到带目录的名字。
    fs::remove_all(root, ec);
    return true;
}

std::string MakeTempDir(const char* tag)
{
    const fs::path base = fs::temp_directory_path() / "lopperelay-selftest";
    std::error_code ec;
    fs::create_directories(base, ec);
    const fs::path dir = base / (std::string(tag) + "-" + std::to_string(TransferJob::nowMs()));
    fs::create_directories(dir, ec);
    return util::PathToUtf8(dir);
}

bool WritePatternFile(const std::string& path, std::size_t bytes)
{
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    // 有规律的字节：出问题时能一眼看出错在第几块
    std::vector<char> buffer(1024);
    for (std::size_t written = 0; written < bytes;) {
        const std::size_t take = (bytes - written < buffer.size()) ? (bytes - written) : buffer.size();
        for (std::size_t i = 0; i < take; ++i) {
            buffer[i] = static_cast<char>((written + i) * 31 % 251);
        }
        out.write(buffer.data(), static_cast<std::streamsize>(take));
        written += take;
    }
    return out.good();
}

// 真正的端到端：两个 TransferService + 一对内存会话，
// 走完 排队 → 分块发送 → 收端落盘 → 校验 → 回执 → 双方都标 Done
bool TestEndToEnd(std::string* report)
{
    const std::string outDir = MakeTempDir("out");
    const std::string inDir = MakeTempDir("in");
    const std::string source = util::PathToUtf8(util::PathFromUtf8(outDir) / "payload.bin");
    const std::size_t size = 300u * 1024u + 7u;  // 不是 64 KiB 的整数倍，专挑边界
    if (!WritePatternFile(source, size)) return Fail(report, "造测试文件失败");

    link::PeerCard cardA;
    cardA.id = "id-a";
    cardA.name = "笔记本";
    cardA.tag = "TAG";
    link::PeerCard cardB;
    cardB.id = "id-b";
    cardB.name = "我的手机";
    cardB.tag = "TAG";

    std::shared_ptr<link::SessionChannel> sessionB;
    std::shared_ptr<link::IPeerSession> sessionA =
        link::MakeMemorySessionPair(cardB, cardA, &sessionB);

    TransferService sender;
    TransferService::Config senderConfig;
    senderConfig.inboxDir = outDir;
    sender.Configure(senderConfig);

    TransferService receiver;
    TransferService::Config receiverConfig;
    receiverConfig.inboxDir = inDir;
    receiver.Configure(receiverConfig);

    sender.AttachSessionForTest(sessionA);
    receiver.AttachSessionForTest(sessionB);

    const std::string jobId = sender.Enqueue(source, "id-b", "我的手机");
    if (jobId.empty()) return Fail(report, "入队失败");

    // 等两边都到终态（最多 8 秒）
    const long long deadline = TransferJob::nowMs() + 8000;
    bool senderDone = false;
    bool receiverDone = false;
    while (TransferJob::nowMs() < deadline) {
        for (const TransferJob& job : sender.jobs()) {
            if (job.id == jobId && job.state == TransferState::Done) senderDone = true;
        }
        for (const TransferJob& job : receiver.jobs()) {
            if (job.id == jobId && job.state == TransferState::Done) receiverDone = true;
        }
        if (senderDone && receiverDone) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    if (!senderDone || !receiverDone) {
        std::string detail;
        for (const TransferJob& job : sender.jobs()) {
            detail += " [发" + job.fileName + ":" + std::to_string(job.percent()) + "%]";
        }
        for (const TransferJob& job : receiver.jobs()) {
            detail += " [收" + job.fileName + ":" + std::to_string(job.percent()) + "%]";
        }
        return Fail(report, "端到端没完成（发=" + std::to_string(senderDone) +
                                " 收=" + std::to_string(receiverDone) + "）" + detail);
    }

    // 落盘位置和内容
    std::string received;
    for (const TransferJob& job : receiver.jobs()) {
        if (job.id == jobId) received = job.path;
    }
    if (received.empty()) return Fail(report, "收端没有给出落盘路径");

    std::ifstream a(source, std::ios::binary);
    std::ifstream b(received, std::ios::binary);
    if (!b) return Fail(report, "收件箱里没有文件：" + received);
    const std::string contentA((std::istreambuf_iterator<char>(a)), std::istreambuf_iterator<char>());
    const std::string contentB((std::istreambuf_iterator<char>(b)), std::istreambuf_iterator<char>());
    if (contentA != contentB) return Fail(report, "收到的字节和源文件不一致");

    // 收件箱里不能留下临时文件
    for (const auto& entry : fs::directory_iterator(inDir)) {
        const std::string name = entry.path().filename().string();
        if (name.size() > 5 && name.compare(name.size() - 5, 5, ".part") == 0) {
            return Fail(report, "收件箱里遗留了临时文件：" + name);
        }
    }
    return true;
}

// 传文件夹的端到端：发送端以「目录名/子路径」入队，接收端必须建出同样的目录树
bool TestDirectoryEndToEnd(std::string* report)
{
    const std::string outDir = MakeTempDir("dirsnd");
    const std::string inDir = MakeTempDir("dirrcv");

    const fs::path pack = util::PathFromUtf8(outDir) / "pack";
    std::error_code ec;
    fs::create_directories(pack / "sub", ec);
    if (!WritePatternFile(util::PathToUtf8(pack / "top.txt"), 1024) ||
        !WritePatternFile(util::PathToUtf8(pack / "sub" / "inner.txt"), 2048)) {
        return Fail(report, "造目录测试文件失败");
    }

    link::PeerCard cardA;
    cardA.id = "id-a";
    cardA.name = "笔记本";
    cardA.tag = "TAG";
    link::PeerCard cardB;
    cardB.id = "id-b";
    cardB.name = "我的手机";
    cardB.tag = "TAG";

    std::shared_ptr<link::SessionChannel> sessionB;
    std::shared_ptr<link::IPeerSession> sessionA =
        link::MakeMemorySessionPair(cardB, cardA, &sessionB);

    TransferService sender;
    TransferService::Config senderConfig;
    senderConfig.inboxDir = outDir;
    sender.Configure(senderConfig);

    TransferService receiver;
    TransferService::Config receiverConfig;
    receiverConfig.inboxDir = inDir;
    receiver.Configure(receiverConfig);

    sender.AttachSessionForTest(sessionA);
    receiver.AttachSessionForTest(sessionB);

    if (sender.Enqueue(util::PathToUtf8(pack), "id-b", "我的手机").empty()) {
        return Fail(report, "目录入队失败");
    }

    const long long deadline = TransferJob::nowMs() + 10000;
    while (TransferJob::nowMs() < deadline) {
        int done = 0;
        for (const TransferJob& job : receiver.jobs()) {
            if (job.state == TransferState::Done) ++done;
        }
        if (done >= 2) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    // 接收端必须按原名建出 pack/ 与 pack/sub/
    const fs::path gotTop = util::PathFromUtf8(inDir) / "pack" / "top.txt";
    const fs::path gotInner = util::PathFromUtf8(inDir) / "pack" / "sub" / "inner.txt";
    if (!fs::exists(gotTop, ec) || !fs::exists(gotInner, ec)) {
        return Fail(report, "接收端没按目录结构创建文件夹");
    }
    if (fs::file_size(gotTop, ec) != 1024 || fs::file_size(gotInner, ec) != 2048) {
        return Fail(report, "接收文件大小不对");
    }
    fs::remove_all(util::PathFromUtf8(outDir), ec);
    fs::remove_all(util::PathFromUtf8(inDir), ec);
    return true;
}

// 校验和不一致必须被拒，而且文件不能以正名留在收件箱
bool TestDigestMismatch(std::string* report)
{
    const std::string inDir = MakeTempDir("bad");
    FileReceiver receiver(inDir);

    FileOffer offer;
    offer.id = "jbad";
    offer.name = "broken.bin";
    offer.size = 5;
    std::string reason;
    if (!receiver.Begin(offer, &reason)) return Fail(report, "Begin 失败：" + reason);
    if (!receiver.Write("jbad", 0, "hello", 5, &reason)) return Fail(report, "Write 失败：" + reason);

    std::uint8_t wrong[32];
    for (int i = 0; i < 32; ++i) wrong[i] = 0xAB;
    std::string finalPath;
    if (receiver.Finish("jbad", wrong, &finalPath, &reason)) {
        return Fail(report, "摘要不对却被当成功收了");
    }
    if (fs::exists(util::PathFromUtf8(inDir) / "broken.bin")) {
        return Fail(report, "校验失败的文件还是以正名落盘了");
    }
    return true;
}

// 偏移不连续必须当场拒绝（不能"跳过这段继续写"）
bool TestDiscontinuousOffset(std::string* report)
{
    const std::string inDir = MakeTempDir("hole");
    FileReceiver receiver(inDir);

    FileOffer offer;
    offer.id = "jhole";
    offer.name = "hole.bin";
    offer.size = 100;
    std::string reason;
    if (!receiver.Begin(offer, &reason)) return Fail(report, "Begin 失败");
    if (!receiver.Write("jhole", 0, "0123456789", 10, &reason)) return Fail(report, "首块写失败");
    if (receiver.Write("jhole", 50, "xxxxx", 5, &reason)) {
        return Fail(report, "中间缺了 40 字节却接受了");
    }
    receiver.Abort("jhole");
    return true;
}

bool TestClipKind(std::string* report)
{
    if (ClassifyText("https://a.b/c") != ClipKind::Link) return Fail(report, "https 没认成链接");
    if (ClassifyText("http://a.b") != ClipKind::Link) return Fail(report, "http 没认成链接");
    if (ClassifyText("看看这个 https://a.b") != ClipKind::Text) {
        return Fail(report, "不以 http 开头的被误判成链接");
    }
    return true;
}

// 手动发送（界面输入框）的两条硬约定：
//   1. manual 标记要能过线上往返，且老版本发来的消息（没有这个字节）必须解成 false；
//   2. 同步开关关着的接收端也要收下它、记进历史 —— 否则手机点"发送"对方一片安静。
bool TestManualClip(std::string* report)
{
    ClipMessage in;
    in.kind = ClipKind::Text;
    in.text = "一段代码";
    in.manual = true;

    std::string encoded;
    if (!EncodeClip(in, &encoded)) return Fail(report, "剪贴板消息编码失败");
    ClipMessage out;
    if (!DecodeClip(encoded, &out)) return Fail(report, "剪贴板消息解码失败");
    if (out.text != in.text || out.kind != in.kind || !out.manual) {
        return Fail(report, "manual 标记没能往返");
    }

    // 老格式：末尾没有 manual 字节，解出来必须是普通自动同步
    const std::string legacy = encoded.substr(0, encoded.size() - 1);
    ClipMessage old;
    if (!DecodeClip(legacy, &old) || old.text != in.text) {
        return Fail(report, "老格式剪贴板消息解不出来");
    }
    if (old.manual) return Fail(report, "老格式被当成了手动发送");

    ClipboardSync sync(nullptr, std::unique_ptr<IClipboard>());
    sync.SetEnabled(false);

    ClipMessage autoClip;
    autoClip.text = "自动同步的内容";
    sync.ApplyRemote(autoClip, "pc");
    if (!sync.history().entries().empty()) {
        return Fail(report, "同步关着还收下了自动同步的剪贴板");
    }

    ClipMessage manual;
    manual.text = "手动发的内容";
    manual.manual = true;
    sync.ApplyRemote(manual, "手机");
    const auto items = sync.history().entries();
    if (items.size() != 1 || items[0].text != "手动发的内容") {
        return Fail(report, "同步关着时手动发送的文字没进历史");
    }
    return true;
}

// 手机 → 桌面整条链路：发送端 SendText，接收端同步开关**关着**（共享组默认就是关）
// 也必须收到并记进历史。这是"输入框发文字"的全部价值，钉死在这里，
// 否则改 `ApplyRemote` 的开关判断时没人会发现手机点"发送"对面一片安静。
bool TestManualClipEndToEnd(std::string* report)
{
    const std::string outDir = MakeTempDir("clipsnd");
    const std::string inDir = MakeTempDir("cliprcv");

    link::PeerCard cardA;
    cardA.id = "id-a";
    cardA.name = "手机";
    cardA.tag = "TAG";
    link::PeerCard cardB;
    cardB.id = "id-b";
    cardB.name = "笔记本";
    cardB.tag = "TAG";

    std::shared_ptr<link::SessionChannel> sessionB;
    std::shared_ptr<link::IPeerSession> sessionA =
        link::MakeMemorySessionPair(cardB, cardA, &sessionB);

    TransferService sender;
    TransferService::Config senderConfig;
    senderConfig.inboxDir = outDir;
    sender.Configure(senderConfig);

    TransferService receiver;
    TransferService::Config receiverConfig;
    receiverConfig.inboxDir = inDir;
    receiver.Configure(receiverConfig);

    sender.AttachSessionForTest(sessionA);
    receiver.AttachSessionForTest(sessionB);

    ClipboardSync receiverClip(&receiver, std::unique_ptr<IClipboard>());
    receiverClip.SetEnabled(false);   // 共享组默认：不同步剪贴板
    receiver.SetOnClip([&receiverClip](const ClipMessage& clip, const std::string& from) {
        receiverClip.ApplyRemote(clip, from);
    });

    ClipboardSync senderClip(&sender, std::unique_ptr<IClipboard>());
    if (senderClip.SendText("手机敲的一段话") != 1) {
        return Fail(report, "手动文字没发给唯一一台在线设备");
    }

    const long long deadline = TransferJob::nowMs() + 5000;
    while (TransferJob::nowMs() < deadline && receiverClip.history().entries().empty()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
    }
    // 回调捕获了栈上的 receiverClip：断开再让它析构，别留悬空引用
    receiver.SetOnClip(TransferService::ClipHandler());
    const auto items = receiverClip.history().entries();

    std::error_code ec;
    fs::remove_all(util::PathFromUtf8(outDir), ec);
    fs::remove_all(util::PathFromUtf8(inDir), ec);

    if (items.size() != 1 || items[0].text != "手机敲的一段话") {
        return Fail(report, "同步关着时对端没收到手动发送的文字");
    }
    return true;
}

// 统一动态流的归属与筛选：文件任务和剪贴板条目都要进流、类别筛选要筛对人。
// 这条错了界面上会"记录该出现的没出现/不该出现的出现"，非常难自查，所以钉死在这里。
bool TestRowRouting(std::string* report)
{
    transport::TransferJob file;
    file.id = "j1";
    file.dir = transport::TransferDir::Outgoing;
    file.state = transport::TransferState::Sending;
    file.fileName = "a.bin";
    file.size = 100;
    file.done = 40;
    file.startedMs = 2000;

    transport::ClipEntry text;
    text.kind = ClipKind::Text;
    text.fromName = "pc";
    text.text = "hello";
    text.timeSec = 5;

    const std::vector<transport::TransferJob> oneFile{file};
    const std::vector<transport::ClipEntry> oneText{text};

    // 全部：两类都在
    if (BuildUnifiedStreamDsl(oneFile, oneText, StreamFilter::All).empty())
        return Fail(report, "统一流没画任何条目");
    // 只筛文件：文本条目不在，文件条目在
    const std::string filesOnly =
        BuildUnifiedStreamDsl(oneFile, oneText, StreamFilter::File);
    if (filesOnly.empty()) return Fail(report, "文件任务没进统一流");
    if (filesOnly.find("hello") != std::string::npos)
        return Fail(report, "文本条目漏进了文件筛选");
    // 只筛文本：文件条目不在，文本条目在
    const std::string textOnly =
        BuildUnifiedStreamDsl(oneFile, oneText, StreamFilter::Text);
    if (textOnly.empty()) return Fail(report, "文本条目没进统一流");
    if (textOnly.find("a.bin") != std::string::npos)
        return Fail(report, "文件任务漏进了文本筛选");
    // 取消的任务不占位：全部筛选下输出和"只有文本"一模一样
    transport::TransferJob canceled = file;
    canceled.id = "j3";
    canceled.fileName = "cancel.bin";
    canceled.state = transport::TransferState::Canceled;
    const std::string mixed =
        BuildUnifiedStreamDsl({canceled}, oneText, StreamFilter::All);
    if (mixed != textOnly) return Fail(report, "取消的任务占了位");

    // 剪贴板正文必须全量显示：长文本不截断，换行/引号/反斜杠按 DSL 规则转义
    transport::ClipEntry longText;
    longText.kind = ClipKind::Text;
    longText.fromName = "pc";
    longText.text = std::string(600, 'x') + "\n第二行 \"quoted\" C:\\tmp\t尾";
    longText.timeSec = 6;
    const std::string longDsl =
        BuildUnifiedStreamDsl({}, {longText}, StreamFilter::All);
    if (longDsl.find(std::string(600, 'x')) == std::string::npos)
        return Fail(report, "剪贴板长文本被截断");
    if (longDsl.find("\\n第二行 \\\"quoted\\\" C:\\\\tmp\\t尾") == std::string::npos)
        return Fail(report, "剪贴板换行/引号/反斜杠转义不对");

    transport::TransferJob newerFile;
    newerFile.id = "j-wall";
    newerFile.dir = transport::TransferDir::Outgoing;
    newerFile.state = transport::TransferState::Queued;
    newerFile.fileName = "newer.bin";
    newerFile.size = 10;
    newerFile.createdMs = 1700000005000;
    transport::ClipEntry olderClip;
    olderClip.kind = ClipKind::Text;
    olderClip.fromName = "pc";
    olderClip.text = "older-clip";
    olderClip.timeSec = 1700000004;
    olderClip.timeMs = 1700000004000;
    std::string topKey;
    const std::string ordered = BuildUnifiedStreamDsl(
        {newerFile}, {olderClip}, StreamFilter::All, &topKey);
    const std::size_t filePos = ordered.find("newer.bin");
    const std::size_t clipPos = ordered.find("older-clip");
    if (filePos == std::string::npos || clipPos == std::string::npos || filePos > clipPos)
        return Fail(report, "文件与剪贴板没按同一时钟的新旧排序");
    if (topKey != "f:j-wall") return Fail(report, "首行签名不是最新的文件任务");
    if (ordered.find("job-cancel-0") == std::string::npos)
        return Fail(report, "等待中的文件行没有取消入口");

    transport::ClipEntry newerClip = olderClip;
    newerClip.text = "newer-clip";
    newerClip.timeSec = 1700000006;
    newerClip.timeMs = 1700000006000;
    const std::string clipTop = BuildUnifiedStreamDsl(
        {newerFile}, {newerClip, olderClip}, StreamFilter::All, &topKey);
    if (clipTop.find("newer-clip") > clipTop.find("newer.bin"))
        return Fail(report, "较新的剪贴板条目没排在文件上面");
    if (topKey.rfind("c:", 0) != 0) return Fail(report, "首行签名不是最新的剪贴板条目");

    transport::TransferJob doneFile = newerFile;
    doneFile.id = "j-done";
    doneFile.state = transport::TransferState::Done;
    const std::string doneDsl = BuildUnifiedStreamDsl(
        {doneFile}, {}, StreamFilter::All);
    if (doneDsl.find("job-cancel-") != std::string::npos)
        return Fail(report, "已完成的任务还显示取消入口");
    return true;
}

bool TestQueuedCancel(std::string* report)
{
    const std::string dir = MakeTempDir("cancel");
    const fs::path root = util::PathFromUtf8(dir);
    if (!WritePatternFile(util::PathToUtf8(root / "wait.bin"), 32)) {
        return Fail(report, "写取消测试文件失败");
    }

    TransferService service;
    const std::string id = service.Enqueue(util::PathToUtf8(root / "wait.bin"),
                                           "peer-offline", "设备");
    if (id.empty()) return Fail(report, "排队取消测试入队失败");
    service.Cancel(id);
    const auto jobs = service.jobs();
    if (jobs.empty() || jobs.front().state != transport::TransferState::Canceled) {
        return Fail(report, "等待中的任务取消后状态不是已取消");
    }
    std::error_code ec;
    fs::remove_all(root, ec);
    return true;
}

bool TestUlaw(std::string* report)
{
    const std::int16_t samples[] = {0, 1, -1, 100, -100, 1000, -1000, 8000, -8000, 30000, -30000};
    for (std::int16_t sample : samples) {
        const std::uint8_t byte = Pcm16ToUlaw(sample);
        const std::int16_t back = UlawToPcm16(byte);
        const int err = (back > sample) ? (back - sample) : (sample - back);
        if (err > 512) {
            return Fail(report, "μ-law 往返误差过大：" + std::to_string(sample) +
                                " -> " + std::to_string(back));
        }
    }
    if (Pcm16ToUlaw(0) != Pcm16ToUlaw(0)) return Fail(report, "μ-law 确定性失败");

    std::string pcmBytes;
    const std::int16_t block[] = {0, 1000, -1000, 5000};
    Pcm16ToUlaw(block, 4, &pcmBytes);
    if (pcmBytes.size() != 4) return Fail(report, "μ-law 批量编码长度不对");
    std::string decoded;
    if (!UlawToPcm16(pcmBytes.data(), pcmBytes.size(), &decoded)) {
        return Fail(report, "μ-law 批量解码失败");
    }
    if (decoded.size() != 8) return Fail(report, "μ-law 批量解码长度不对");
    return true;
}

bool TestMicWire(std::string* report)
{
    MicOnMessage on;
    on.id = "m0001";
    on.sampleRate = 8000;
    std::string message;
    if (!EncodeMicOn(on, &message)) return Fail(report, "MicOn 编不出来");
    MicOnMessage onBack;
    if (!DecodeMicOn(message, &onBack)) return Fail(report, "MicOn 解不回来");
    if (onBack.id != on.id || onBack.sampleRate != on.sampleRate) {
        return Fail(report, "MicOn 过一趟变了");
    }

    MicPcmMessage pcm;
    pcm.id = "m0001";
    pcm.seq = 42;
    pcm.ulaw = std::string("\x00\xFF\x7F\x80", 4);
    if (!EncodeMicPcm(pcm, &message)) return Fail(report, "MicPcm 编不出来");
    MicPcmMessage pcmBack;
    if (!DecodeMicPcm(message, &pcmBack)) return Fail(report, "MicPcm 解不回来");
    if (pcmBack.id != pcm.id || pcmBack.seq != pcm.seq || pcmBack.ulaw != pcm.ulaw) {
        return Fail(report, "MicPcm 过一趟变了");
    }

    if (!EncodeMicOff("m0001", &message)) return Fail(report, "MicOff 编不出来");
    std::string offBack;
    if (!DecodeMicOff(message, &offBack) || offBack != "m0001") {
        return Fail(report, "MicOff 解不回来");
    }
    if (DecodeMicPcm(message, &pcmBack)) return Fail(report, "MicOff 被当成了 MicPcm");
    return true;
}

namespace {

class FakeMicSink : public IMicSink {
public:
    bool Open(std::uint32_t rate) override
    {
        opened = true;
        sampleRate = rate;
        return true;
    }
    void WritePcm(const char*, std::size_t bytes) override
    {
        std::lock_guard<std::mutex> lock(mu);
        written += bytes;
    }
    void Close() override { opened = false; }

    std::atomic<bool> opened{false};
    std::uint32_t sampleRate = 0;
    std::atomic<std::size_t> written{0};
    std::mutex mu;
};

}  // namespace

bool TestMicEndToEnd(std::string* report)
{
    link::PeerCard cardA;
    cardA.id = "mic-a";
    cardA.name = "手机";
    cardA.tag = "TAG";
    link::PeerCard cardB;
    cardB.id = "mic-b";
    cardB.name = "电脑";
    cardB.tag = "TAG";

    std::shared_ptr<link::SessionChannel> sessionB;
    std::shared_ptr<link::IPeerSession> sessionA =
        link::MakeMemorySessionPair(cardB, cardA, &sessionB);

    TransferService sender;
    TransferService receiver;
    sender.AttachSessionForTest(sessionA);
    receiver.AttachSessionForTest(sessionB);

    FakeMicSink sink;
    MicBridge recvBridge(&receiver);
    recvBridge.SetSink(&sink);
    receiver.SetOnMicOn([&recvBridge](const MicOnMessage& on, const std::string& from) {
        recvBridge.OnMicOn(on, from);
    });
    receiver.SetOnMicPcm([&recvBridge](const MicPcmMessage& pcm, const std::string& from) {
        recvBridge.OnMicPcm(pcm, from);
    });
    receiver.SetOnMicOff([&recvBridge](const std::string& id, const std::string& from) {
        recvBridge.OnMicOff(id, from);
    });

    MicBridge sendBridge(&sender);
    if (!sendBridge.BeginStream()) return Fail(report, "麦克风开流失败");

    std::int16_t block[kMicSamplesPerFrame];
    for (std::size_t i = 0; i < kMicSamplesPerFrame; ++i) {
        block[i] = static_cast<std::int16_t>((i % 32) * 100);
    }
    const long long deadline = TransferJob::nowMs() + 5000;
    while (TransferJob::nowMs() < deadline && sink.written.load() < kMicPcmBytesPerFrame * 3) {
        sendBridge.PushFrame(reinterpret_cast<const char*>(block), kMicPcmBytesPerFrame);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    const bool opened = sink.opened.load();
    sendBridge.EndStream();

    if (sink.written.load() < kMicPcmBytesPerFrame) {
        return Fail(report, "接收端音频数据不足一帧：" + std::to_string(sink.written.load()));
    }
    if (!opened) return Fail(report, "接收端没有打开输出设备");
    return true;
}

// 后加入场景：发送端开流时还没有会话，MicOn 丢给了 0 个人；之后会话建立，
// 只有 MicPcm 陆续到达。接收端必须能自己认出这是新流、打开 sink 并开始接收。
bool TestMicLateJoin(std::string* report)
{
    TransferService receiver;
    FakeMicSink sink;
    MicBridge recvBridge(&receiver);
    recvBridge.SetSink(&sink);

    std::int16_t block[kMicSamplesPerFrame];
    for (std::size_t i = 0; i < kMicSamplesPerFrame; ++i) {
        block[i] = static_cast<std::int16_t>((int)i * 100);
    }
    std::string ulaw;
    Pcm16ToUlaw(block, kMicSamplesPerFrame, &ulaw);
    if (ulaw.empty()) return Fail(report, "μ-law 编码失败");

    MicPcmMessage pcm;
    pcm.id = "late-stream";
    pcm.seq = 1;
    pcm.ulaw = ulaw;
    recvBridge.OnMicPcm(pcm, "手机");

    if (!sink.opened) return Fail(report, "后加入：收到 MicPcm 没有打开输出设备");
    if (sink.sampleRate != kMicSampleRate) return Fail(report, "后加入：sink 采样率不对");
    if (sink.written.load() != kMicPcmBytesPerFrame) {
        return Fail(report, "后加入：首帧没有写入输出：" + std::to_string(sink.written.load()));
    }

    pcm.seq = 2;
    recvBridge.OnMicPcm(pcm, "手机");
    if (sink.written.load() != kMicPcmBytesPerFrame * 2) {
        return Fail(report, "后加入：第二帧没有写入输出");
    }
    // 重复序号要丢
    recvBridge.OnMicPcm(pcm, "手机");
    if (sink.written.load() != kMicPcmBytesPerFrame * 2) {
        return Fail(report, "后加入：重复序号没有被丢弃");
    }
    return true;
}

}  // namespace

bool RunTransferSelfTest(std::string* report)
{
    if (!TestWire(report)) return false;
    if (!TestSafeFileName(report)) return false;
    if (!TestSafeRelativePath(report)) return false;
    if (!TestDirectoryEnqueue(report)) return false;
    if (!TestDigestMismatch(report)) return false;
    if (!TestDiscontinuousOffset(report)) return false;
    if (!TestClipKind(report)) return false;
    if (!TestManualClip(report)) return false;
    if (!TestManualClipEndToEnd(report)) return false;
    if (!TestRowRouting(report)) return false;
    if (!TestQueuedCancel(report)) return false;
    if (!TestEndToEnd(report)) return false;
    if (!TestDirectoryEndToEnd(report)) return false;
    if (!TestUlaw(report)) return false;
    if (!TestMicWire(report)) return false;
    if (!TestMicEndToEnd(report)) return false;
    if (!TestMicLateJoin(report)) return false;
    return true;
}

}  // namespace transport
}  // namespace lopperelay
