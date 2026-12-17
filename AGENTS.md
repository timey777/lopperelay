# lopperelay — 解决方案（给 AI 助手的说明）

本目录是**解决方案**，不是单个工程：根 `build.lpj` 只有 `project` + 若干 `addsub`，
工程本体在下面各子目录里，每个子目录都有一份自己的 `build.lpj`。
README.md 讲的是产品本身（身份 = 密码、设备列表、还没做的部分），这里只讲**怎么建、怎么改**。

## 目录

- `build.lpj` —— 解决方案根：只把子工程串起来（不含源码、不含编译参数）
- `thirdparty/loppe-<平台>-<版本>/` —— 引擎预编译包，**所有子工程共用这一份**，不要手改
- `docs/loppe-ui/` —— 引擎文档（AI 用的速查在 `docs/loppe-ui/ai/`），全解决方案共用一份
- 各子工程目录 —— 各自的 `build.lpj` / 源码 / 界面 / 产物（子目录里**没有** `docs/`、`AGENTS.md`、`thirdparty/`）

## 子工程

- `lopperelay-desktop/` —— 桌面（Windows / Linux），OpenGL，界面在 `ui/main.lui`；
  `addsub "../lopperelay-core"` 并把 `lopperelay_core` 链进来（引擎自动先编库再链）
- `lopperelay-android/` —— 安卓，目录是平的；**直接编 core 源码**（`../lopperelay-core/src/**.cpp`），
  不链桌面那份 `.a`（`.a` 是平台产物，进不了 APK）
- `lopperelay-core/` —— 通用静态库（`liblopperelay_core.a`）：身份派生、设备模型、设备列表、行 DSL。
  **刻意不依赖 loppe 引擎**，谁都能编；由 `lopperelay-desktop` 的 `addsub` 引入，根上不重复列

## 构建

```
loppe-cli build . Debug              # 在解决方案根：core → desktop（+ android）一次编完
loppe-cli build . Release
loppe-cli config . Debug             # 只解析并打印构建清单，不编译（改完 build.lpj 先跑这个）
loppe-cli build . Debug --targets=lopperelay_android    # 只编某一个目标
```

不要用 cmake / make / gradle / msbuild，也不要手敲 clang / aapt2 / javac 命令行 —— 工具链、sysroot、
aapt2、android.jar、JDK 全由 loppe-cli 自己找。

**出安装包要按顺序，`setup` 不编译**：`install.cfg` 里 `exe.windows` / `exe.linux` 指的全是
`Release` 产物（`build/Release/…`、`build/linux-x64/Release/…`），而 `Debug` 是另一套目录。
只编 Debug 就 `setup`，打进去的是上一次的 Release 老二进制——装完现象是"改了没生效"，
排查时先 `grep -c RLYQ <装好的 exe>` 这类新符号确认到底装的是哪一版。

```
loppe-cli build . Release
loppe-cli build . Release --os=linux     # 包里那份 Linux 可执行文件
loppe-cli setup .                        # 只打包：捡上面两份 + ui/
```

自检（改完 UI / core 先跑这个，比手动开窗快）：

```
build/Debug/LoppeRelay.exe --selftest    # 纯无头：哈希/KDF 对标准向量，打印 tag 与指纹
build/Debug/LoppeRelay.exe --check       # 开窗→装场景→立刻退出，验证 .lui 能解析
```

## 写界面前先读这两份

- `docs/loppe-ui/ai/LOPPE_DSL_AI_REFERENCE.md` —— DSL 语法速查：`@style` / `@layout` / 控件树三段、
  可用属性、与标准 CSS 的差异。
- `docs/loppe-ui/ai/LOPPE_CUSTOM_CONTROL_AI_PROMPT.md` —— 要引擎没有的控件时，照它生成自定义控件。

`docs/loppe-ui/` 下其余文档是给人读的；控件属性以 `docs/loppe-ui/LOPPE_BUILTIN_CONTROLS.md` 为准。
英文版是同名 `*_EN.md`。**子工程里引用这些文档要写 `../docs/loppe-ui/…`。**

## 各子工程要点

### lopperelay-desktop（桌面）

- 界面 `ui/main.lui`，exe 启动时读（先找 exe 旁边，再往上找两级），改界面不用重编。
- **无边框是两个平台都做的**：`AppDelegate::ApplyBorderless()` 里 `glfwSetWindowAttrib(GLFW_DECORATED, GLFW_FALSE)`
  **不能**放进 `#if defined(_WIN32)`——之前就因为这个 Linux 一直留着系统标题栏和边框。现在这条和"居中"
  都在 `#if` 外面，`#if` 里只剩 Windows 的 Win11 圆角（`DwmSetWindowAttribute`）。
  无边框之后标题栏是 `.lui` 自绘的，最小化 / 最大化 / 关闭三个按钮走 `IWindowHost` 回调（`glfwIconifyWindow`
  / `glfwMaximizeWindow` / `glfwRestoreWindow` 本身跨平台，别再套 `#if`）。
- **拖动分两条路**：Windows 靠 `HitTestChrome` + `WM_NCLBUTTONDOWN`（系统拖拽，带贴边吸附）；
  Linux 没有 WM 标题栏可点，是**手动**的——`onMouseButton` 按下时记 `grab*`（光标在客户区里的偏移），
  `onMouseMove` 里 `glfwSetWindowPos(窗口位置 + 当前本地坐标 - grab)`。用偏移当锚点而不是累加位移，
  窗口动了本地坐标自己会变，不会漂。GLFW 这份 Linux 包**只编了 X11**（`DT_NEEDED` 里没有 libwayland），
  所以 `glfwSetWindowPos` 在 Wayland 会话下也有效（走 XWayland）。
  标题栏可用区判定抽成 `IsCaptionArea`（右侧 130px 让给窗口按钮、150–215 让给"设置"），
  Windows 的命中测试和 Linux 的拖动**共用同一份**，改按钮尺寸只改一处。
- **Linux 目前没有边缘拖拽缩放**：Windows 的四边 5px 命中在 `HitTestChrome` 里，Linux 没对应实现
  （要做就得给 X11 发 `_NET_WM_MOVERESIZE`）。窗口尺寸是设计稿固定的 1120×720，先不用。
- 加交互 = DSL 里给控件 `id="…"`，在 `src/MainScene.cpp` 的 `setup()` 里绑 `onClick("#id", …)`；
  按控件对象改状态就重写 `onControlsSynced()`（`setup()` 返回时控件还没建出来，**不加一次性守卫**）。
- **动态块三条硬规矩**（违反任何一条都会出现"看着像渲染 bug"的现象）：
  1. 用 `SpawnElementViewsUnderId`（复数）拿全部顶层节点的 `std::vector<ElementView>`，
     重建前逐个 `remove()`。单数版只返回第一棵，`remove()` 也只摘第一棵 → 旧内容越积越多。
  2. 每块记一个"上一次的 DSL 字符串"当签名，没变就不重建。否则挂载触发的
     `onControlsSynced → RefreshAll` 会形成无限重建（UI 线程 100%，传输停住）。
  3. 动态块内部的按钮，`onClick` 要在**挂载之后**绑（它们跟着块一起被销毁重建）。
- 新增源文件放进 `src/` 自动编译；新增子目录要把目录加进 `include`。
- **开关类控件只用一个节点，两态靠 class 切**（`switch-on` / `switch-off`，两个 class 各写全
  自己的背景色和内边距，互不覆盖）。别做成"两个节点互斥显隐"：隐藏的那个不占位，底栏整排会位移；
  而且 `onClick` 只绑在其中一个上时，点另一个等于没反应（现象：只能关、开不回来）。
- **收件行只有"打开"一个动作**：删除是手势（桌面右键 / 手机长按选择），不要再往行里加删除按钮。
  右键没有 `Click`（引擎的 `Click` 只认左键），要往 `UIEventSystem::MouseDown` 上绑并用
  `ev.button == mouse_button::kRight` 判键；回调里重挂列表要把动作 `UiDispatcher::post` 到派发之后。
- **桌面右键 = 弹出菜单**（删除 / 打开所在位置），实现在 `src/context_menu.{h,cpp}`，
  面板是 `ui/main.lui` 里的**静态节点** `#ctxMenu`（`overlay:true; anchor:topleft` + `.none` 隐藏）。
  文件行和目录行**共用这块面板**，三种状态都是"两行 + 一条分隔线"（高度恒定，换态不用重新落位）：
  文件 `删除 / 打开文件所在位置`；目录 `删除文件夹… / 打开文件夹所在位置`；
  目录确认态 `确认删除整个文件夹 / 取消`（第一行 `ctx-danger` 变红，第二行当"取消"用）。
  目录删除是整棵子树，所以必须多这一步；文件删除进回收站可反悔，一步就删。
  照编辑器 `PopupController` 的做法，四条硬规矩：
  1. 面板**不能放进任何动态块**（`#pane-files-body` 每次重挂会把它一起拆掉）；
  2. 尺寸先算再落位 —— overlay 弹层默认 `display:none`，布局不测量它，打开前 `getBounds()` 是 0，
     所以 `.ctx-row` 行高写死 28px，`ctx_metrics` 里的常量与样式**一一对应**（改一边要改另一边）；
  3. 落位交给引擎 `PlacePopup`（贴边自动上翻/收边），结果写 `node->finalStyle().offsetX/offsetY`
     + `markDirty(DirtyFlag::Layout)`；别自己写翻转规则；
  4. 打开期 `scene->getDismissManager().add(panel, cb)`，回调里 `close()` 并 `return false`
     （**不吞**这次按下，否则右键点另一行弹不出新菜单）。
- **引擎的 `UIEvent` 不带坐标**：菜单要贴光标弹，只能由宿主在 `AppDelegate::onMouseButton`
  派发**之前**把 `e.point` 记进 `AppMainScene::setPointerDp`；拿不到就退回这一行的左下角。
- **`explorer /select` 的分隔符必须统一**：路径是"命令行给的根（正斜杠）+ 拼出来的子路径（反斜杠）"，
  混合写法 explorer 认不出来，会当无效参数**直接退回「桌面」**（现象：点了像没反应）。
  传之前 `std::filesystem::path::make_preferred()`。
- **左栏是逐层浏览，不是扁平列表**：`BuildInboxBrowseDsl` 只列当前这一层（子目录 `inbox-dir-N`
  在文件 `inbox-file-N` 前面），`..` 行是 `inbox-up`，**只在共享根之下生成**——根上没有这一行，
  就永远退不到根外面（`PathWithinRoot` 再兜一道，父目录越界一律落回根）。
  当前目录记在 `fileDir_`，目录被外部删掉 / 身份变了会自动落回根；标题右侧的"打开"交的是**当前层**。
- **实时刷新挂在 `AppDelegate::createRenderLoop()` 的 `onFrameBegin`**，不要挂 `Scene::render()`：
  后者是"要画才来"，窗开着不动时一帧都不调（实测），挂上去等于没有。
- 配置文件（`device.cfg` / `groups.cfg`）放 **exe 旁边**（`ConfigDir()`）：整个目录拷走，身份和组跟着走；
  exe 落在只读目录（Program Files）时会先探能否写，写不进就退回收件根，免得每次启动都存不下身份。
- 交叉编 Linux：`loppe-cli build . Debug --os=linux`。
- Windows 分支额外链了 `comctl32`（引擎窗口子类化 `SetWindowSubclass` / `DefSubclassProc` 要用，
  引擎模板默认没列，缺了就 `undefined symbol`）。
- **手机麦克风输出**（`src/mic_output_win.cpp` / `mic_output_linux.cpp`）：`AppMainScene::AttachMicSinks()`
  把同一个 sink 挂到**每一组**的 `service()->mic()`，哪个组收到流都能出声。
  - Windows：WASAPI 找 `CABLE Input` / `Voicemeeter Input` 渲染端点写 PCM；
    `CLSID/IID` 在 cpp 里本地定义（MinGW 不导出这些符号），`build.lpj` 链 `mmdevapi/ole32/uuid`。
  - Linux：交叉工具链**没有 libpulse 静态库**，运行时 `dlopen("libpulse-simple.so.0")` 用 `pa_simple_*`，
    先 `pactl load-module module-null-sink sink_name=lopperelay_mic`，用户选它的 `.monitor` 当麦克风。
- **Windows 驱动随包带上**（`src/mic_driver_win.cpp`）：基础版 VB-CABLE（donationware，官方许可允许 AS IS
  捆绑 + 静默安装；A+B/C+D 不许捆）原样放 `lopperelay-desktop/driver/`，`install.cfg` 的 `include` 落成 exe
  同级的 `driver/`。**安装时**：`lopperelay_installer/main.cpp` 用 selfx 的
  `ProductHooks.postInstall`（进程内回调，带进度）调用 `driver_post.h::InstallBundledMicDriver`：
  安装器在 `selfx::RunApp` 判定为安装角色且未提权时 `ShellExecuteEx(runas)` 重开自己（启动时一次 UAC），
  解压与收尾都在管理员令牌里完成；驱动安装直接起随包 `driver/VBCABLE_Setup_x64.exe -i -h`，按耗时与
  驱动文件/服务注册回传子进度到向导进度页（独立「虚拟麦克风驱动」进度条），装了就返回退出码 `3010`，
  向导完成页据此显示「立即重启」勾选框。界面整份自定义在 `lopperelay_installer/wizard_lui.h`
  （`ProductHooks::wizardLui`）。应用侧 `main.cpp` 单实例后、建窗前仍调 `EnsureInstalled` 兜底；
  取消 UAC 或装完写 `HKCU\Software\LoppeRelay\VbCableSkipped=1` 防止重复弹，`--install-mic-driver`
  保留为手动强制重装入口。系统策略仍可能对驱动发布者弹一次信任提示（系统对话框，绕不过），装完必须
  重启才注册端点。Linux 该模块是空实现。
  - 安装器的 post-install 钩子/重启提示是加在 loppe 仓库 `tools/selfx` 的（loppe-cli setup 会用
    `Loppe/template/installer/thirdparty/selfx` 覆盖 `lopperelay_installer/thirdparty/selfx`，改完要同步
    loppe 仓库 build 出的 `libselfx_core.a` 与 `installer_app.h` 到模板目录）。
  - WASAPI 的 `IID_IMMDeviceEnumerator` / `IID_IAudioRenderClient` 本地常量要与工具链头文件一致
    （曾写成错的导致设备枚举永远返回空）。
  详见 `docs/lopperelay/MICROPHONE.md`。

### lopperelay-android（安卓）

- **目录是平的**：`AndroidManifest.xml` / `assets/` / `cpp/` / `java/` 都在工程根。
- 界面 `assets/ui/main.lui`；`setup()` 里 `LoadAndroidAssetText("ui/main.lui")` 读文本 → 解析 → 交给引擎。
- core 的源码在这里**直接编**（`sources` 里带 `../lopperelay-core/src/**.cpp`），与桌面共用一份、不会漂移。
- 装设备 / 看日志：
  `adb install -r build/Debug/LoppeRelay.apk`、`adb logcat -s LoppeAppPlatform LoppeAppRuntime LoppeAppScene`。
- 手机竖屏放不下左右分栏，主区改成**上下两块**，和桌面两块内容一一对应：
  上「传输历史」= `BuildUnifiedStreamDsl`（收到 + 发出的按时间混排，带进度），下「共享目录」= `BuildInboxFilesDsl`；
  两个容器都 `flex-grow:1` + `overflow-y:scroll`，各自滚，互不挤。
- **目录只认共享组**：`groups_.defaultService()->inboxDir()`（与桌面同一个目录），不扫 `baseInbox` 全树 ——
  自建组的收件是各自隔离的，不在这里露面。
- **"打开目录"（`#btn-open-dir`）把共享目录整块交给系统"文件"**，拷走/安装/转发都在文件管理器里做。
  收件目录在 `Android/data/<包>/files/LoppeRelay/<身份 tag>` 下，文件管理器不会自己往这儿带路，
  只能借 ExternalStorageProvider 的目录 URI 直接点名 DocumentsUI：
  `content://com.android.externalstorage.documents/document/primary%3AAndroid%2Fdata%2F…`。
  三个坑（都会变成"点了没反应"）：① 必须 `setComponent(com.google.android.documentsui /
  com.android.documentsui.files.FilesActivity)`——FilesActivity 的 intent-filter 里没有
  `vnd.android.document/directory`，`setPackage` / `resolveActivity` 一律返回 null；
  ② 不能带 `FLAG_GRANT_*`——URI 属于系统 Provider，我们无权转授权，会 `SecurityException`；
  ③ Path 只认收件根目录之内（Java 层 `openFolder` 里做 canonical 校验）。
- 删除靠显式的"管理"态：标题右侧 `#btn-manage` 常驻（点一下每行尾露出 `#inbox-del-N`，按钮变"完成"），
  长按行 450ms 等价于点它（判定在 `MainScene::onFrame()`，`AndroidRuntime::step()` 每帧调；450ms / 12dp 容差）；
  长按后抬手会再产生一次 `Click`，用 `longPressFired_` 吃掉。
- 行尾"删"生成时就带 `.none`（`display:none`，不占布局），宿主只 `addClass/removeClass("none")` 切显隐；
  点"删"要 `ev.stopPropagation = true`，否则会冒泡到行把文件一起打开。
- **发文字靠输入框，不靠剪贴板**：安卓读不到系统剪贴板（Android 10 起后台禁读），所以
  `#send-text` 输入框 + `#btn-send-text` 走 `ClipboardSync::SendText` —— 不读剪贴板，直接把
  文本广播给共享组的已认证设备，并记一条"本机"历史（否则发出去的东西在传输历史里看不见）。
  消息带 `ClipMessage.manual`（编码在正文**末尾**追加一字节，旧格式解出来是 false），接收端
  `ApplyRemote` 对 manual 消息**不检查同步开关**——共享组默认关同步，不这样的话手机点"发送"
  对面一片安静。写入侧是通的：`InstallAndroidClipboard()` 换掉 `NullClipboard`，收到的文字
  经 `setPrimaryClip` 进手机剪贴板，可直接粘贴；`Available()` 仍返回 false（= 我们只写不读，
  不起轮询）。
- 列表/历史/设备三块都靠 `onFrame` 里 1.5 秒节流 + DSL 签名比对（`lastRowsDsl_` / `lastStreamDsl_` /
  `lastFilesDsl_`）：传输进度和外部落盘不会都伴随回调，没签名比对就会每 1.5 秒无脑重挂（行上的手指会被抽走）。
- **安卓上枚举网卡不能走 ioctl**：`interface_info.cpp` 的 `/sys/class/net + ioctl(SIOCGIFADDR)` 老
  路在新系统上会被 SELinux 的 socket ioctl 白名单拦掉，枚举出来是**空**——现象很隐蔽：组播能发
  （走"任意网卡"兜底，所以桌面能看见手机），但既不加组（收不到别人的组播名片）也不扫网段
  （从不发单播询问），**手机永远看不见别人**。修法：安卓分支运行时 `dlsym` 取 `getifaddrs`
  （bionic API 24+，走 netlink，应用域放行；minSdk 21 不能直接链接），取不到才退回老路；
  两条路全空时打 `LoppeDisco` 的 logcat 警告。
  再加一层兜底：`LanPeerSource::FallbackInterfaces()` 用 UDP `connect(223.5.5.5:53)` +
  `getsockname` 拿默认路由的出口地址，按 /24 当一块网卡（名字 `(default)`）。猜 /24 是家用网段的
  常态，猜错也只是扫错网段，比"完全不扫"好。**这块兜底网卡必须和枚举结果一样参与快照比对**，
  否则每 5 秒都会判定"网卡变了"→ 重开 socket + Rescan，变成周期性抖动。
- **"一个看得见另一个、另一个看不见它"先查回名片这条**：`Run` 里收到 `RLY1` 会单播回 `RLYR`
  名片，条件曾经写成 `!wasOnline`，而 `Peer::online` 默认是 `true` — 新设备一插进 map 就被判成
  "本来就在线"，于是**第一次永远不回包**。安卓侧组播下行常被 AP 的 IGMP snooping 丢掉，就只剩
  这条单播能救，现象正好是"桌面立刻出现手机、手机死活等不到桌面"。现在条件只剩 `ReplyLimit`
  （同源 5 秒一次）守着，`Peer::online` 默认改回 `false`。验证不用真机：
  取 `--selftest` 打出来的 tag，用 python 从随机端口往本机 47811 发一包 `RLY1\t<tag>\t<id>\t1\t47899\tX`，
  收到 `RLYR` 就说明这条路通（改之前是 0 回应）。
- 安卓上发现层日志走 logcat（`Verbose()` 在 `__ANDROID__` 下恒开，输出 `adb logcat -s LoppeDisco`）：
  没有环境变量可设，`fprintf(stderr)` 在 APK 里会被丢掉。输出只有"发现 / 置灰 / 遗忘"和每分钟
  一条统计，量很小。
- 排查这类问题先对比两端的统计行：桌面"收 x/0"里询问恒为 0，就是对方没在扫。
- **收到的 `.apk` 要能安装**：清单里必须有 `android.permission.REQUEST_INSTALL_PACKAGES`，
  否则把 APK 交给安装器会被直接拒绝（MIUI 上提示"没有权限安装"，看着像文件的锅，其实是调用方缺声明）；
  `LoppePlatform.openFile` 还要把 `content://` 同时塞进 `ClipData`，安装器二次转发时才不丢读权限。
  真机首次安装仍需用户在"安装未知应用"里放行 lopperelay，之后 MIUI 还有 ICP 备案提示要手动"继续安装"。
- 收件目录的真名不是"共享"：`SafeDirName(name, tag)` 落的是**身份 tag 前缀**（如 `LoppeRelay/201B/`），
  `LoppeRelay/共享/` 只是早期残留。往真机塞测试文件要放对目录，否则界面看不到。
- **设备列表必须挂在这个时钟上**：`sendTargets()` 只返回 `verifiedPeers()`，而"已认证"是 TCP 握手之后才完成的
  ——那时发现列表早已稳定、`SetOnDevicesChanged` 不会再回调一次。只订发现回调的话，列表会永远停在上一次的
  空状态（现象：桌面明明在线、两端 tag 相同、TCP 都 ESTABLISHED 了，手机上还是"还没有发现设备"）。
  桌面因此**每 400ms 重挂一次设备带**（`TickFiles` 里 `RebuildRows()` + 签名比对）：会话开/关不一定伴随
  设备表变化（对端主动拨进来时就没有广播），只靠注册表回调会漏掉"变绿"。
- **设备卡 = 我知道的设备，绿点 = 现在能投**：`sendTargets()` 先列有会话的（`online=true`），再补上
  "设备表里有、但没有会话"的（`online=false`，`device-off` + 灰点）。这样对端关机是**变灰**而不是凭空消失，
  排队的文件也还有卡片可以显示队列。
- **灰卡有保质期，过期要抹掉**：发现层对每个 peer 记 `lastSeenMs`，超过 `expireMs`（2 分钟）置灰，
  再超过 `forgetMs`（3 分钟）就从 `peers` 里删掉并 `DeviceRegistry::Remove`（`Shared::forgotten`
  收集 → `ApplySnapshot` 在 UI 线程执行删除）。身份是会死的——重装、换配置、临时拷一份 exe 跑一次，
  都会留下一个新 id；只置灰不删除的话设备条会越攒越多，还全是同一个 IP、同样格式的名字，
  看着像"一台机器冒出一堆分身"。调试时用 `LOPPERELAY_DISCO_EXPIRE_MS` / `LOPPERELAY_DISCO_FORGET_MS`
  把两个时长压到秒级，免得验一条链等 5 分钟。

### lopperelay-core（通用库）

- 公开头 `src/lopperelay_core.h`（`include = [ src ]`）；新增文件放进 `src/` 自动编译。
- **不依赖引擎**：只放纯逻辑（身份派生、设备模型、行 DSL 生成），别把引擎头引进来。
- **配置目录与收件目录分离**：`InitDefault(..., configDir)` 的 `configDir` 是 `device.cfg` /
  `groups.cfg` 的落盘处，空 = 与收件根同层（老行为）。桌面传 exe 所在目录、安卓传应用私有根 ——
  收件目录是给用户看的（现在还能一键交给系统文件管理器），配置文件不该出现在那儿。
  老版本的配置在 `baseInbox` 里，`MigrateConfig()` 会一次性搬过去；恢复组时用 `baseInbox_`，
  **不能**再用"配置路径的父目录"当年收件根（两者已经不是一个地方了）。
- **UTF-8 串 → 路径一律走 `util::PathFromUtf8`**（拼路径、`create_directories`、`ifstream/ofstream`
  开文件都一样），交回界面/日志用 `PathToUtf8`。踩过一次：直接 `fs::path(utf8)` 会把配置搬进
  `05_鏂伴」鐩甛lopperelay` 这种 GBK 乱码目录，原位置那份还被删掉（好在内容能捞回来）。
- 设备行只在 core 里生成一次（`lopperelay::BuildDeviceRowsDsl`），两端只管样式。

### 局域网发现（`service/lan_peer_source.*`）

- **必须按"每块网卡"加组和发送**，不能只挑一块。旧代码 `PickMulticastInterface()` 在 Windows
  恒定返回 0（交给默认路由），多网卡机器上（虚拟机 NAT、有线+无线、VMnet1/8）非默认网段永远哑掉，
  现象就是"对端在线但列表空"。现在 `net/interface_info.h` 的 `EnumerateInterfaces()` 给全部网卡快照，
  一块网卡一份 `IP_ADD_MEMBERSHIP` + `IP_MULTICAST_IF`；`PickMulticastInterface()` 只作兼容壳留着。
- **两条通道、一条入账路径**：组播 `RLY1`（常态点名）+ 单播探测。三种包都只带 tag + 名片：
  `RLY1` 组播点名、`RLYQ` 单播询问（只带 tag/id）、`RLYR` 单播回应。收到 `RLYQ` 用 `RLYR` 回，
  收到 `RLYR` 当普通设备入账，**不再回声**；tag 不一致一律静默丢弃（同机多身份也不互相认）。
- **探测目标来自网卡 /24**：`service/probe_schedule.*` 是纯策略（零 IO、可单测），按每块网卡掩码生成
  待扫地址，一拍最多 `sweepBatch` 个削峰，一轮扫完歇 `sweepIntervalMs`；已建档地址走 `2s→4s→…→60s`
  指数退避，听到回应拉回 hot。**别把 `/16` 之类的宽掩码整段扫**，会退化成"该地址所在的 /24"。
- 默认节奏是**心跳 40 秒 / 过期 2 分钟 / 抹掉 3 分钟 / 抖动 ±20%**：1 秒一次会让手机射频一直醒着。首次发现不靠心跳
  ——新来的立刻自报，我们听到新面孔也单播回一张名片；自己看别人靠探测。
  界面上的"搜索"按钮（`#btn-search-devices` → `LoppeRelayGroups::RefreshDiscovery()`）
  走 `IPeerSource::Refresh()`，让后台线程立刻重播 + 重扫，不重绘界面。
- **"对端关机立刻置灰"靠会话层，不靠心跳**：心跳 40 秒、过期 2 分钟，等它太钝。
  断线有三条来源，最终都会让 `session->open()` 变 false（FIN / TCP 保活判死 / 写失败），
  `PeerLink::ServiceLoop` 里每 500ms `ReapDeadSessions()` 把这种会话清出表并回调 `onSessionLost`；
  `LoppeRelayService` 再经 `IPeerSource::OnSessionState(peerId,false)` 落到发现层的 `online` 标记。
  握手成功反向来一次（`true`），所以对端重启会自己变回绿。
  - 保活在 `net/socket_platform.h` 的 `EnableKeepAlive()`（Windows `SIO_KEEPALIVE_VALS`，
    Linux `TCP_KEEPIDLE/INTVL/CNT`），拨号和 accept 两条路都开。**不开就永远等不到**拔网线/断电的断线：
    TCP 静默，recv 只会超时不会报错。
  - `IPeerSession::open()` 只反映"本端有没有关过"，不反映对端死活——别拿它当联网判据，
    真正的判定是 `TcpChannel` 的 socket 状态 + 保活。
- 排查开关：`LOPPERELAY_DISCO_LOG=1` 打网卡快照 / 待扫数量 / 发现 / 询问回应 / **会话断开** / 每分钟收发计数。
  "看不见设备"先看这一行日志里有没有对端那块网卡的网段。
- 同机开两个实例调发现层时，**先关掉另一个**：Windows 上 `SO_REUSEADDR` 允许多个 socket 绑同一
  端口，但**单播只投给其中一个**，组播才会都收到——会出现"组播能看见、探测没回包"的假象。
- **手机麦克风**（`java/MicCapture.java` + `NativeBridge` 的 `onMicStart/onMicFrame/onMicStop/micState`）：
  AudioRecord 8kHz 单声道 16bit，Java 采集线程每 20ms 一帧经 JNI 推给 `AndroidRuntime` → 默认组
  `MicBridge::PushFrame`（core 编码 μ-law 广播）。**默认关**：`#switch-mic` 点击 → `RequestMicFromNative`
  → Java `MainActivity.requestMic()` 申请 `RECORD_AUDIO` → 采集；真实状态由 Java 回调 `micState` 更新 UI。
  Manifest 前台服务类型含 `microphone`（Android 14+）。关开关即 `AudioRecord.release()` 省电。
  详见 `docs/lopperelay/MICROPHONE.md`。

## 再加一个子工程

- IDE：左栏右键本解决方案 → 新建项目；
- 命令行：`loppe-cli new <名字> --platform=desktop|android|esp32|library --add-to=<本目录>`；
- 手工：目录里放好工程（有 `build.lpj`），在根 `build.lpj` 追加一行 `addsub "<目录>"`，
  并把它的 `pkg` 指向 `../thirdparty/loppe-<平台>-<版本>`（引擎包只留根这一份）。
