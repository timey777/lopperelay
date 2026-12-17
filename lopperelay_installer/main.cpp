// ═══════════════════════════════════════════════════════════════════
// lopperelay_installer/main.cpp — LoppeRelay 安装器入口（薄壳，只填 ProductHooks）
//
// 机制（打包 / 向导 / 安装 / 卸载 / 快捷方式 / 文件关联）全在
// thirdparty/selfx 的 libselfx_core.a；产品专属部分在这里注入：
//   · wizardLui  = kWizardLuiLoppeRelay  整份自定义安装界面（wizard_lui.h）
//   · postInstall = InstallBundledMicDriver  安装收尾在安装器内装随包驱动并上报进度
//     （安装器启动时已自行提权，整个流程一次 UAC；不再运行 LoppeRelay --install-mic-driver）
// ═══════════════════════════════════════════════════════════════════
#include "installer_app.h"

#include <memory>
#include "checkbox_factory.h"
#include "driver_post.h"
#include "wizard_lui.h"

int loppe_install::InstallerProductMain(int argc, char** argv)
{
    loppe::ControlFactory::setInstance(std::make_unique<lopperelay_installer::CheckboxFactory>());

    loppe_install::ProductHooks hooks;
    hooks.displayName = "installer";
    hooks.wizardLui = loppe_install::kWizardLuiLoppeRelay;
    hooks.postInstall = [](const std::string& dir,
                           const std::function<void(int, const std::string&)>& report,
                           std::string* err) {
        return loppe_install::InstallBundledMicDriver(dir, report, err);
    };
    return loppe_install::RunInstallerApp(argc, argv, hooks);
}

// 控制台子系统（Linux）的入口；Windows Release 走 libselfx_core 里的 wWinMain。
int main(int argc, char** argv)
{
    return loppe_install::InstallerProductMain(argc, argv);
}
