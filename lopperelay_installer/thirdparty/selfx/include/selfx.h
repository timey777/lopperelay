#pragma once
// ═══════════════════════════════════════════════════════════════════
// tools/selfx/include/selfx.h — 自解压安装包的「写入器 + 读取器」
//
// 这个库只干一件事：把「一份目录树」变成一个自解压单文件安装包，以及反过来
// 把它读出来。它**不含任何安装逻辑** —— 装什么、装到哪、写不写注册表，全由
// PackRequest::templatePath 那份「模板字节」决定（见下）。
//
// ── 包的文件布局 ──
//
//     [模板代码字节][zip 负载][Trailer]
//
// Trailer 定长 384 字节，紧贴在 zip 之后。运行期从文件尾往前扫 magic 就能
// 知道「我是什么、负载在哪」。模板一般是一个「自己会读 Trailer 的可执行文件」，
// 于是同一个二进制三种角色：
//
//     无 trailer      → 开发机上的打包器（就是本库的 CLI）
//     LOPPESET        → 用户机上的安装器
//     LOPPEUNI        → 装完写下的卸载器
//
// ── 为什么「模板」是参数而不是内置 ──
//
// 打包器不该知道安装策略，也不该把某个产品的图标/EULA/快捷方式编进自己。
// 传什么模板，产物就执行什么安装逻辑 —— 这就是「通用」与「Loppe 专用」的边界。
//
// ── 设计约束（为了以后能直接改成类库/静态库）──
//
//   · 只依赖 C++17 标准库 + zlib，不依赖任何 UI/引擎/平台框架
//   · 不抛异常：所有入口返回 Result（status + message）
//   · 无全局状态、无单例、无隐藏 IO；同一进程内可并发调用（各自独立文件句柄）
//   · 平台差异只在 selfx::SelfPath() 与输出文件的可执行位（内部处理）
//   · 公开头只有这一个；zip / PE 解析全在 src/ 内部，不对外暴露
// ═══════════════════════════════════════════════════════════════════

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace selfx {

// 包格式版本。与 trailer 的二进制布局绑定：
//   2 = magic/formatVersion/payloadOffset/payloadSize/appName/appVersion/exeName/installDir
// 读端接受 <= 本值的包（向前兼容：老包永远能读）。
constexpr uint32_t kFormatVersion = 2;

// trailer 定长字节数（布局见 src/pack.cpp 的 Trailer 定义）
constexpr uint32_t kTrailerSize = 384;

// ───────────────────────────── 返回状态 ─────────────────────────────

enum class Status {
    Ok = 0,
    InvalidArgument,   // 参数不合法（目录不存在、输出路径为空……）
    IoError,           // 读写失败
    FormatError,       // 不是本格式的包 / zip 结构损坏
    TooLarge,          // 超出本写入器的能力（条目数 > 65535、单文件 > 4GB）
    Cancelled,         // 进度回调返回 false
};

struct Result {
    Status      status = Status::Ok;
    std::string message;   // 失败时给调用方看的完整句子（可直接打到日志）

    bool ok() const { return status == Status::Ok; }
};

// ───────────────────────────── 元数据 ─────────────────────────────

// 包里「用户看到的名字」。空字段由 Pack() 补缺省值，实际用了什么见 PackOutput。
struct Meta {
    std::string appName;      // 应用显示名（快捷方式名、卸载项 DisplayName）
    std::string appVersion;   // 版本；空 = 尝试从 srcDir/BUILD_VERSION.txt 推断
    std::string mainExe;      // 安装根目录里的主程序名；空 = appName 小写 + ".exe"
};

// 直接写进负载的内存条目（不来自磁盘，例如 EULA 正文）。
// 同名的磁盘文件请一并放进 excludeFileNames，否则包里会有两份。
struct MemoryEntry {
    std::string name;      // 包内路径（'/' 分隔）
    std::string content;
};

// 进度回调：name = 当前条目，percent = 0..100。返回 false 取消打包。
using ProgressFn = std::function<bool(const std::string& name, int percent)>;

// ───────────────────────────── 打包 ─────────────────────────────

struct PackRequest {
    // 代码字节的来源。必须是一个「能自己读 trailer」的可执行文件：
    //   · 打本平台包 → 传安装器 exe 自己
    //   · 打 Linux 包 → 传交叉编出的 ELF（在 Windows 上打也行）
    std::string templatePath;

    std::string sourceDir;    // 要打进负载的目录树
    std::string outputPath;   // 产物路径（已存在则覆盖）

    Meta meta;

    // 排除项：顶层目录名 / 任意层级文件名。留空 = 什么都不排除（显式优先；
    // 需要 loppe 那套缺省时，把 kDefaultExcludeDirs / kDefaultExcludeFiles 赋过来）。
    std::vector<std::string> excludeTopLevelDirs;
    std::vector<std::string> excludeFileNames;

    std::vector<MemoryEntry> memoryEntries;

    ProgressFn onProgress;   // 可为空
};

struct PackOutput {
    uint64_t fileSize    = 0;   // 产物总大小
    uint64_t payloadSize = 0;   // zip 负载大小
    uint64_t codeSize    = 0;   // 模板代码字节大小
    uint32_t entryCount  = 0;   // 负载条目数
    Meta     metaUsed;          // 实际写进 trailer 的元数据（含补过的缺省值）
};

// 打安装包。失败时 out 内容未定义，只信 Result。
Result Pack(const PackRequest& req, PackOutput* out);

// ───────────────────────────── 读包 ─────────────────────────────

struct PackageInfo {
    bool     isInstaller   = false;   // trailer magic == LOPPESET
    bool     isUninstaller = false;   // trailer magic == LOPPEUNI
    Meta     meta;
    uint64_t payloadOffset = 0;
    uint64_t payloadSize   = 0;
    std::string installDir;           // 只有卸载器会填
    uint32_t formatVersion = 0;

    // 有效文件尾：PE 被 Authenticode 签过时，证书表追加在物理末尾，
    // 真正的「内容尾」要往前收到证书表起点 —— 读端据此定位 trailer。
    uint64_t effectiveEnd  = 0;
    bool     signedPe      = false;
};

// 读包信息。签名过的包也能读（内部会解析 PE 的 Security Directory）。
// 不是本格式 → Status::FormatError。
Result Inspect(const std::string& packagePath, PackageInfo* out);

struct Entry {
    std::string name;
    uint64_t    size           = 0;   // 解压后
    uint64_t    compressedSize = 0;
    uint32_t    crc            = 0;
    uint16_t    method         = 8;   // 8 = deflate，0 = store
};

// 列负载条目（需要包带 payload）。
Result List(const std::string& packagePath, std::vector<Entry>* out);

// 按包内路径读单个条目到内存（不解压整棵树）。给「解压前先读包内配置」用，
// 如安装器读 install.cfg 决定向导显示哪些页。entryName 与 List() 返回的名字一致
// （UTF-8，'/' 分隔）；找不到 = FormatError。签名包也能读。
Result ReadEntry(const std::string& packagePath, const std::string& entryName, std::string* out);

// ───────────────────────────── 解压 ─────────────────────────────

struct ExtractOptions {
    // 逐条目回调（包内路径 + 0..100 百分比）。返回 false = 取消（Status::Cancelled）。
    ProgressFn onProgress;
};

struct ExtractOutput {
    uint64_t totalBytes = 0;   // 解出的总字节数
    uint32_t entryCount = 0;
};

// 把负载解到 destDir（目录自动建）。每个条目落地前与中央目录的 size/CRC 对账 ——
// 不一致 = 负载损坏，删掉半成品并失败（宁可装不上，也不留一个「装好了打不开」的 exe）。
// 重复解压是覆盖（不删旧文件）；「升级时清哪些旧目录」属于产品策略，由调用方用 List() 决定。
Result Extract(const std::string& packagePath, const std::string& destDir,
               const ExtractOptions& opt, ExtractOutput* out);

// ───────────────────────────── 卸载器 ─────────────────────────────
// 卸载器 = 安装器的代码段 + LOPPEUNI trailer。安装那一刻才有安装目录、也没有证书，
// 所以有两条路（机制见 README 的「卸载器签名」）：
//   · 包里带预签好的尾巴（SealUninstaller 封进 zip 注释）→ 拼回去，签名天然有效
//   · 没封过 → 现场生成一份无签名的（能卸 > 好看）

// 生成卸载器：优先用包里预签好的尾巴，否则按 installDir 现场生成。
Result MakeUninstaller(const std::string& packagePath, const std::string& installDir,
                       const std::string& outPath);

// 生成「待签名」的卸载器：代码段 + trailer（installDir 留空，装的时候从自身位置推断）。
// 签完名再 SealUninstaller 封回安装包。
Result MakeUninstallerStub(const std::string& packagePath, const std::string& outPath);

// 把签好名的 stub 尾部（trailer + padding + 证书表）封进安装包的 zip 注释。
// packagePath 必须**尚未签名** —— 改字节会让它自己的签名失效。
Result SealUninstaller(const std::string& packagePath, const std::string& signedStubPath);

// ───────────────────────────── PNG 文件 ─────────────────────────────

// 把磁盘上的 PNG 文件读成原始字节（打包期把产品给的图标塞进包用：install.cfg 的
// icon= / --icon 指到哪就读哪，读到的字节作为 MemoryEntry 进包）。
// 「是不是 PNG」只在校验这一刻把关 —— 签名不对 = FormatError，打不开 = IoError；
// 安装器写字节时不再看内容，所以坏图必须在这里拦下。
Result ReadPngFile(const std::string& path, std::string* out);

// ───────────────────────────── 杂项 ─────────────────────────────

// 解一段内存里的 raw deflate（wbits = -15）。给「编进 exe 的资源」用（如自带的图标）。
Result InflateRaw(const std::string& src, size_t expectedSize, std::string* out);

// ───────────────────────────── 杂项 ─────────────────────────────

// 当前可执行文件的绝对路径（打包时「把自己当模板」用）。
std::string SelfPath();

// loppe 那套排除表的缺省值，供调用方直接赋给 PackRequest（库本身不隐式使用）。
const std::vector<std::string>& DefaultExcludeDirs();   // build, .git
const std::vector<std::string>& DefaultExcludeFiles();  // 日志/更新残留/version.txt/EULA.txt

// 状态码 → 稳定的短名（日志用，不要拿来给用户看）
const char* StatusName(Status s);

}  // namespace selfx
