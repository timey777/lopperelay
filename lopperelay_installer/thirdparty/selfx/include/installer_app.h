#pragma once
// ═══════════════════════════════════════════════════════════════════
// tools/selfx/core/installer_app.h — 安装器进程的通用入口（产品方只填 ProductHooks）
//
// 一个 exe 三种角色（判定依据 = 包里的 trailer，读法在 selfx）：
//   · 没有 trailer        → 开发机上的工具：pack / stub / seal / list / preview
//   · trailer = 安装包     → 用户机上的安装器：双击开向导（或 --silent --dest …）
//   · trailer = 卸载器     → 装完写下的 uninstall：卸自己那一份
//
// 这一层只认 install.cfg 和 ProductHooks，不认识任何产品：
//   loppe_installer 传 loppe 的默认配置 + 品牌资源；selfx_installer 传空白默认（只认 install.cfg）。
// ═══════════════════════════════════════════════════════════════════

#include <functional>
#include <string>
#include <vector>

#include "install_config.h"
#include "selfx.h"

namespace loppe_install {

struct ProductHooks {
    // 用法说明里显示的程序名（"selfx_installer" / "loppe_installer"）
    std::string displayName;

    // 包里没有 install.cfg 时的兜底产品配置（老包 / 裸工具）。
    // 通用模板留空：没有配置就当「不是安装包」，不替产品编一个身份。
    InstallConfig defaults;

    // 打包时附加的产品条目（打进负载，但不进 install.cfg）：比如文件类型图标 .ico。
    // 空 = 不加。
    std::vector<selfx::MemoryEntry> (*extraPackEntries)() = nullptr;

    // pack 时负载里排掉的东西；空 = 用 selfx 的通用缺省（见 selfx.h）。
    std::vector<std::string> excludeDirs;
    std::vector<std::string> excludeFiles;

    // 向导界面：一份**完整**的 .lui（页树 + 样式），整份替换通用那份
    // （core/wizard_lui_base.h）。空 = 用通用那份。
    const char* wizardLui = nullptr;

    // 安装成功后的产品收尾（Windows）：安装目录下的相对路径，例如 "LoppeRelay.exe"
    // 或 "driver/setup.exe"。安装向导在解压 + 集成完成后直接运行它并等它结束
    // （需要提权的步骤由收尾程序自己发起，这样不需要提权时不会白弹一次 UAC）；
    // 退出码 3010 / 1641 视为「已完成但需要重启」→ 完成页出现「立即重启」勾选框。
    // 空 = 不做收尾。
    const char* postInstallExe = nullptr;
    const char* postInstallArgs = nullptr;

    // 进程内收尾步骤（带进度，优先于 postInstallExe）：产品在自己的代码里实现
    // （例如安装随包的虚拟麦克风驱动）。参数 dir = 安装目录；report(percent 0..100, 状态文案)
    // 回传子步骤进度（向导进度页显示独立的驱动进度条）；err 填失败原因。
    // 返回 0 = 成功、3010 / 1641 = 成功但需要重启 → 完成页「立即重启」勾选框、其他 = 失败。
    // 空 = 不用。
    std::function<int(const std::string& dir,
                      const std::function<void(int, const std::string&)>& report,
                      std::string* err)> postInstall;
};

// 安装器进程入口（产品 main 只调它）。
int RunInstallerApp(int argc, char** argv, const ProductHooks& product);

// 产品 exe 的入口（每个产品在自己的 main.cpp 里实现，注入自己的 ProductHooks）。
// Windows 的 GUI 子系统（Release 无控制台）由 platform_win.cpp 的 wWinMain 调它。
int InstallerProductMain(int argc, char** argv);

}  // namespace loppe_install
