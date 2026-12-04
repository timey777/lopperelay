// ═══════════════════════════════════════════════════════════════════
// template/installer/main.cpp — 安装器模板的入口
//
// 机制（打包 / 向导 / 安装 / 卸载 / 快捷方式 / 文件关联）全在
// thirdparty/selfx 的 libselfx_core.a 里；这里只填 ProductHooks。
//
// 默认是「通用安装器」：不替任何产品编身份，装谁、叫什么、要不要 EULA，
// 全看包里的 install.cfg。要产品专属观感，就在这填 hooks：
//   hooks.displayName = "my_installer";
//   hooks.wizardLui   = kMyWizardLui;     // 一整份 .lui（见 tools/selfx/core/wizard_lui_base.h）
//   hooks.defaults    = ...;              // 包里没 install.cfg 时的兜底配置
//   hooks.extraPackEntries = ...;         // 打包时附加条目（如文件类型图标 .ico）
// ═══════════════════════════════════════════════════════════════════
#include "installer_app.h"

int loppe_install::InstallerProductMain(int argc, char** argv)
{
    loppe_install::ProductHooks hooks;
    hooks.displayName = "installer";
    // 其余留空 = 纯通用：只认包里的 install.cfg
    return loppe_install::RunInstallerApp(argc, argv, hooks);
}

// 控制台子系统（Linux）的入口；Windows Release 走 libselfx_core 里的 wWinMain。
int main(int argc, char** argv)
{
    return loppe_install::InstallerProductMain(argc, argv);
}
