#pragma once
// 单实例：同一台机器只允许跑一个 LoppeRelay 窗口进程。
//
// 为什么必须有：两个实例会抢同一份 device.cfg / groups.cfg，还会各自绑发现端口、
// 各自向对端宣告同一个身份——对端会看到两台"同名不同端口"的设备来回抢占，
// 现象是设备卡片反复闪烁、传文件发到一半断掉。
//
// 做法：
//   Windows —— 命名互斥量 Local\LoppeRelay.SingleInstance.<发现端口>（Local = 当前登录
//              会话，多用户同时登录时各跑一个互不干扰），顺带把已有窗口提到前面。
//   Linux   —— $XDG_RUNTIME_DIR/lopperelay-<发现端口>.lock 上的 flock 排他锁（进程退出/
//              崩溃时内核自动释放，不会留下"僵尸锁"；锁文件本身留着无害）。
//
// 为什么名字里带端口：同一端口的两个实例才是真打架（抢配置文件、抢 UDP/TCP 监听、
// 向对端宣告同一个身份）。README 的"同机开两个进程互测"用不同 --port，因此仍然成立。
//
// 无头自检（--selftest / --bench）和界面检查（--check）不调用这两个函数：
// 它们是开发工具，必须能在程序开着的时候单独跑。

namespace app {

// 拿到实例所有权返回 true；同一端口已经有实例在跑时返回 false（调用方应直接退出）。
bool AcquireSingleInstance(int port);

// 正常路径不用调（进程退出时系统会收回）；给"拿不到就重开另一个身份"之类的场景预留。
void ReleaseSingleInstance();

}  // namespace app
