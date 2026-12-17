#pragma once
// 传输任务 / 剪贴板 → 行 DSL。两端共用，样式各在自己的 .lui 里定义。
//
// 进度条为什么是"十个小方块"而不是一根按百分比伸缩的条：
// 引擎的 width 只可靠地把 100% 当"撑满"，任意百分比在 flex 里没有保证；
// 而分成十格之后，每格是固定宽度，填几格就是几成，和这个界面"几何块 + 点"的
// 调性也一致。另外十格比一根 3px 的细线更容易一眼看出大概到哪了。
//
// class 契约（两端 .lui 必须提供）：
//   文件浏览行：row / ri / ri-t / rmain / rname / rname-t / rpct-done / rmeta
//   统一流行：  clip / ckind / ckind-t / cbody / ctop / ctop-t / ctext
//               bar / seg / seg-on / seg-fail（文件行传输中带进度条）
//   组块：      group / group-fill / group2 / ghead / glabel / gpath /
//               linkbtn / linkbtn-t / rmeta（空态占位）

#include <cstdint>
#include <string>
#include <vector>

#include "transport/clipboard_sync.h"
#include "transport/transfer.h"

namespace lopperelay {

// 收件目录里实际存在的文件（浏览视图，最新在前）。dir 不存在 / 不可读返回空串。
// outPaths 非空时按行序带回每行的完整路径（行 id 是 inbox-file-N，N 是行号）。
// withDeleteButton：行尾是否带一个删除入口（id = inbox-del-N，与行号对齐）。
//   桌面端传 false（右键删除，行里留白）；安卓传 true（由"管理"模式控制这一列显隐）。
// class 契约：row / ri / ri-t / rmain / rname / rname-t / rpct-done / rmeta / delbtn / delbtn-t
std::string BuildInboxFilesDsl(const std::string& dir, std::vector<std::string>* outPaths,
                               bool withDeleteButton = false);

// 一层目录里的东西：子目录和文件分开排（浏览视图用）。
// 隐藏文件、`.recv` 半成品不算"东西"；cfg 等普通文件照常列出。
struct BrowseEntry {
    bool          isDir    = false;
    std::string   name;
    std::string   path;              // 完整路径（UTF-8）
    std::uint64_t size     = 0;
    long long     mtimeSec = 0;
};

std::vector<BrowseEntry> ListInboxEntries(const std::string& dir);

// 目录浏览行（逐层，不递归）：
//   上一层   id=inbox-up          （dir 就是 root 时不生成）
//   子目录   id=inbox-dir-N
//   文件     id=inbox-file-N      （行里有可选删除按钮 inbox-del-N）
// outDirs / outFiles 按行序带回完整路径，N 就是它们在各自数组里的下标。
// 删除不是行上的按钮，也不是"再点一次确认"：桌面右键弹菜单、安卓长按进管理态，
// 这里只负责把行画出来。
// class 契约：row / ri / ri-t / ri-dir / rmain / rname / rname-t / rpct-done / rmeta
//             / delbtn / delbtn-t
std::string BuildInboxBrowseDsl(const std::string& root, const std::string& dir,
                                std::vector<std::string>* outDirs,
                                std::vector<std::string>* outFiles,
                                bool withDeleteButton = false);

// child 是否在 root 之内（相等也算"之内"）。用来把浏览目录钳在共享根里，
// 不让"上一层"一路退到收件根之外。
bool PathWithinRoot(const std::string& root, const std::string& child);

// 一组标题 + 内容行的通用块（收件浏览用它拼出标题 + 路径 + 打开目录）。
// rowsClass 默认 "rows"；浏览视图传 "rows rows-scroll" 让内容滚动。
std::string BuildGroupDsl(const char* label, const std::string& path, const char* openButtonId,
                          const std::string& rows, const char* emptyText, bool fill,
                          bool topBorder, const char* rowsClass = nullptr);

// 统一动态流：文件任务（发出+收到）和剪贴板条目按时间混排，新的在前。
// filter 选要哪一类；筛完没有条目返回空串（由调用方给"暂无记录"占位）。
// 活动（等待/传输/校验）文件行带取消按钮 id=job-cancel-N，N 是 jobs 下标。
// outTopKey 非空时带回当前首行的稳定签名（空流为空串），供界面判断是否滚回顶部。
// class 契约：clip / ckind / ckind-t / cbody / ctop / ctop-t / ctext
//             bar / seg / seg-on / seg-fail（文件行传输中带进度条）
enum class StreamFilter { All, Text, Link, File };
std::string BuildUnifiedStreamDsl(const std::vector<transport::TransferJob>& jobs,
                                  const std::vector<transport::ClipEntry>& entries,
                                  StreamFilter filter,
                                  std::string* outTopKey = nullptr);

}  // namespace lopperelay
