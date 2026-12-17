# 已知坑

> 📖 中文 | [English](PITFALLS_EN.md)

构建和运行时踩过的坑。每条都是"现象看着像 X，其实是 Y"。

## 构建 / 打包

- **`lopperelay-core/build.lpj` 必须自己配 `optimize`**：exe 配了 `optimize = 2` 不会传给被它 `link` 的静态库。漏掉之后 Release 下 SHA-256 只有 12.7 MB/s、ChaCha20 20 MB/s，整个加密回环 7.6 MB/s（裸 TCP 是 1000 MB/s），看起来像算法写错了，其实全是 -O0。补上 `if config == Release { optimize = 2 }` 后分别变成 214 / 497 / 109 MB/s。`lopperelay-desktop/build.lpj` 里那句 optimize 只管桌面端自己的几个 .cpp。`--bench` 可以直接量这几项（含裸 TCP 回环与加密回环对照）。
- **Windows 分支额外链接 `comctl32` 和 `dwmapi`**：前者是引擎窗口子类化（`SetWindowSubclass`）要用，后者是无边框窗口的圆角。引擎模板默认两个都没列，缺了就 `undefined symbol`。
- **构建路径避免编码问题**：本机已验证中文路径可编（loppe-cli 早期版本不行，若换机器报"无法进入构建目录"，先把工程挪到纯英文路径再试）。
- **Windows 的 `argv` 是 ANSI（中文系统上是 GBK）**，直接拿来当 UTF-8 用会让设备名变方块。`main.cpp` 走 `CommandLineToArgvW` 转 UTF-8，所以 `build.lpj` 要链 `shell32`。
- **握手 nonce 的随机数不能只靠 `std::random_device`**：MinGW 上它会退化成固定的引擎。`util/random.cpp` 走操作系统熵源（Windows `BCryptGenRandom`，所以 `build.lpj` 要链 `bcrypt`；Linux `getrandom`，Android 直接读 `/dev/urandom`——低 API 等级的 bionic 没有 `getrandom` 符号）。取不到熵时握手直接放弃（`HandshakeFailure::NoEntropy`），不拿弱随机凑数。
- **出安装包要先 Release 再 `setup`**：`setup` 只打包不编译，`install.cfg` 里 `exe.windows` / `exe.linux` 指的全是 Release 产物。只编 Debug 就 `setup`，打进去的是上一次的 Release 老二进制——现象是"改了没生效"，排查先 `grep -c RLYQ <装好的 exe>` 确认装的是哪一版。

## UI / 引擎

- **挂载多个顶层节点必须用复数版接口**：`SpawnElementViewUnderId`（单数）**只返回第一棵**顶层节点的视图，`ElementView::remove()` 也只摘这一棵。于是"一次挂 N 个根"的内容每重建一次就留下一批旧的：发件箱叠成好几块、旧进度条一直挂在那儿、剪贴板条目越滚越多。正确写法是 `SpawnElementViewsUnderId`（复数）拿 `std::vector<ElementView>`，重建前逐个 `remove()`。**静默失败**——不报错、不 warning，只有肉眼能看出重复。
- **动态内容必须"内容签名没变就不重建"**：挂载新控件会触发 `onControlsSynced`，而那个回调里会重放 `RefreshAll`，不挡就是"重建 → 同步 → 再重建"的死循环（UI 线程 100%，传输直接停住）。每块记一个最近一次的 DSL 字符串做签名。
- **给动态块里的按钮绑事件，要在挂载之后**：按钮跟着那块内容一起被扔掉重建，早于挂载的 `onClick` 绑在即将销毁的控件上。
- **开关类控件只用一个节点、两态靠 class 切**（`switch-on` / `switch-off`，两态各写全背景色和内边距）：做成"两节点互斥显隐"会让隐藏那个不占位、底栏整排位移，且事件只绑一个时另一个点了没反应。
- **右键菜单面板必须是静态节点**，不能放进动态块；overlay 默认 `display:none`，布局不测量它，打开前 `getBounds()` 是 0，行高要写死并与 `ctx_metrics` 常量一一对应；落位交给引擎 `PlacePopup`；`DismissManager` 回调里 `close()` 后 `return false`（不吞这次按下）。
- **引擎 `UIEvent` 不带坐标**：菜单要贴光标弹，只能由宿主在派发前把 `e.point` 记进 `setPointerDp`，拿不到就退回行左下角。引擎的 `Click` 只认左键，右键要绑 `UIEventSystem::MouseDown` 并判 `ev.button == mouse_button::kRight`；回调里重挂列表要把动作 `post` 到派发之后。
- **样式属性和布局属性分两段写**：`gap / flex-grow / flex-shrink` 写进 `@style` 会 warning 且不生效，`overflow-y` 写进 `@layout` 同理。改完 `.lui` 先跑 `--check`，warning 会直接打出来。
- **引擎不认 `margin-top: auto`**（不报 warning，静默当 0）。左栏"发件箱沉底"是靠 `.group-fill`（收件箱那组 `flex-grow: 1`）把发件箱挤下去的，不是 auto margin。收件多到超过栏高时会顶穿，接真实列表时这组要改成 `overflow-y: scroll`。
- **实时刷新挂在 `AppDelegate::createRenderLoop()` 的 `onFrameBegin`**，不要挂 `Scene::render()`：后者是"要画才来"，窗开着不动时一帧都不调，挂上去等于没有。

## 网络 / 传输

- **`std::filesystem::path(std::string)` 在 Windows 上按 ANSI 解释**（中文系统 = GBK），传 UTF-8 进去直接抛 `filesystem_error: in __char_to_wide: Illegal byte sequence`。所有 UTF-8 ↔ 路径转换一律走 `util::PathFromUtf8` / `PathToUtf8`。
- **`explorer /select` 的分隔符必须统一**：路径是"命令行给的根（正斜杠）+ 拼出来的子路径（反斜杠）"，混合写法 explorer 认不出来，会当无效参数直接退回「桌面」（现象：点了像没反应）。传之前 `std::filesystem::path::make_preferred()`。
- **`ReadExact` 把"超时"和"断线"都报成 false**：接收线程必须分清这两件事，否则会在半帧中间超时、把流读歪。`IByteChannel::WaitReadable(timeoutMs)` 就是为了这个：先问"有没有东西可读"，Timeout 就继续等，Closed 才退出。
- **一条会话只能有一个读者**：帧是有序的，回执和文件数据混在一条流里。自己再开一个线程去等回执，两个读者会互相偷帧。回执由读线程收下写进表，写线程去表里等。
- **同时发现对方时必须"收"和"拨"分两个线程**：合成一个线程时，双方都在拨号、都在等对方发挑战包，而对方拨过来的连接躺在 listen backlog 里没人 accept，于是互相超时→重试→再互等（自检里 3 次能挂 2 次）。`PeerLink` 现在是一条收线线程 + 一条拨号线。
- **单行协议的字段切分要分清"按个数切"和"只切一刀"**：握手 OK 帧是 `mac\t名片`，名片里本身带 tab。按"最多 N 段"切会把名片切碎，必须只切第一个 tab（`SplitFirst`）。
- **安卓收不到组播**：除了 `INTERNET` 权限，真机上还要 `WifiManager.MulticastLock`（要 JNI 拿锁，放服务里划掉界面仍有效）才能收到，模拟器一般不用；还要和电脑在同一局域网（模拟器 NAT / 蜂窝 / AP 隔离都不行）。枚举不出网卡（SELinux 拦 ioctl、只有 IPv6 半截状态）时用默认路由出口地址按 /24 兜底，否则"能被看见、永远看不见别人"。
- **同机自测必须给不同的 `--port`**：窗口进程是单实例的（同一发现端口只允许一个），否则两个实例抢同一份 `device.cfg` 和同一个 UDP/TCP 端口，对端会看到两台同身份设备反复抢占。
- **"打开目录"URI 的三个坑（安卓）**：必须 `setComponent` 到 DocumentsUI 的 FilesActivity（`setPackage` / `resolveActivity` 一律返回 null）；不能带 `FLAG_GRANT_*`（URI 属系统 Provider，无权转授权，会 `SecurityException`）；Path 只认收件根目录之内（Java 层 canonical 校验）。
