# 手机麦克风给电脑用

> 📖 中文 | [English](MICROPHONE_EN.md)

把手机麦克风的声音实时传到电脑，让电脑把它当成一个麦克风设备（微信 / Zoom / 系统录音都能选到）。**开关在手机端，默认关**——只有你点了才采集，避免一直开着耗电。电脑端装上虚拟麦克风后默认就接收。

## 怎么用

1. **Windows**：驱动已随安装包带上，**安装时就会自动静默安装**。安装器启动时自己提权（开头弹一次 UAC，点"是"），之后解压、收尾装驱动都在同一个管理员进程里完成，驱动安装程序不会再弹二次 UAC；若系统策略要求确认驱动发布者，Windows 仍可能弹一次"安装此设备软件"，点"安装"。装完安装向导的完成页会出现「需要重启电脑才能完成安装。立即重启」勾选框，点完成即重启（去掉勾选则稍后自己重启）。如果安装时没装成（点了 UAC 的"否"），程序首次启动还会再试一次；也可随时执行 `LoppeRelay.exe --install-mic-driver` 手动触发。**是否已装只看有没有 `CABLE Input`**——装了 Voicemeeter 不算，因为它的输入端要混音台正在运行且路由到 B1 才有声。写声音优先找 `CABLE Input`（对应随时可录的 `LoppeRelay Output`），没有才退回 `Voicemeeter Input`。装完重启后在会议/语音软件里把麦克风选为 `LoppeRelay Output (VB-Audio Virtual Cable)`。
   **Linux**：无需额外安装。程序用 `pactl` 建一个名为 `lopperelay_mic` 的 null sink，把声音写进去；在 Zoom / 系统声音设置里选它的 `Monitor of LoppeRelay Mic` 当麦克风。需要机器上有 PulseAudio（`pactl` 和 `libpulse-simple.so.0`）。
2. 手机和电脑用**同一密码**组，互相认证（设备卡上的点亮起）。
3. 手机界面找到「麦克风给电脑」开关，打开。第一次会弹权限，允许。
4. 电脑端在目标应用里选虚拟麦克风为输入设备，就能听到手机的声音。

关闭开关即停止采集和推流，不再耗电。手机切到后台 / 锁屏后采集仍继续（前台服务保活），直到你手动关。

## 实现

### 分层

```
手机 AudioRecord (Java, 8kHz 单声道 16bit)
   → JNI onMicFrame(short[]) → AndroidRuntime → MainScene → 默认组的 MicBridge
   → μ-law 编码 → TransferService 广播 MicOn/MicPcm/MicOff（走已认证的加密会话）
   → 电脑 LoppeRelayService 的 MicBridge 收到 → μ-law 解码回 PCM
   → IMicSink：Windows WASAPI 写 CABLE Input / Linux PulseAudio 写 null sink
```

### 协议（`transport/wire.h`）

在原有 `[1 字节类型][负载]` 二进制帧上加了三种消息：

| 类型 | 字节 | 负载 |
|---|---|---|
| MicOn | `M` | 流 id + 采样率 |
| MicPcm | `N` | 流 id + 单调序号 + μ-law 字节（一段 20ms） |
| MicOff | `F` | 流 id |

流 id 一次推流一个，关流带回同一个。序号单调递增，接收端丢重复 / 乱序帧。所有消息走已认证会话，和文件、剪贴板共用一条加密通道——密码和密钥不上网。

### 编码（`transport/ulaw.h`）

G.711 μ-law：16-bit PCM → 8-bit，8 kHz 单声道，64 kbps，20 ms 一帧（160 采样 = 160 字节 μ-law）。编解码都在 core，两端共用一份；自检覆盖全值域往返误差和批量编解码。

### 发送（`MicBridge::BeginStream / PushFrame / EndStream`）

手机端用"被动推帧"模式：AudioRecord 的阻塞读天然在 Java 线程，采满一帧通过 JNI 推进来，core 只负责编码和广播。没有 C++ 采集线程。开关默认关，开时 `BeginStream` 广播 MicOn，每帧 `PushFrame` 广播 MicPcm，关时 `EndStream` 广播 MicOff。

### 接收（`MicBridge::OnMicOn / OnMicPcm / OnMicOff`）

电脑端同时只接一个活跃流：新 MicOn 覆盖旧的（多个手机同时推流要做混音，当前不支持）。收到 MicPcm 解码成 16-bit PCM 喂给 `IMicSink`。缓冲不足时丢帧——实时音频宁可丢一帧，也不能积压延迟。

**后加入补收**：手机先开麦克风、电脑后连上时，`MicOn` 广播给 0 个人已经丢了，之后只有 `MicPcm` 陆续到达。接收端收到不认识的流 id 的 `MicPcm` 会按新流自动接管（打开输出、从该帧开始收），不依赖重发 `MicOn`。

### 平台输出（`lopperelay-desktop/src/mic_output_*.cpp`）

- **Windows**：COM 枚举渲染端点，优先找 VB-CABLE 的 `CABLE Input`（没有才退回 `Voicemeeter Input`），`IAudioClient` 共享模式推 PCM，带 `AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY`（设备混音格式通常是 48 kHz 立体声，8 kHz 单声道不带这两个标志会被拒）。GUID 本地定义（MinGW 不导出这些符号）。找不到虚拟音频线就静默不出声，不影响其它功能。
- **Linux**：构建环境没有 libpulse 静态库，所以运行时 `dlopen("libpulse-simple.so.0")` 加载 `pa_simple_*`，编译期零依赖。先 `pactl load-module module-null-sink` 建 sink，PCM 写进去。

### Windows 驱动自动安装（`lopperelay-desktop/src/mic_driver_win.cpp`）

驱动包放在 `lopperelay-desktop/driver/`，`install.cfg` 的 `include` 把它落成 exe 同级的 `driver/`。其中 64 位 INF（`vbMmeCable64_*.inf`）只改了 `[Strings]` 里的 `VBCABLE.INPUTNAME`（`CABLE Output` → `LoppeRelay Output`，即录音端显示名，`CABLE Input` 不动）；x64 的 `.cat` 只签了 `.sys`、不含 INF 哈希，所以改这行不影响驱动签名校验，`.sys`/`.cat`/安装程序全部原样。32 位 INF 未改（其 `.cat` 含 INF 哈希，改了会破坏签名）。**提权**：安装器在 `selfx::RunApp` 里判定为安装角色且当前进程未提权时，用 `ShellExecuteEx(runas)` 重开自己（UAC 只在启动时弹一次），整个安装流程和收尾都在管理员令牌里执行。**安装器界面**：`lopperelay_installer/wizard_lui.h` 通过 `ProductHooks::wizardLui` 提供整份自定义界面（品牌色 + 卡片）；进度页有两条进度条——总安装进度（解压 80% + 写配置与集成 8% + 收尾 11%）和「虚拟麦克风驱动」子进度。**安装时**：`lopperelay_installer/main.cpp` 通过 `ProductHooks::postInstall` 在安装器进程内调用 `driver_post.h::InstallBundledMicDriver`：先枚举 `CABLE Input`（已有就跳过），再直接启动随包 `driver/VBCABLE_Setup_x64.exe -i -h`（已在管理员进程内，不用 `runas`），按耗时 + 驱动文件/服务注册情况把驱动安装进度（0→94%，退出后 100%）和阶段文案回传给向导；安装成功返回退出码 `3010`（需要重启），安装向导据此在完成页显示「立即重启」勾选框并在点完成时重启系统，同时完成页文本不再走命令行钩子。**兜底**：`main.cpp` 单实例确认后、建窗前仍会调 `EnsureInstalled` 再试一次（安装时取消或未触发的情况）；`LoppeRelay.exe --install-mic-driver` 保留为手动强制重装入口。UAC 被取消或装完都写 `HKCU\Software\LoppeRelay\VbCableSkipped=1`，之后启动不再重复弹；`--install-mic-driver` 忽略该标记强制重装。安装器提权后自身不会再弹 UAC；若系统策略仍对驱动发布者弹信任提示（VB-Audio 官方说明这是系统对话框），那是 Windows 弹的，脚本无法绕过；装完必须重启才注册音频端点。

**VB-CABLE 是 VB-Audio 的 donationware**。官方许可（`vb-audio.com/Services/licensing.htm`）允许基础版 AS IS 随应用捆绑、嵌入安装器静默安装，条件是：文档标明来源 `www.vb-cable.com` 与 donationware 属性、企业/机构批量部署另购 license。**A+B / C+D 版不许捆绑**，这里只带基础版。驱动自带的 `driver/readme.txt` 未改，保留其来源与捐赠声明。

## 权限与省电

- Android 申请 `RECORD_AUDIO`，第一次开麦克风时弹，拒绝则不采集。
- 前台服务声明 `dataSync|microphone` 类型（Android 14+ 要求），保证锁屏后采集线程不被冻结。
- 开关关闭时 `AudioRecord.release()`，麦克风硬件真正释放，不耗电。
- 没有在线设备时广播返回 0，帧被静默丢弃，采集仍在进行（因为用户开着开关）；关掉开关才停。

## 自检

`--selftest` 包含三项音频测试：μ-law 往返、三种麦克风消息的编解码、以及一条内存管道上的端到端推流（假采集源 → 编码 → 广播 → 解码 → 假输出设备，验证收到足够 PCM）。
