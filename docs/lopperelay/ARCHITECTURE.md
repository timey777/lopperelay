# 架构与设计约定

> 📖 中文 | [English](ARCHITECTURE_EN.md)

## 三层结构（发现 / 连接 / 应用）

每层只认识下面一层的接口，换实现不动上层：

```
应用（界面）
   │  只跟 LoppeRelayService 打交道（门面）
LoppeRelayService ──┬── Identity        密码 → tag / authKey
               ├── DeviceRegistry  设备列表（观察者）
               ├── IPeerSource     发现策略：LanPeerSource / LocalPeerSource
               ├── PeerLink        会话管理：要连谁、连上没有
               ├── TransferService 任务队列 + 每会话一对收发线程
               └── ClipboardSync   轮询本地剪贴板 ↔ 会话
                        │
        ┌───────────────┴────────────────┐
   IPeerLinkSink（发现层 → 连接层）    IByteChannel（字节流）
        │                                 │
   LanPeerSource                   TcpChannel / MemoryChannel
                                          │
                                   SecureChannel（装饰器：加密 + 防重放）
                                          │
                                     ISeal（策略：ChaCha20+HMAC）
```

`lopperelay-core` 不依赖 loppe 引擎：线程、socket、加密都在库里，界面只收回调。谁都能编（桌面 / 安卓 / 命令行 / 将来 ESP32）。

## 设计约定

- **身份 = 密码**。密码相同就自动互相发现，不同就完全看不见。没有"添加设备"。
- **界面不碰业务**：Scene 只做"模型 → 控件"的同步，可重放（`onControlsSynced` 每次都会来）。
- **卡片只在 core 里生成一次**（`lopperelay::BuildDeviceRowsDsl`），两端只管样式。
  所以**改卡片结构要改 core**，只改 `.lui` 不生效；能改的只有 class 对应的样式。
  class 契约：`device / device-off / dev-icon / dev-icon-off / ic-screen / ic-phone /
  dev-main / dev-name / dev-name-t / dot / dot-off / dot-warn`。
  桌面端把它们摆成横排（`.devices` 一行），安卓端摆成竖排（`.rows` 一列）。
- **左栏是一整块**（`lopperelay::BuildFilePaneDsl`）：收件箱组 + 发件箱组一次生成、一次挂载。
  class 契约：`group / group-fill / group2 / ghead / glabel / gpath / rows /
  row / row-fail / ri / ri-t / ri-fail / rmain / rname / rname-t / rpct / rpct-done /
  rpct-fail / rmeta / bar / seg / seg-on / seg-fail`；
  剪贴板：`clip / clip-sel / ckind / ckind-t / cbody / ctop / ctop-t / ctext`。
- **界面上不放说明性文字**。没有副标题、没有"拖文件到这里"、没有状态条：
  身份在标题栏的 chip 里，谁在线看卡片右边的点（绿 / 橙 / 灰），
  队列数在发件箱那一栏，路径在分组标题右边。同一个事实只说一次。
  加字之前先问"布局能不能自己说明"。
- **层级只留三层，靠字号 + 灰度区分，不靠颜色**：
  设备名 14（最重）→ 栏标题 12 加粗（区域）→ 分组标题 11 灰（子区）→ 元信息 10 更灰。
  **绿色只表示"活的"**：在线点、开关、选中行、刚收到。文字一律不用绿色，
  否则强调色一多就没有强调（次要动作 `打开目录` 用灰，悬停才变绿）。

## 引擎 / 宿主边界

引擎只管"按下的事实可查、丢了能自愈"（指针记账 + 逐帧对账）；窗口装饰、命中仲裁策略归宿主。
