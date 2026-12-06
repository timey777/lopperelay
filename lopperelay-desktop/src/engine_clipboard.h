#pragma once

// 把 core 的 transport::IClipboard 接到引擎的 loppe::Clipboard（进程级、线程安全、
// 文本 + 文件列表三端统一）。在创建场景之前调一次即可。
//
// 为什么要在应用层接这一层：
//   core 刻意不依赖引擎（安卓直接编 core 源码），所以它只留了抽象 + 工厂注入点；
//   桌面端在这里把 iOS/Windows/Linux 的差异全交给引擎，core 那套 Win32 实现就成了
//   没有引擎时的兜底。
void InstallEngineClipboard();
