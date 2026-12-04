#pragma once
// ═══════════════════════════════════════════════════════════════════
// tools/selfx/include/install_config.h — 通用安装器的「产品配置」（包格式的一部分）
//
// 这个文件在 core/include 里：install.cfg 是包的通用配置条目，打包端（selfx /
// loppe-cli / loppe_installer pack）和通用安装器都用它 —— 不含任何具体产品信息。
// 产品特有（loppe 的 EULA/.lui/发布者）只在 install_config_loppe.cpp 里生成。
//
// 一份 exe 通吃所有产品：装什么、叫什么、要不要 EULA、要不要文件关联，
// 全从包内 install.cfg 读（打包时写进去），不再编译期写死成 loppe。
//
// 这个文件就是「通用」与「产品特有」的边界：
//   · 通用安装器（向导 / 解压 / 快捷方式 / 卸载项 / PATH / 卸载器）不认识任何产品；
//   · 产品特有（EULA 正文、.lui / MIME 关联、发布者、品牌文案）是这个结构里的字段；
//   · loppe 打包写全这些字段（行为与从前一致）；relay 之类只写名字/版本/主程序，
//     于是向导自动跳过 EULA 页、不建文件关联。
//
// 包内没有 install.cfg（老包 / 别的打包器打的）→ LoadInstallConfig 返回 false，
// 安装器回退到编译期默认（loppe 那套），保证旧包照装不误。
//
// 格式：UTF-8 文本，每行 `key=value`；值要多行时，续行以空白开头（见 Serialize）。
// 未知 key 忽略，缺字段留空 —— 不因为多写一个键就装不上。
// ═══════════════════════════════════════════════════════════════════

#include <string>
#include <vector>

#include "selfx.h"

namespace loppe_install {

// 包内配置文件名（固定；打包端与安装端都用它）
extern const char* const kInstallCfgName;   // "install.cfg"

struct InstallConfig {
    // 名字三件套：与 trailer 同源（Pack 时写进 trailer），这里复读一份，
    // 让「产品信息只从一处读」成立 —— 安装器不必再翻 pack_meta.h。
    std::string appName;
    std::string appVersion;
    std::string mainExe;

    std::string publisher;       // 卸载项 Publisher；空 = 退到 appName
    std::string shortcutDesc;    // 快捷方式备注，可含 {app}；空 = 通用 "{app}"
    std::string eulaZh;          // 中文 EULA 正文；空 = 不显示 EULA 页
    std::string eulaEn;          // 英文 EULA 正文；空 = 同上（语言缺失时退回另一种）
    std::string assocExt;        // 文件关联扩展名（含点，如 ".lui"）；空 = 不建关联
    std::string assocProgId;     // 关联 ProgID（如 "Loppe.lui"）
    std::string assocDesc;       // 类型说明，可含 {app}（资源管理器「类型」列 / MIME comment）
    std::string assocMime;       // Linux MIME 类型（如 "application/x-lui"）；空 = 从扩展名推
    // 图标：都是**包内相对路径**（打包时放进负载），空 = 不设（窗口用系统默认、
    // 文件类型图标退回主程序自带的图标）。产品自带图标，安装器本身不含任何品牌图。
    std::string icon;            // .png：向导窗口/任务栏图标 + Linux .desktop 图标
    std::string assocIcon;       // .ico：文件类型图标（资源管理器「类型」列）

    bool wantsEula()   const { return !eulaZh.empty() || !eulaEn.empty(); }
    bool wantsAssoc()  const { return !assocExt.empty() && !assocProgId.empty(); }
};

// 从 UTF-8 文本解析（容错：坏行忽略、BOM 去掉、键/值两端空白裁掉）。
InstallConfig ParseInstallConfig(const std::string& text);

// 序列化成可写进包的 UTF-8 文本（多行值用续行，键顺序固定、便于人读）。
std::string SerializeInstallConfig(const InstallConfig& cfg);

// 从安装器自身（当前 exe / ELF）的包中读 install.cfg 并解析。
// 成功 = true；没有这个条目 / 解析不了 = false（调用方回退编译期默认）。
bool LoadInstallConfig(const std::string& selfPath, InstallConfig* out);

// loppe 的编译期默认配置（见 install_config_loppe.cpp）：只用于兼容没有 install.cfg 的
// 老包，以及 loppe 打包端生成 install.cfg 时。通用安装器主体不调它。
// 声明在此、实现在 installer 工程 —— core 本身不认识 loppe；链接 core 但不链 installer
// 的打包端（selfx / loppe-cli）不要调它，自己给 InstallConfig 即可。
InstallConfig LoppeDefaultInstallConfig();

// 把一份产品配置变成要写进包的内存条目：install.cfg + （有协议时）EULA.txt。
// 打包端把返回的条目 push 进 req.memoryEntries 即可；EULA.txt 用中英对照，
// 与安装向导显示的是同一份来源（cfg 里的 eulaZh/eulaEn）。
std::vector<selfx::MemoryEntry> InstallCfgEntries(const InstallConfig& cfg);

}  // namespace loppe_install
