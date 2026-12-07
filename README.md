# LoppeRelay

跨设备投递箱 + 剪贴板。三个工程，一套核心逻辑：

| 工程 | 是什么 | 产物 |
|---|---|---|
| `lopperelay-core` | 通用库：身份派生、设备模型、设备列表、行 DSL 生成 | `build/<配置>/liblopperelay_core.a` |
| `lopperelay-desktop` | Windows / Linux 桌面端 | `build/<配置>/LoppeRelay.exe` |
| `lopperelay-android` | 安卓端 | `build/<配置>/LoppeRelay.apk` |

本目录是**解决方案**：引擎包（`thirdparty/`）、引擎文档（`docs/`）和 AI 说明（`AGENTS.md`）
都只留根上这一份，子工程里没有。

## 构建

在解决方案根一条命令编全部（core 由 `lopperelay-desktop` 的 `addsub` 引入，引擎会自动先编库再链）：

```
loppe-cli build . Debug          # → build/Debug/{liblopperelay_core.a, LoppeRelay.exe, LoppeRelay.apk}
loppe-cli build . Release
loppe-cli config . Debug         # 只解析并打印清单，不编译
```

只编一个：`loppe-cli build . Debug --targets=lopperelay_desktop`（进子目录 `loppe-cli build . Debug` 也行）。
产物统一落解决方案根的 `build/<配置>/`。

安卓直接编 core 源码，不链桌面那份 `.a`：`.a` 是平台产物（Windows 的 `.a` 进不了 APK），
而 core 是纯逻辑、无平台依赖。一份源码同时进两端，比维护两套构建配置省事。

## 当前实现到什么程度

**已通过**：密码 → 身份（tag / 指纹 / authKey）、设备模型、观察者式的设备列表、
行 DSL 生成、**局域网发现**、**握手（挑战应答 + 会话密钥）**、**加密会话**、
**文件传输**（多会话并发、进度、原子落盘、SHA-256 校验、离线排队）、
**剪贴板双向同步**、**多组并行**、**发送确认**、**按组分目录**、**随机设备名**。

界面上不再有示例数据：收件箱、发件箱、剪贴板三栏都是真实数据。

| 块 | 状态 |
|---|---|
| 身份 / 设备带 | 真实（发现 + 逐台认证；设备卡带组名小标） |
| 发件箱 | 真实（`--send=` / 拖到设备卡直发 / 拖到空白弹窗选人；十格进度条） |
| 收件箱 | 真实（收到即落盘，`.part` → 校验 → 改名，按组分目录） |
| 剪贴板 | 真实（文本双向同步，开关默认：共享组关 / 自建组开，可切换并落盘；40 条历史） |
| 多组 | 默认共享组 + 自建组同时在线，设置弹窗里管理 |
| 发送确认 | 共享组发文件要先问对方同意；自建组免确认 |

### 组与发送确认

程序启动就有一个**默认共享组**（密码 `lopperelay-demo-2026`），所有装了的人自动同组。
点标题栏「设置」可以：
- 改这台设备的名字（启动本来就是随机的，如"安静的水獭"）；
- 新增自己的组（设组名 + 密码，至少 10 位）——同密码的人互相可见。

两组的区别：
- **共享组**：发文件要先弹窗问对方"接收/拒绝"，对方同意后才推数据；剪贴板同步默认**关**。
- **自建组**：发文件、剪贴板都免确认；剪贴板同步默认**开**，收到的文件落在
  `收件根目录/<组名>/`，共享组落在 `收件根目录/共享/`。

剪贴板开关在右侧页脚（`同步剪贴板`），改完立刻写进 `groups.cfg`（`clipboard=0/1`）；
它只控制**跨设备同步**，本机历史和"复制"始终可用。

协议上加两条消息 `Q Request`（能不能发）/ `P Permit`（同意与否），只在共享组走；
自建组行为与加之前完全一样。密码**只存在内存**，进程退出即丢，组也不落盘。

### 拖放发送

- 拖到某张**设备卡**上 → 直接发给那台（drop 回调瞬间取光标位置 + 控件命中）。
- 拖到**空白处** → 弹「发给谁」选择框，列出所有已认证设备（带组名）。
- 命令行 `--send=` → 等第一台设备认证后自动发。

**还没做**：

1. **组配置持久化**：组和密码只在内存，重启要重新加自建组（密码不落盘是有意的）。
2. **安卓端收件箱/发件箱界面**：能收文件、能确认、能加组，但没有桌面那样的传输面板。
3. **剪贴板图片**：只同步文本和链接（`CF_UNICODETEXT`）。
4. **设置弹窗的"打开组目录"**：自建组按组分目录落盘，但界面上还没有逐组的"打开目录"入口。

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

`lopperelay-core` 仍然不依赖引擎：线程、socket、加密都在库里，界面只收回调。

## 握手与加密会话（`link/`）

一台机器开一个 TCP 端口等连接（端口是系统分配的，不写死，同机多开也不会打架），
发现层把它写进广播包，于是"看见"之后就能直接连过去。

```
RLY1\t<tag>\t<id>\t<platform>\t<tcpPort>\t<name>
```

握手四步（`link/handshake.cpp`）：

```
拨号方                                    监听方
  ── HELLO 名片 + nonceA ────────────────▶  比 tag，不对就静默挂断
  ◀───────────────── CHAL nonceB ─────────
  ── PROOF HMAC(authKey,"dialer",…,名片) ─▶  验不过同样静默挂断
  ◀──── OK HMAC(authKey,"listener",…,名片) ─
```

- **密码和 authKey 从不上线**，线上只有 nonce 和 HMAC，抓包拿不到东西
- 验不过一律**不回包直接关**：回一句"密码错误"等于给对方一个在线猜密码的探针
- **双向都验**：只验拨号方的话，中间人可以假冒监听方收文件
- 会话密钥 `HKDF(authKey, salt = nonceA||nonceB) → 128 字节`，两个方向各 64（32 加密 + 32 校验）
- 每帧一个单调序号，既当 ChaCha20 的 nonce，也在校验范围里 —— 重放、乱序、改一个字节都会被丢

只说"为什么不是 XChaCha20-Poly1305"：Poly1305 的 26 位分段乘法很容易写出边界 bug，
而 ChaCha20 + HMAC-SHA256（加密后 MAC）是同样被认可的组合，代码少一半、出错面小。
`ISeal` 是接口，将来要换随时换。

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

## 局域网发现（`LanPeerSource`）

一台机器一个 UDP 多播端点（默认 `239.255.42.99:47811`），周期 40 秒（±20% 抖动）播一次自己的名片：

```
RLY1\t<tag>\t<id>\t<platform>\t<tcpPort>\t<name>
```

- **tag** 由密码派生（`PBKDF2(pwd, "lopperelay-tag-v1")` 取 10 字符），只用来找同类，
  不含密码信息；`id` 是 `tag + 设备名` 的摘要，重启不变
- 收到包先比 tag：**不一样就直接丢掉**（不记录、不回包、不显示）——「密码不同互相看不见」就这一行
- 120 秒没再听到就判离线：卡片变灰，设备留在列表里（离线排队是设计的一部分，不是消失）
- **听到组播点名就单播回一张名片**（`RLYR`，同一个来源 5 秒最多回一次）。这是"让对方立刻看见我"
  的快速通道：对方那一侧的下行组播可能根本到不了（手机 WiFi 的 IGMP snooping 会丢组播帧），
  它只能等自己那一轮网段扫描（最多 10 秒）。所以这条**不能**加"只对新设备回"之类的前置条件——
  一旦把"它原来是不是在线"判错，就变成单向可见：一个看得见另一个，另一个一直看不见它。
- 组播不通的地方（跨网段 / AP 隔离 / 虚拟机 NAT）靠单播点名：已知地址每 10 秒点一次，
  网段整扫 10 秒一轮（253 个地址分 64 个一拍发，削峰）。**所以最坏情况 10 秒左右就能发现**
- 收包在后台线程，**不碰 registry**：有变化就 `UiDispatcher::post` 回 UI 线程再改列表
  （引擎的约定：控件不是线程安全的）
- **Android 必须持有 `WifiManager.MulticastLock`**（`LoppeRelayKeepService`，放服务里是为了
  划掉界面后仍然有效）：Manifest 里申请权限不够，WiFi 芯片会过滤组播帧，不拿锁就只广播得出自己、
  看不到别人。还要和电脑在同一个局域网（模拟器 NAT / 蜂窝网络 / AP 隔离都不行）
- 万一安卓上枚举不出网卡（SELinux 拦 ioctl、只有 IPv6 的半截状态），发现层会拿"默认路由的出口
  地址"按 /24 当成一块网卡兜底：不加组至少还能扫网段，否则就是"能被看见、永远看不见别人"

一台机器上就能验：开两个进程，同密码互相可见并互相认证，不同密码互相不可见、也不握手。
**同机自测必须给不同的 `--port`**：窗口进程是单实例的（同一发现端口只允许一个，否则两个实例
抢同一份 `device.cfg` 和同一个 UDP/TCP 端口，对端会看到两台同身份设备反复抢占）。

```
build/Debug/LoppeRelay.exe --name=笔记本 --port=47811
build/Debug/LoppeRelay.exe --name=我的手机 --port=47812   # 两边日志都会出现 "[link] 已认证 …"
build/Debug/LoppeRelay.exe --name=陌生人 --port=47813 --password=another-password-xyz   # 看不见前两个
build/Debug/LoppeRelay.exe --demo               # 不碰网络，回到三台假设备
```

传一个文件（第一台认证完成后自动发出，脚本/自检用）：

```
build/Debug/LoppeRelay.exe --name=甲 --port=47811 --inbox=D:/收件箱A
build/Debug/LoppeRelay.exe --name=乙 --port=47812 --inbox=D:/收件箱B --send=D:/big.bin
```

其它参数：`--port=47811`、`--group=239.255.42.99`、`--inbox=<目录>`、`--send=<文件>`（可重复）。

### 与设计稿的已知差异

| 设计稿 | 现在 | 原因 |
|---|---|---|
| 设备卡虚线边框 | 实线边框 | DSL 不支持 `border-style: dashed`（`LOPPE_DSL_AI_REFERENCE.md` 第 311 行） |
| 矢量图标（显示器 / 手机 / 文件 / 图片） | 几何小方块 + 文字（PDF / PNG / ZIP / 目录 / 文图链） | DSL 没有图标控件；`background-image` 得先有成套 PNG 资源 |
| 行悬停才出现的「打开 / 定位」 | 不显示 | DSL 没有"父级 hover 改子级"的选择器，做不出悬停才出现 |
| 拖到某张设备卡就只发给它 | **已实现**：drop 回调触发瞬间取光标坐标，对设备卡做命中判定——拖到卡片上只发该设备，拖到空白处弹"选择接收方" | 内核 drop 回调只给路径，坐标由应用侧在回调里用 `glfwGetCursorPos` 补取 |
| 发件箱有固定目录 `D:/发件箱` | 显示当前这批文件**真实的来源目录**，空闲时不显示 | 发出去的文件是用户从哪儿拖来的，没有"发件箱目录"这回事 |
| 窗口外圈圆角 14px + 描边 | DWM 系统圆角 | 边框盒贴着窗口边界，DSL 的 `border-radius` 只能切自己那块矩形，切不出透明角 |

## 无边框窗口（桌面端）

窗口本身没有系统标题栏，一切窗口动作都自己接（`src/app_delegate.h`）：

| 动作 | 做法 |
|---|---|
| 去掉边框 | `glfwSetWindowAttrib(win, GLFW_DECORATED, GLFW_FALSE)`，建窗后在 `build()` 里调 |
| 拖动 / 缩放 | 鼠标按下时按客户区坐标算系统命中码（`HTCAPTION` / `HTLEFT` / `HTTOPLEFT` …），`ReleaseCapture()` + `SendMessage(WM_NCLBUTTONDOWN, 命中码)` 交给系统走原生拖拽 |
| 双击标题栏 | 自己判双击（间隔 350ms、位移 6px 内）→ 最大化 / 还原。**必须在按下这一下判**：拖动走的是系统消息，第二次按下的抬起事件被系统接管，等抬起再判永远判不到 |
| 最小化 / 关闭 | 标题栏按钮 → `IWindowHost` 回调到 `AppDelegate` |
| 圆角 | `DwmSetWindowAttribute(hwnd, 33 /* CORNER_PREFERENCE */, DWMWCP_ROUND)`；老系统上失败无害 |

标题栏右侧 118px 留给三个按钮，其余整条都能拖（`HitTestChrome` 里的常量）。
按钮改位置或改宽度时，**这个数要跟着改**，否则会出现"点按钮变成拖窗口"。

## 自检

```
build/Debug/LoppeRelay.exe --selftest    # 无头：哈希/KDF/ChaCha20/HKDF 对标准向量，
                                            #       握手成功与拒绝、加密通道、真实 TCP 回环、
                                            #       两个 PeerLink 互相认证（见 link/link_selftest.cpp）、
                                            #       传输全链路（见 transport/transfer_selftest.cpp）
build/Debug/LoppeRelay.exe --check       # 开窗→装场景→立刻退出，只为验证 .lui 能解析
```

传输自检在内存里跑完整一次收发（两个 `TransferService` + 一对 `MemoryChannel` 会话），
覆盖：线格式编解码往返、文件名清洗、**摘要不符必须拒且不落正名**、**偏移不连续必须中止**、
剪贴板类型判定、端到端 300 KiB+7 字节内容一致且无 `.part` 残留。

`--check` 会闪一下窗口：解析器依赖 `run()` 里的引擎初始化，绕不开。
改完 `.lui` 跑它，比每次手动开程序看快得多。
正常启动日志里出现 `ResolvedMountService: mounted N control(s) under #device-rows`，
说明设备行挂上去了。

## 设计约定

- **身份 = 密码**。密码相同就自动互相发现，不同就完全看不见。没有"添加设备"。
- **core 不依赖 loppe 引擎**：谁都能编（桌面 / 安卓 / 命令行 / 将来 ESP32）。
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

## 已知坑

- **`lopperelay-core/build.lpj` 必须自己配 `optimize`**：exe 配了 `optimize = 2` 不会传给
  被它 `link` 的静态库。漏掉之后 Release 下 SHA-256 只有 12.7 MB/s、ChaCha20 20 MB/s，
  整个加密回环 7.6 MB/s（裸 TCP 是 1000 MB/s），看起来像算法写错了，其实全是 -O0。
  补上 `if config == Release { optimize = 2 }` 后分别变成 214 / 497 / 109 MB/s。
  `lopperelay-desktop/build.lpj` 里那句 optimize 只管桌面端自己的那几个 .cpp。
  `--bench` 可以直接量这几项（含裸 TCP 回环与加密回环对照）。
- **挂载多个顶层节点必须用复数版接口**：`SpawnElementViewUnderId`（单数）**只返回第一棵**
  顶层节点的视图，`ElementView::remove()` 也只摘这一棵。于是"一次挂 N 个根"的内容每重建一次
  就留下一批旧的：发件箱叠成好几块、旧进度条一直挂在那儿、剪贴板条目越滚越多。
  正确写法是 `SpawnElementViewsUnderId`（复数）拿 `std::vector<ElementView>`，重建前逐个 `remove()`。
  **静默失败**——不报错、不 warning，只有肉眼能看出重复。
- **动态内容必须"内容签名没变就不重建"**：挂载新控件会触发 `onControlsSynced`，
  而那个回调里会重放 `RefreshAll`，不挡就是"重建 → 同步 → 再重建"的死循环
  （UI 线程 100%，传输直接停住）。每块记一个最近一次的 DSL 字符串做签名。
- **给动态块里的按钮绑事件，要在挂载之后**：按钮跟着那块内容一起被扔掉重建，
  早于挂载的 `onClick` 绑在即将销毁的控件上。
- **小心 `onDropFiles` 拿到的路径**：`Application::onDropFiles` 只给路径不给坐标，
  所以桌面端的行为是"拖进窗口 = 发给所有已认证设备"，不去猜"扔到哪张卡"。
- **`std::filesystem::path(std::string)` 在 Windows 上按 ANSI 解释**（中文系统 = GBK），
  传 UTF-8 进去直接抛 `filesystem_error: in __char_to_wide: Illegal byte sequence`。
  本工程就在中文目录里，第一次 `create_directory` 就崩，看起来像"随机崩溃"。
  所有 UTF-8 ↔ 路径的转换一律走 `util::PathFromUtf8` / `PathToUtf8`。
- **`ReadExact` 把"超时"和"断线"都报成 false**：接收线程必须分清这两件事，
  否则会在半帧中间超时、把流读歪。`IByteChannel::WaitReadable(timeoutMs)` 就是为了这个：
  先问"有没有东西可读"，Timeout 就继续等，Closed 才退出。
- **一条会话只能有一个读者**：帧是有序的，回执和文件数据混在一条流里。
  自己再开一个线程去等回执，两个读者会互相偷帧。回执由读线程收下写进表，写线程去表里等。
- **构建路径不能含中文以外的编码问题**：本机已验证中文路径可编（loppe-cli 早期版本不行，
  若换机器报"无法进入构建目录"，先把工程挪到纯英文路径再试）。
- 桌面端 `build.lpj` 的 Windows 分支额外链接了 `comctl32` 和 `dwmapi`：前者是引擎的
  窗口子类化（`SetWindowSubclass`）要用，后者是无边框窗口的圆角。引擎模板默认两个都没列。
- **样式属性和布局属性分两段写**：`gap / flex-grow / flex-shrink` 写进 `@style` 会 warning 且不生效，
  `overflow-y` 写进 `@layout` 同理。改完 `.lui` 先跑 `--check`，warning 会直接打出来。
- **安卓收不到组播**：除了 `INTERNET` 权限，真机上还要 `WifiManager.MulticastLock`
  （要 JNI 拿锁）才能收到，模拟器一般不用。现在只在桌面验过。
- Windows 的 `argv` 是 ANSI（中文系统上是 GBK），直接拿来当 UTF-8 用会让设备名变方块。
  `main.cpp` 走 `CommandLineToArgvW` 转 UTF-8，所以 `build.lpj` 要链 `shell32`。
- **握手 nonce 的随机数不能只靠 `std::random_device`**：MinGW 上它会退化成固定的引擎。
  `util/random.cpp` 走操作系统熵源（Windows `BCryptGenRandom`，所以 `build.lpj` 要链 `bcrypt`；
  Linux `getrandom`，Android 直接读 `/dev/urandom`——低 API 等级的 bionic 没有 `getrandom` 符号）。
  取不到熵时握手直接放弃（`HandshakeFailure::NoEntropy`），不拿弱随机凑数。
- **同时发现对方时必须"收"和"拨"分两个线程**：合成一个线程时，双方都在拨号、
  都在等对方发挑战包，而对方拨过来的连接躺在 listen backlog 里没人 accept，
  于是互相超时→重试→再互等（自检里 3 次能挂 2 次）。`PeerLink` 现在是一条收线线程 + 一条拨号线。
- **单行协议的字段切分要分清"按个数切"和"只切一刀"**：握手 OK 帧是 `mac\t名片`，
  名片里本身带 tab。按"最多 N 段"切会把名片切碎，必须只切第一个 tab（`SplitFirst`）。
- 引擎不认 `margin-top: auto`（不报 warning，静默当 0）。左栏"发件箱沉底"是靠
  `.group-fill`（收件箱那组 `flex-grow: 1`）把发件箱挤下去的，不是 auto margin。
  收件多到超过栏高时会顶穿，接真实列表时这组要改成 `overflow-y: scroll`。
