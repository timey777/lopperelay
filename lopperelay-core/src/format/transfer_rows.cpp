#include "format/transfer_rows.h"

#include <algorithm>
#include <chrono>
#include <ctime>

#include "format/dsl_text.h"
#include "util/path.h"
#include "util/text.h"

namespace lopperelay {
namespace {

constexpr int kProgressSegments = 10;
constexpr std::size_t kMaxNameChars = 80;
constexpr std::size_t kMaxPathChars = 26;

// 路径在界面上只当"这是哪个目录"的提示，不需要整条。
// 取最后两级（Downloads/LoppeRelay），根目录下的一级目录只取自己（发件箱）。
std::string CompactPath(const std::string& full)
{
    if (full.empty()) return full;
    const std::filesystem::path path = util::PathFromUtf8(full);
    const std::string leaf = util::PathToUtf8(path.filename());
    const std::string parentLeaf = util::PathToUtf8(path.parent_path().filename());
    if (!parentLeaf.empty() && !leaf.empty()) {
        const std::string two = parentLeaf + "/" + leaf;
        if (two.size() <= kMaxPathChars) return two;
    }
    return leaf.empty() ? full : leaf;
}

// 换行会把 DSL 拼坏，长文本会把一行撑到爆：进来先洗一遍
std::string OneLine(const std::string& text, std::size_t maxBytes)
{
    std::string out = util::SanitizeField(text, maxBytes);
    util::TrimTrailingPartialUtf8(&out);
    return out;
}

// 剪贴板正文要全量显示，不能像文件名那样截断。这里只做 DSL 字符串转义：
// 换行/制表按引擎支持的 \n / \t 写回，引号和反斜杠转义，其余可见字符原样保留。
std::string EscapeClipText(const std::string& text)
{
    std::string out;
    out.reserve(text.size() + 16);
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        const unsigned char u = static_cast<unsigned char>(c);
        switch (c) {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\r':
            if (i + 1 < text.size() && text[i + 1] == '\n') ++i;  // CRLF 当一个换行
            out += "\\n"; break;
        case '\n': out += "\\n"; break;
        case '\t': out += "\\t"; break;
        default:
            if (u < 0x20 || u == 0x7f) break;  // 不可见控制字符丢掉，可见字符全留
            out.push_back(c);
        }
    }
    return out;
}

std::string ClockOf(long long timeSec)
{
    if (timeSec <= 0) return "--:--";
    const std::time_t t = static_cast<std::time_t>(timeSec);
    std::tm tmValue{};
#if defined(_WIN32)
    localtime_s(&tmValue, &t);
#else
    localtime_r(&t, &tmValue);
#endif
    char buf[16];
    if (std::strftime(buf, sizeof(buf), "%H:%M", &tmValue) == 0) return "--:--";
    return buf;
}

// 十格进度条。percent 已经是 0–100。
std::string ProgressBarDsl(int percent, bool failed)
{
    const int filled = (percent * kProgressSegments + 99) / 100;  // 向上取整：9% 也要亮一格
    std::string out = "panel(class=\"bar\") {";
    for (int i = 0; i < kProgressSegments; ++i) {
        if (i > 0) out += ',';
        out += "panel(class=\"seg";
        if (i < filled) out += failed ? " seg-fail" : " seg-on";
        out += "\")";
    }
    out += " }";
    return out;
}

// 一个任务右侧的状态文字：进行中给百分比，结束时给结果
std::string StatusOf(const transport::TransferJob& job)
{
    switch (job.state) {
    case transport::TransferState::Queued:
        return "排队";
    case transport::TransferState::Sending:
        return std::to_string(job.percent()) + "%";
    case transport::TransferState::Verifying:
        return "校验中";
    case transport::TransferState::Done:
        return "已送达";
    case transport::TransferState::Failed:
        return "失败";
    case transport::TransferState::Canceled:
        return "已取消";
    }
    return "";
}

}  // namespace

// 一组（收件箱 / 发件箱）：标题行 + 内容行。内容为空时给一行极轻的说明，
// 免得整块塌成 0 高度、看起来像界面没加载。
// path 为空 = 这一组此刻没有"目录"可指（发件箱在空闲时就是这样），
// 此时不画路径小标、也不画"打开目录"——没有东西可打开。
std::string BuildGroupDsl(const char* label, const std::string& path, const char* openButtonId,
                          const std::string& rows, const char* emptyText, bool fill,
                          bool topBorder, const char* rowsClass)
{
    if (rowsClass == nullptr) rowsClass = "rows";
    std::string out = "panel(class=\"group";
    if (fill) out += " group-fill";
    if (topBorder) out += " group2";
    out += "\") {";

    out += " panel(class=\"ghead\") {";
    out += " text(class=\"glabel\", value=\"";
    out += label;
    out += "\"), panel(class=\"fill\")";
    if (!path.empty()) {
        out += ", text(class=\"gpath\", value=\"";
        out += EscapeDsl(CompactPath(path));
        out += "\")";
        if (openButtonId != nullptr) {
            out += ", panel(id=\"";
            out += openButtonId;
            out += "\", class=\"linkbtn\") { text(class=\"linkbtn-t\", value=\"打开\") }";
        }
    }
    out += " },";

    out += " panel(class=\"";
    out += rowsClass;
    out += "\") {";
    if (!rows.empty()) {
        out += rows;
    } else if (emptyText != nullptr) {
        out += " text(class=\"rmeta\", value=\"";
        out += emptyText;
        out += "\")";
    }
    out += " } }";
    return out;
}

// ── 统一动态流 ──

long long StreamOrderMs(const transport::TransferJob& job)
{
    if (job.createdMs > 0) return job.createdMs;
    if (job.startedMs > 0) return job.startedMs;
    return job.finishedMs;
}

long long StreamOrderMs(const transport::ClipEntry& entry)
{
    if (entry.timeMs > 0) return entry.timeMs;
    return entry.timeSec * 1000;
}

std::string BuildUnifiedStreamDsl(const std::vector<transport::TransferJob>& jobs,
                                  const std::vector<transport::ClipEntry>& entries,
                                  StreamFilter filter,
                                  std::string* outTopKey)
{
    if (outTopKey != nullptr) outTopKey->clear();

    struct StreamItem {
        long long       orderMs = 0;
        bool            isFile  = false;
        std::size_t     idx     = 0;
    };
    std::vector<StreamItem> items;
    items.reserve(jobs.size() + entries.size());

    for (std::size_t i = 0; i < jobs.size(); ++i) {
        const transport::TransferJob& job = jobs[i];
        if (job.state == transport::TransferState::Canceled) continue;  // 取消的不占位
        if (filter != StreamFilter::All && filter != StreamFilter::File) continue;
        items.push_back(StreamItem{StreamOrderMs(job), true, i});
    }
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const transport::ClipEntry& entry = entries[i];
        const bool isLink = (entry.kind == transport::ClipKind::Link);
        if (filter == StreamFilter::File) continue;
        if (filter == StreamFilter::Text && isLink) continue;
        if (filter == StreamFilter::Link && !isLink) continue;
        items.push_back(StreamItem{StreamOrderMs(entry), false, i});
    }

    std::stable_sort(items.begin(), items.end(),
                     [](const StreamItem& a, const StreamItem& b) {
                         return a.orderMs > b.orderMs;   // 新的在前
                     });

    if (outTopKey != nullptr && !items.empty()) {
        const StreamItem& top = items.front();
        if (top.isFile) {
            *outTopKey = "f:" + jobs[top.idx].id;
        } else {
            const transport::ClipEntry& entry = entries[top.idx];
            *outTopKey = "c:" + std::to_string(entry.timeMs) + ":" +
                         std::to_string(entry.timeSec) + ":" + entry.fromName + ":" +
                         std::to_string(entry.text.size()) + ":" + entry.text.substr(0, 32);
        }
    }

    std::string rows;
    for (const StreamItem& item : items) {
        if (!rows.empty()) rows += ',';

        if (item.isFile) {
            const transport::TransferJob& job = jobs[item.idx];
            const bool failed = (job.state == transport::TransferState::Failed);

            rows += "panel(class=\"clip";
            if (failed) rows += " row-fail";
            rows += "\") {";
            rows += " panel(class=\"ckind\") { text(class=\"ckind-t\", value=\"";
            rows += EscapeDsl(transport::ExtensionLabel(job.fileName));
            rows += "\") },";
            rows += " panel(class=\"cbody\") {";
            // 第一行：方向 + 对端 · 状态
            rows += " panel(class=\"ctop\") { text(class=\"ctop-t\", value=\"";
            rows += EscapeDsl(OneLine(std::string(job.dir == transport::TransferDir::Outgoing
                                         ? "发给 " : "来自 ") + job.peerName, 24));
            rows += " · ";
            rows += EscapeDsl(StatusOf(job));
            rows += " · ";
            rows += ClockOf(StreamOrderMs(job) / 1000);
            rows += "\"), panel(class=\"fill\")";
            if (job.active()) {
                rows += ", panel(id=\"job-cancel-" + std::to_string(item.idx) +
                        "\", class=\"clip-act clip-act-cancel\")"
                        " { text(class=\"clip-act-cancel-t\", value=\"取消\") }";
            }
            rows += " },";
            // 第二行：文件名 · 大小
            rows += " text(class=\"ctext\", value=\"";
            rows += EscapeDsl(OneLine(job.fileName, kMaxNameChars));
            rows += " · ";
            rows += transport::FormatBytes(job.size);
            if (failed && !job.error.empty()) {
                rows += " · ";
                rows += EscapeDsl(OneLine(job.error, 60));
            }
            rows += "\")";
            // 传输中带进度条
            if (job.state == transport::TransferState::Sending ||
                job.state == transport::TransferState::Verifying) {
                rows += "," + ProgressBarDsl(job.percent(), false);
            }
            rows += " } }";
        } else {
            const transport::ClipEntry& entry = entries[item.idx];
            const char* kindTag = (entry.kind == transport::ClipKind::Link) ? "链" : "文";
            // id 后缀就是 entries() 的下标：界面点"复制/删除"时按它取回原条目
            const std::string rowId = std::to_string(item.idx);

            rows += "panel(class=\"clip\") {";
            rows += " panel(class=\"ckind\") { text(class=\"ckind-t\", value=\"";
            rows += kindTag;
            rows += "\") },";
            rows += " panel(class=\"cbody\") {";
            rows += " panel(class=\"ctop\") { text(class=\"ctop-t\", value=\"";
            rows += EscapeDsl(OneLine(entry.fromName, 24));
            rows += " · ";
            rows += ClockOf(entry.timeSec);
            rows += "\"), panel(class=\"fill\"),";
            rows += " panel(id=\"clip-copy-" + rowId + "\", class=\"clip-act\")";
            rows += " { text(class=\"clip-act-t\", value=\"复制\") },";
            rows += " panel(id=\"clip-del-" + rowId + "\", class=\"clip-act clip-act-del\")";
            rows += " { text(class=\"clip-act-del-t\", value=\"×\") }";
            rows += " },";
            // 正文全量显示：外框限高并自己滚，文字本身不限长、不截断
            rows += " panel(class=\"clipbox\") { text(class=\"ctext\", value=\"";
            rows += EscapeClipText(entry.text);
            rows += "\") } } }";
        }
    }
    return rows;
}

// ── 收件目录浏览 ──

struct InboxFile {
    std::string        name;
    std::string        path;
    std::uintmax_t     size = 0;
    long long          mtimeSec = 0;
};

// 浏览视图里文件可能隔了好几天：日期比时刻重要，报"月-日 时:分"
std::string DateOf(long long timeSec)
{
    if (timeSec <= 0) return "--";
    const std::time_t t = static_cast<std::time_t>(timeSec);
    std::tm tmValue{};
#if defined(_WIN32)
    localtime_s(&tmValue, &t);
#else
    localtime_r(&t, &tmValue);
#endif
    char buf[20];
    if (std::strftime(buf, sizeof(buf), "%m-%d %H:%M", &tmValue) == 0) return "--";
    return buf;
}

// file_time 的纪元随实现不同（MSVC 从 1601，libstdc++ 从 1970）：
// 用"现在"两边对表算出偏移，把文件时间换算成 unix 秒（C++17 兼容写法）
long long UnixSecondsOf(const std::filesystem::file_time_type& stamp)
{
    using namespace std::chrono;
    const long long nowFileSec = duration_cast<seconds>(
        std::filesystem::file_time_type::clock::now().time_since_epoch()).count();
    const long long nowSysSec = duration_cast<seconds>(
        system_clock::now().time_since_epoch()).count();
    return duration_cast<seconds>(stamp.time_since_epoch()).count()
         + (nowSysSec - nowFileSec);
}

// 目录换成文件列表：收件根按组分了子目录，所以要往下递归两层（组目录里的文件）。
// 跳子目录本身、隐藏文件和临时文件（recv 后缀的是还没写完的），最新的排最前。
// 任何一步出错都按"这个目录暂时没有东西"处理，不往界面上抛异常。
std::vector<InboxFile> ListInboxFiles(const std::string& dir)
{
    std::vector<InboxFile> files;
    if (dir.empty()) return files;
    try {
        const std::filesystem::path root = util::PathFromUtf8(dir);
        if (!std::filesystem::is_directory(root)) return files;

        for (std::filesystem::recursive_directory_iterator it(root);
             it != std::filesystem::recursive_directory_iterator(); ++it) {
            if (it.depth() > 2 || !it->is_regular_file()) continue;
            const std::filesystem::directory_entry& entry = *it;
            InboxFile file;
            file.name = util::PathToUtf8(entry.path().filename());
            if (file.name.empty() || file.name[0] == '.') continue;
            if (file.name.size() > 5 &&
                file.name.compare(file.name.size() - 5, 5, ".recv") == 0) continue;
            file.path = util::PathToUtf8(entry.path());
            file.size = entry.file_size();
            file.mtimeSec = UnixSecondsOf(entry.last_write_time());
            files.push_back(std::move(file));
        }
    } catch (const std::exception&) {
        return std::vector<InboxFile>();
    }

    std::sort(files.begin(), files.end(),
              [](const InboxFile& a, const InboxFile& b) {
                  if (a.mtimeSec != b.mtimeSec) return a.mtimeSec > b.mtimeSec;
                  return a.name < b.name;
              });
    return files;
}

std::string BuildInboxFilesDsl(const std::string& dir, std::vector<std::string>* outPaths,
                               bool withDeleteButton)
{
    if (outPaths != nullptr) outPaths->clear();

    const std::vector<InboxFile> files = ListInboxFiles(dir);
    if (files.empty()) return std::string();

    std::string rows;
    for (std::size_t i = 0; i < files.size(); ++i) {
        const InboxFile& file = files[i];
        if (!rows.empty()) rows += ',';

        rows += "panel(id=\"inbox-file-";
        rows += std::to_string(i);
        rows += "\", class=\"row\") {";
        rows += " text(class=\"ri ri-t\", value=\"";
        rows += EscapeDsl(transport::ExtensionLabel(file.name));
        rows += "\"),";
        rows += " panel(class=\"rmain\") {";
        rows += " panel(class=\"rname\") {";
        rows += " text(class=\"rname-t\", value=\"";
        rows += EscapeDsl(OneLine(file.name, kMaxNameChars));
        rows += "\"), panel(class=\"fill\"),";
        rows += " text(class=\"rpct rpct-done\", value=\"";
        rows += transport::FormatBytes(file.size);
        rows += "\")";
        rows += " }";            // 关 rname
        rows += ", text(class=\"rmeta\", value=\"";
        rows += DateOf(file.mtimeSec);
        rows += "\") }";         // 关 rmeta / rmain
        // 删除入口由宿主决定：桌面靠右键（行里不放按钮），手机在"管理"模式下每行露一个"删"。
        // 生成时带 .none（display:none，不占布局）：宿主只在管理模式里去掉它，默认看不见按钮
        if (withDeleteButton) {
            rows += ", panel(id=\"inbox-del-";
            rows += std::to_string(i);
            rows += "\", class=\"delbtn none\") { text(class=\"delbtn-t\", value=\"删\") }";
        }
        rows += " }";            // 关 row
    }

    if (outPaths != nullptr) {
        outPaths->reserve(files.size());
        for (const InboxFile& file : files) outPaths->push_back(file.path);
    }
    return rows;
}

// ── 逐层浏览（文件夹 + 上一层） ─────────────────────────────

namespace {

// 目录项要不要露在界面上：隐藏文件、`.recv` 半成品。
// groups.cfg / device.cfg 也是普通文件：配置已挪到 exe 旁边，收件目录里同名文件
// 是用户收到的内容，不该再按名字藏掉。
bool SkipBrowseName(const std::string& name)
{
    if (name.empty() || name[0] == '.') return true;
    if (name.size() > 5 && name.compare(name.size() - 5, 5, ".recv") == 0) return true;
    return false;
}

bool SamePath(const std::string& a, const std::string& b)
{
    if (a.empty() || b.empty()) return false;
    std::error_code ec;
    const std::filesystem::path left  = std::filesystem::weakly_canonical(util::PathFromUtf8(a), ec);
    const std::filesystem::path right = std::filesystem::weakly_canonical(util::PathFromUtf8(b), ec);
    if (left.empty() || right.empty()) return false;
    return left == right;
}

}  // namespace

bool PathWithinRoot(const std::string& root, const std::string& child)
{
    if (root.empty() || child.empty()) return false;
    std::error_code ec;
    const std::filesystem::path r = std::filesystem::weakly_canonical(util::PathFromUtf8(root), ec);
    const std::filesystem::path c = std::filesystem::weakly_canonical(util::PathFromUtf8(child), ec);
    if (r.empty() || c.empty()) return false;
    const std::filesystem::path rel = c.lexically_relative(r);
    if (rel.empty()) return false;
    if (rel == ".") return true;                       // 就是根自己
    for (const std::filesystem::path& part : rel) {
        if (part == "..") return false;                // 跑出去了
    }
    return true;
}

std::vector<BrowseEntry> ListInboxEntries(const std::string& dir)
{
    std::vector<BrowseEntry> entries;
    if (dir.empty()) return entries;

    std::error_code ec;
    const std::filesystem::path base = util::PathFromUtf8(dir);
    if (!std::filesystem::is_directory(base, ec) || ec) return entries;

    std::filesystem::directory_iterator it(base, ec);
    const std::filesystem::directory_iterator end;
    for (; !ec && it != end; it.increment(ec)) {
        const std::filesystem::directory_entry& entry = *it;
        const std::string name = util::PathToUtf8(entry.path().filename());
        if (SkipBrowseName(name)) continue;

        std::error_code typeEc;
        const bool isDir = entry.is_directory(typeEc);
        if (!isDir && !entry.is_regular_file(typeEc)) continue;   // 设备节点 / 断链跳过

        BrowseEntry item;
        item.isDir = isDir;
        item.name  = name;
        item.path  = util::PathToUtf8(entry.path());
        if (!isDir) {
            std::error_code sizeEc;
            item.size = entry.file_size(sizeEc);
            item.mtimeSec = UnixSecondsOf(entry.last_write_time(typeEc));
        }
        entries.push_back(std::move(item));
    }

    // 目录按名字排前面，文件按时间新的在前（和扁平视图的排序一致）
    std::sort(entries.begin(), entries.end(),
              [](const BrowseEntry& a, const BrowseEntry& b) {
                  if (a.isDir != b.isDir) return a.isDir;
                  if (!a.isDir && a.mtimeSec != b.mtimeSec) return a.mtimeSec > b.mtimeSec;
                  return a.name < b.name;
              });
    return entries;
}

std::string BuildInboxBrowseDsl(const std::string& root, const std::string& dir,
                                std::vector<std::string>* outDirs,
                                std::vector<std::string>* outFiles,
                                bool withDeleteButton)
{
    if (outDirs != nullptr) outDirs->clear();
    if (outFiles != nullptr) outFiles->clear();

    const bool atRoot = SamePath(root, dir) || root.empty();
    const std::vector<BrowseEntry> entries = ListInboxEntries(dir);

    std::string rows;
    auto add = [&rows](const std::string& chunk) {
        if (!rows.empty()) rows += ',';
        rows += chunk;
    };

    // 上一层：只有在共享根之下才给。根上不给，菜单就没有"再往上"的入口，
    // 也就不会有人退到收件根外面去。
    if (!atRoot) {
        add("panel(id=\"inbox-up\", class=\"row\") {"
            " text(class=\"ri ri-t ri-dir\", value=\"↑\"),"
            " panel(class=\"rmain\") { panel(class=\"rname\") {"
            " text(class=\"rname-t\", value=\"上一层\") } } }");
    }

    int dirIndex = 0;
    int fileIndex = 0;
    for (const BrowseEntry& entry : entries) {
        if (entry.isDir) {
            std::string row = "panel(id=\"inbox-dir-";
            row += std::to_string(dirIndex);
            row += "\", class=\"row\") {";
            row += " text(class=\"ri ri-t ri-dir\", value=\"DIR\"),";
            row += " panel(class=\"rmain\") { panel(class=\"rname\") {";
            row += " text(class=\"rname-t\", value=\"";
            row += EscapeDsl(OneLine(entry.name, kMaxNameChars));
            row += "\") } } }";
            add(row);
            if (outDirs != nullptr) outDirs->push_back(entry.path);
            ++dirIndex;
            continue;
        }

        std::string row = "panel(id=\"inbox-file-";
        row += std::to_string(fileIndex);
        row += "\", class=\"row\") {";
        row += " text(class=\"ri ri-t\", value=\"";
        row += EscapeDsl(transport::ExtensionLabel(entry.name));
        row += "\"),";
        row += " panel(class=\"rmain\") {";
        row += " panel(class=\"rname\") {";
        row += " text(class=\"rname-t\", value=\"";
        row += EscapeDsl(OneLine(entry.name, kMaxNameChars));
        row += "\"), panel(class=\"fill\"),";
        row += " text(class=\"rpct rpct-done\", value=\"";
        row += transport::FormatBytes(entry.size);
        row += "\")";
        row += " }";
        row += ", text(class=\"rmeta\", value=\"";
        row += DateOf(entry.mtimeSec);
        row += "\") }";
        if (withDeleteButton) {
            row += ", panel(id=\"inbox-del-";
            row += std::to_string(fileIndex);
            row += "\", class=\"delbtn none\") { text(class=\"delbtn-t\", value=\"删\") }";
        }
        row += " }";
        add(row);

        if (outFiles != nullptr) outFiles->push_back(entry.path);
        ++fileIndex;
    }

    return rows;
}

}  // namespace lopperelay
