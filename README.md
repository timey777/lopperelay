# LoppeRelay

跨设备投递箱 + 剪贴板。密码即身份：密码相同的设备自动发现、互相认证、加密传输，密码不同则完全看不见。

一个解决方案，三个工程，一套核心逻辑：

| 工程 | 是什么 | 产物 |
|---|---|---|
| `lopperelay-core` | 通用库：身份派生、设备模型、设备列表、行 DSL 生成 | `build/<配置>/liblopperelay_core.a` |
| `lopperelay-desktop` | Windows / Linux 桌面端 | `build/<配置>/LoppeRelay.exe` |
| `lopperelay-android` | 安卓端 | `build/<配置>/LoppeRelay.apk` |

本目录是**解决方案**：引擎包（`thirdparty/`）、引擎文档（`docs/loppe-ui/`）和 AI 说明（`AGENTS.md`）都只留根上这一份，子工程里没有。

## 获取编译工具

构建统一用 `loppe-cli`，随 LOPPE IDE 提供，下载地址：<https://loppe.cn>。工具链、sysroot、aapt2、android.jar、JDK 全由它自己找，**不用**装 CMake / gradle / msbuild，也不要手敲 clang / javac 命令。

## 构建

在解决方案根一条命令编全部（core 由 `lopperelay-desktop` 的 `addsub` 引入，引擎会自动先编库再链）：

```
loppe-cli build . Debug          # → build/Debug/{liblopperelay_core.a, LoppeRelay.exe, LoppeRelay.apk}
loppe-cli build . Release
loppe-cli config . Debug         # 只解析并打印清单，不编译
```

只编一个：`loppe-cli build . Debug --targets=lopperelay_desktop`（进子目录 `loppe-cli build . Debug` 也行）。产物统一落解决方案根的 `build/<配置>/`。

安卓直接编 core 源码，不链桌面那份 `.a`：`.a` 是平台产物（Windows 的 `.a` 进不了 APK），而 core 是纯逻辑、无平台依赖，一份源码同时进两端。

出安装包按 `AGENTS.md` 的顺序：先 `loppe-cli build . Release`（再 `--os=linux`），最后 `loppe-cli setup .` 只打包。`setup` 不编译，只捡 Release 产物。

## 功能现状

已通过：密码 → 身份（tag / 指纹 / authKey）、设备模型、局域网发现、握手与会话密钥、加密会话、文件传输（多会话并发、进度、原子落盘、SHA-256 校验、离线排队）、剪贴板双向同步、多组并行、发送确认、按组分目录、随机设备名。收件箱、发件箱、剪贴板三栏都是真实数据，没有示例数据。

| 块 | 状态 |
|---|---|
| 身份 / 设备带 | 真实（发现 + 逐台认证；设备卡带组名小标） |
| 发件箱 | 真实（`--send=` / 拖到设备卡直发 / 拖到空白弹窗选人；十格进度条） |
| 收件箱 | 真实（收到即落盘，`.part` → 校验 → 改名，按组分目录） |
| 剪贴板 | 真实（文本双向同步，开关默认：共享组关 / 自建组开，可切换并落盘；40 条历史） |
| 多组 | 默认共享组 + 自建组同时在线，设置弹窗里管理 |
| 发送确认 | 共享组发文件要先问对方同意；自建组免确认 |
| 麦克风 | 手机麦克风实时传给电脑当输入设备；开关在手机端、默认关（见 [文档](docs/lopperelay/MICROPHONE.md)） |

**两组**：程序启动就有一个默认共享组（密码 `lopperelay-demo-2026`），装了的人自动同组；点标题栏「设置」可改设备名、加自建组（组名 + 至少 10 位密码）。共享组发文件要先弹窗问对方「接收/拒绝」，剪贴板同步默认关；自建组免确认、剪贴板默认开，收到的文件落 `收件根目录/<组名>/`（共享组落 `收件根目录/共享/`）。剪贴板开关在右侧页脚，改完写进 `groups.cfg`。

**拖放发送**：拖到设备卡 → 直接发给那台；拖到空白处 → 弹「发给谁」选人；命令行 `--send=` → 等第一台设备认证后自动发。

**还没做**：组配置持久化（密码只存内存，有意不落盘）；安卓端传输面板；剪贴板图片；设置弹窗的「打开组目录」入口。

## 快速体验

同机开两个进程，同密码互相可见并认证（**必须给不同的 `--port`**，窗口进程是单实例的）：

```
build/Debug/LoppeRelay.exe --name=笔记本 --port=47811
build/Debug/LoppeRelay.exe --name=我的手机 --port=47812   # 两边日志都会出现 "[link] 已认证 …"
build/Debug/LoppeRelay.exe --name=陌生人 --port=47813 --password=another-password-xyz   # 看不见前两个
build/Debug/LoppeRelay.exe --demo               # 不碰网络，回到三台假设备
```

传一个文件（第一台认证完成后自动发出）：

```
build/Debug/LoppeRelay.exe --name=甲 --port=47811 --inbox=D:/收件箱A
build/Debug/LoppeRelay.exe --name=乙 --port=47812 --inbox=D:/收件箱B --send=D:/big.bin
```

其它参数：`--port=47811`、`--group=239.255.42.99`、`--inbox=<目录>`、`--send=<文件>`（可重复）。

## 自检

```
build/Debug/LoppeRelay.exe --selftest    # 无头：哈希/KDF/ChaCha20/HKDF 标准向量、握手成功与拒绝、
                                        #       加密通道、真实 TCP 回环、双 PeerLink 互认、传输全链路
build/Debug/LoppeRelay.exe --check       # 开窗→装场景→立刻退出，只为验证 .lui 能解析
```

改完 `.lui` 先跑 `--check`，比手动开程序快。`--check` 会闪一下窗口（解析器依赖引擎初始化，绕不开）。

## 文档

| 文档 | 内容 |
|---|---|
| [架构与设计](docs/lopperelay/ARCHITECTURE.md) | 三层结构、模块边界、设计约定 |
| [发现与握手](docs/lopperelay/NETWORK.md) | 局域网发现、名片协议、挑战应答、加密会话 |
| [传输与剪贴板](docs/lopperelay/TRANSPORT.md) | 文件传输帧格式、原子落盘、进度、剪贴板同步 |
| [手机麦克风](docs/lopperelay/MICROPHONE.md) | 手机声音传给电脑、虚拟麦克风、权限与省电 |
| [桌面端](docs/lopperelay/DESKTOP.md) | 无边框窗口、与设计稿的差异 |
| [已知坑](docs/lopperelay/PITFALLS.md) | 构建和运行时踩过的坑 |
| [引擎文档](docs/loppe-ui/) | LOPPE UI 的 DSL / 控件 / CLI 手册 |
| [AGENTS.md](AGENTS.md) | 构建、目录结构、各子工程要点（给 AI 助手） |

每个文档都有对应的 `_EN.md` 英文版。
