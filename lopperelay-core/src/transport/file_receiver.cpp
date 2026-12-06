#include "transport/file_receiver.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <system_error>

#include "util/path.h"
#include "util/text.h"

namespace fs = std::filesystem;

namespace lopperelay {
namespace transport {
namespace {

// 每写一块就 flush 一次太慢，但完全不 flush 又会让"进度 100% 却还没落盘"。
// 折中：靠 ofstream 的缓冲，Finish 时统一 flush + 关闭，再改名。
constexpr std::size_t kMaxNameBytes = 120;

}  // namespace

std::string SafeFileName(const std::string& name)
{
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7F) continue;          // 控制字符
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' ||
            c == '<' || c == '>' || c == '|') {
            out.push_back('_');
            continue;
        }
        out.push_back(c);
    }

    // ".." 和 "." 不能当文件名；以点开头的也削掉（Windows 上会被当成隐藏文件，
    // 而且我们的临时文件正是用点开头，别让对端伪造出一个临时文件）
    while (!out.empty() && (out[0] == '.' || out[0] == ' ')) out.erase(out.begin());
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();

    if (out.size() > kMaxNameBytes) {
        out.resize(kMaxNameBytes);
        util::TrimTrailingPartialUtf8(&out);
    }
    if (out.empty()) out = "未命名文件";
    return out;
}

std::string SafeRelativePath(const std::string& name)
{
    // 传文件夹时对端会带 "文件夹/子目录/文件"：只保结构，不保权柄。
    // 每段单独清洗，`..` / 空段 / 盘符全部丢掉，所以拼出来的一定是收件目录内的相对路径。
    constexpr std::size_t kMaxSegments = 16;
    constexpr std::size_t kMaxTotalBytes = 240;

    std::string out;
    std::size_t i = 0;
    std::size_t segments = 0;
    while (i < name.size() && segments < kMaxSegments) {
        const std::size_t end = name.find_first_of("/\\", i);
        const std::string part =
            name.substr(i, end == std::string::npos ? std::string::npos : end - i);
        i = (end == std::string::npos) ? name.size() : end + 1;
        if (part.empty() || part == "." || part == "..") continue;

        const std::string safe = SafeFileName(part);
        if (safe.empty()) continue;
        if (!out.empty()) out.push_back('/');
        out += safe;
        ++segments;
        if (out.size() > kMaxTotalBytes) break;
    }
    if (out.size() > kMaxTotalBytes) {
        out.resize(kMaxTotalBytes);
        util::TrimTrailingPartialUtf8(&out);
    }
    if (out.empty()) out = "未命名文件";
    return out;
}

FileReceiver::FileReceiver(std::string inboxDir)
    : inboxDir_(std::move(inboxDir))
{
    std::error_code ec;
    fs::create_directories(util::PathFromUtf8(inboxDir_), ec);
}

FileReceiver::~FileReceiver()
{
    AbortAll();
}

void FileReceiver::CloseFile(Incoming* incoming, bool removeTemp)
{
    if (incoming == nullptr) return;
    if (incoming->file != nullptr) {
        auto* out = static_cast<std::ofstream*>(incoming->file);
        out->flush();
        out->close();
        delete out;
        incoming->file = nullptr;
    }
    if (removeTemp && !incoming->tempPath.empty()) {
        std::error_code ec;
        fs::remove(util::PathFromUtf8(incoming->tempPath), ec);
    }
}

std::string FileReceiver::UniqueTarget(const std::string& name) const
{
    const fs::path dir = util::PathFromUtf8(inboxDir_);
    const fs::path candidate = dir / util::PathFromUtf8(name);
    std::error_code ec;
    if (!fs::exists(candidate, ec)) return util::PathToUtf8(candidate);

    // 重名只在原名旁边加序号，父目录保留（传文件夹时是 "文件夹/子目录/文件"）
    const fs::path parent = candidate.parent_path();
    const std::string stem = util::PathToUtf8(candidate.stem());
    const std::string ext = util::PathToUtf8(candidate.extension());
    for (int i = 1; i < 10000; ++i) {
        const fs::path next = parent / util::PathFromUtf8(
            stem + " (" + std::to_string(i) + ")" + ext);
        if (!fs::exists(next, ec)) return util::PathToUtf8(next);
    }
    return util::PathToUtf8(candidate);
}

bool FileReceiver::Begin(const FileOffer& offer, std::string* reason)
{
    if (offer.id.empty()) {
        if (reason) *reason = "缺少传输 id";
        return false;
    }
    if (incoming_.count(offer.id) != 0) {
        // 同一个 id 又来一次：当作对端重发，先清掉旧的
        Abort(offer.id);
    }

    std::error_code ec;
    fs::create_directories(util::PathFromUtf8(inboxDir_), ec);

    auto incoming = std::make_shared<Incoming>();
    incoming->name = SafeRelativePath(offer.name);
    incoming->size = offer.size;
    incoming->sizeKnown = true;
    incoming->finalPath = UniqueTarget(incoming->name);

    // 传文件夹时名字里带子目录：落盘前先建出来，不然 ofstream 打不开
    {
        std::error_code dirEc;
        const fs::path parent = util::PathFromUtf8(incoming->finalPath).parent_path();
        if (!parent.empty()) fs::create_directories(parent, dirEc);
    }
    // 临时文件用点开头 + .part 后缀：即使进程崩了，用户也不会误以为是成品
    incoming->tempPath = util::PathToUtf8(
        util::PathFromUtf8(inboxDir_) / ("." + offer.id + ".part"));

    // ofstream 也要吃 fs::path：窄字符串构造同样会按 ANSI 解释
    auto* file = new std::ofstream(util::PathFromUtf8(incoming->tempPath),
                                   std::ios::binary | std::ios::trunc);
    if (!file->is_open()) {
        delete file;
        if (reason) *reason = "收件目录不可写";
        return false;
    }
    incoming->file = file;
    incoming->hash.reset(new crypto::Sha256Stream());

    incoming_[offer.id] = incoming;
    return true;
}

bool FileReceiver::Write(const std::string& id, std::uint64_t offset,
                         const char* data, std::size_t len, std::string* reason)
{
    auto it = incoming_.find(id);
    if (it == incoming_.end()) {
        if (reason) *reason = "没有对应的传输";
        return false;
    }
    Incoming& in = *it->second;

    if (offset != in.done) {
        if (reason) {
            *reason = "数据块不连续（期望偏移 " + std::to_string(in.done) + "，收到 " +
                      std::to_string(offset) + "）";
        }
        return false;
    }
    if (in.sizeKnown && in.done + len > in.size) {
        if (reason) *reason = "收到的数据比声明的大";
        return false;
    }
    if (in.file == nullptr) {
        if (reason) *reason = "临时文件已关闭";
        return false;
    }

    auto* out = static_cast<std::ofstream*>(in.file);
    if (len > 0) {
        out->write(data, static_cast<std::streamsize>(len));
        if (!*out) {
            if (reason) *reason = "写入失败（磁盘满？）";
            return false;
        }
        in.hash->Update(data, len);
    }
    in.done += len;
    return true;
}

bool FileReceiver::Finish(const std::string& id, const std::uint8_t* digest,
                          std::string* finalPath, std::string* reason)
{
    auto it = incoming_.find(id);
    if (it == incoming_.end()) {
        if (reason) *reason = "没有对应的传输";
        return false;
    }
    auto in = it->second;

    if (in->sizeKnown && in->done != in->size) {
        if (reason) {
            *reason = "只收到 " + std::to_string(in->done) + " / " +
                      std::to_string(in->size) + " 字节";
        }
        CloseFile(in.get(), true);
        incoming_.erase(it);
        return false;
    }

    std::uint8_t actual[32] = {0};
    if (digest != nullptr) {
        in->hash->Final(actual);
        if (std::memcmp(actual, digest, 32) != 0) {
            if (reason) *reason = "校验和不一致（文件在传输中被改动）";
            CloseFile(in.get(), true);
            incoming_.erase(it);
            return false;
        }
    }

    CloseFile(in.get(), false);

    // 改名才是"落盘完成"的那一刻：改名之前，收件箱里看不到这个文件
    std::error_code ec;
    const std::string target = UniqueTarget(in->name);
    fs::rename(util::PathFromUtf8(in->tempPath), util::PathFromUtf8(target), ec);
    if (ec) {
        // 跨设备 / 被占用时 rename 会失败，退回"复制 + 删临时"
        fs::copy_file(util::PathFromUtf8(in->tempPath), util::PathFromUtf8(target),
                      fs::copy_options::overwrite_existing, ec);
        std::error_code rmEc;
        fs::remove(util::PathFromUtf8(in->tempPath), rmEc);
        if (ec) {
            if (reason) *reason = "改名失败：" + ec.message();
            incoming_.erase(it);
            return false;
        }
    }

    if (finalPath) *finalPath = target;
    incoming_.erase(it);
    return true;
}

void FileReceiver::Abort(const std::string& id)
{
    auto it = incoming_.find(id);
    if (it == incoming_.end()) return;
    CloseFile(it->second.get(), true);
    incoming_.erase(it);
}

void FileReceiver::AbortAll()
{
    for (auto& item : incoming_) CloseFile(item.second.get(), true);
    incoming_.clear();
}

bool FileReceiver::GetProgress(const std::string& id, Progress* out) const
{
    auto it = incoming_.find(id);
    if (it == incoming_.end() || out == nullptr) return false;
    out->name = it->second->name;
    out->size = it->second->size;
    out->done = it->second->done;
    return true;
}

}  // namespace transport
}  // namespace lopperelay
