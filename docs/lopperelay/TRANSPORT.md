# 传输与剪贴板

> 📖 中文 | [English](TRANSPORT_EN.md)

## 文件传输（`transport/`）

**一条会话 = 一个读线程 + 一个写线程**（`transport::Worker`）。N 台设备 = N 条写线程同时发，
这就是"多线程发送"：慢的那台不挡快的那台。**同一条会话上的多个文件仍串行**——
一条 TCP 只有一个写方向，硬并行会把帧搅乱（对端按帧边界解包，混起来就全废）。

```
发件方（写线程）                        收件方（读线程）
  ── O 报价 {id,name,size} ────────────▶  建 .<id>.part
  ── D 数据块 #0 (64 KiB) ─────────────▶  追加；偏移必须严格连续，否则中止
  ── D 数据块 #1 … ───────────────────▶
  ── E 结束 {sha256} ──────────────────▶  校验 → flush → rename 成正名
  ◀────────────────────────── A 回执 {ok|错因}
```

- 线上是 `[1 字节类型][负载]` 的二进制帧：`O` 报价 / `D` 数据 / `E` 结束 / `A` 回执 / `X` 中止 / `C` 剪贴板
- **只有一条会话能有一个读者**：帧是有序的，回执和文件数据混在一条流里。
  所以"等回执"不能自己读——读线程收下来写进 `acks` 表，写线程 `ackCv.wait_for` 去表里等（上限 30 s）
- **原子落盘**：先写 `.{id}.part`，校验通过才 `rename`。中途断线只会剩下一个 `.part`，
  不会出现"看起来像完成、其实是半个文件"
- **收件目录**：默认 `~/Downloads/LoppeRelay`（没有 Downloads 就 `~/LoppeRelay`），`--inbox=` 可改
  - Android 用应用专属外部目录 `Android/data/com.example.lopperelay_android/files/LoppeRelay`
    （外部目录不可用时退回内部 `files/LoppeRelay`）。用文件管理器或
    `adb pull /sdcard/Android/data/com.example.lopperelay_android/files/LoppeRelay/` 取出
- **离线排队**：会话没建起来时任务是 `Queued`，`PeerLink::SetOnSession` 打开会话时自动起 Worker 开送
- **进度**：界面每 120 ms 取一次快照（`jobs()`），不用每块都通知。
  进度条是十个小方块而不是一根伸缩条：引擎的 `width` 只有 100% 可靠，
  十格各自固定宽度、填几格就是几成

## 剪贴板同步（`ClipboardSync`）

**轮询，不用钩子**：每 400 ms 看一眼 `GetClipboardSequenceNumber()`，变了才读内容
（钩子要窗口句柄 + `WM_CLIPBOARDUPDATE` 消息循环，为一个功能改窗口过程不划算）。

- 收到远端的内容会写回本地剪贴板，这又会让序号变——**防回环靠 `suppressSeq_ + lastApplied_` 双条件**：
  自己刚写进去的那一次序号直接跳过，内容和对端一样就不再往回发
- 历史最多 40 条，相同内容提到最前；判 `http(s)://` 前缀为"链接"，其余是"文本"
- 页脚开关 = `SetEnabled(false)` 时只停同步（不广播、不接收），本机历史照记、"复制"照用

## 传文件自检

传输自检在内存里跑完整一次收发（两个 `TransferService` + 一对 `MemoryChannel` 会话），覆盖：
线格式编解码往返、文件名清洗、**摘要不符必须拒且不落正名**、**偏移不连续必须中止**、
剪贴板类型判定、端到端 300 KiB+7 字节内容一致且无 `.part` 残留。

```
build/Debug/LoppeRelay.exe --selftest
```

## 传一个文件（命令行）

第一台认证完成后自动发出：

```
build/Debug/LoppeRelay.exe --name=甲 --port=47811 --inbox=D:/收件箱A
build/Debug/LoppeRelay.exe --name=乙 --port=47812 --inbox=D:/收件箱B --send=D:/big.bin
```
