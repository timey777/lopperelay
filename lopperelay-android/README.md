# lopperelay_android — Android 工程

由 IDE 的「New Android Project」生成。**不用 gradle、不用 CMake、不用 Android Studio**，
本机不装 NDK / SDK 也能构建（工具链随 loppe 安装包走）。

## 构建

```
loppe-cli build . Debug      # 或 Release
```

产物：**`build/Debug/LoppeRelay.apk`**（Release = `build/Release/LoppeRelay.apk`），同目录还有
`liblopperelay_android.so` 与中间件。Debug / Release 各用各的目录，互不覆盖；
Debug 不优化（便于调试），Release 优化并去掉断言。

构建过程全部由 loppe-cli 自己跑：交叉编译 native → `aapt2` → `javac` → `d8` → `zipalign` →
`apksigner`。工具链（clang / sysroot / aapt2 / android.jar）取自
`<loppe 安装目录>/toolchain/android`，JDK 取自 `<loppe 安装目录>/jdk`（安装包自带）。

## 启动器图标

`res/` 是 res 资源目录（build.lpj 里的 `res = res`），build.lpj 打包时整目录编进 APK。
清单里 `android:icon="@mipmap/ic_launcher"` 指向 `res/mipmap-*/ic_launcher.png`。
换图标：把新的 `ic_launcher.png` 放进各 `mipmap-<密度>/`（48/72/96/144/192px），
自适应图标的前景/分层在 `res/mipmap-anydpi-v26/ic_launcher.xml`。

## Release 签名

`build.lpj` 里**没有签名配置** —— 第一次「Build > Build Release」时 IDE 会弹「发布签名」，
填 keystore / keystore 密码 / 密钥别名 / 密钥密码。保存后：

- 签名值写进工程里的 **`.loppe/release_signing.conf`**（两个密码加密存，拷到别的机器解不开）；
- `build.lpj` 的 `exe` 块里多一行 `import ".loppe/release_signing.conf"`。

**这两个文件都别删**：删了 conf 而留着 import，构建会报「文件不存在」；两个都删 =
回到「还没配」，下次编 Release 再弹一次。Debug 用 loppe 自带的 debug keystore，不用配。

手工改签名（不想开 IDE）：直接改 `.loppe/release_signing.conf` 里的
`release_keystore` / `release_store_pass` / `release_key_alias` / `release_key_pass`（密码可写明文，
下次在 IDE 里保存会重新加密）；`none` = 没配。

## 改 Android 版本 / 包名

| 项 | 在哪 | 说明 |
|---|---|---|
| 包名 | `build.lpj` 的 `package` | 同时决定 Java 包目录与 JNI 符号；改它要一起改 `AndroidManifest.xml` 和 Java 目录 |
| 最低版本 | `build.lpj` 的 `min_api` | 21~34（超出范围要重裁工具链里的 sysroot） |
| 目标平台 | `build.lpj` 的 `target_sdk` | 决定用哪个 `platforms/android-XX/android.jar`；工具链里没那份会报错并指出路径 |
| ABI | 固定 `arm64-v8a` | 换 ABI 要同时换引擎预编译包（解决方案根的 `../thirdparty/loppe-android-v<版本>/<abi>`） |

## 引擎：预编译包在解决方案根，共用一份

`../thirdparty/loppe-android-v<版本>/arm64-v8a/` 是引擎的 Android 预编译包（`lib/arm64-v8a/{libloppe.a,libfreetype.a}`
+ `include/`），三个子工程共用方案根上的这一份（本目录下**没有** `thirdparty/`）。

- 构建只编本工程自己的 cpp，引擎以静态库参与链接。
- **C++ 侧引擎引用只有一个入口**：`#include "loppe.h"`（包里的总入口）；只要某一层就用目录汇总头
  （`components/loppe_components.h` / `engine/loppe_engine.h` / `render/loppe_render.h` …）——
  见 `cpp/runtime/android_runtime.cpp`。
- 工程里不出现引擎源码，也不引用引擎源码路径。

## 目录

工程是**平铺的**：`AndroidManifest.xml` / `assets/` / `cpp/` / `java/` 都在根目录，没有 `app/src/main`
那几层（那是 Gradle 的约定，这里不用 Gradle，路径全在 `build.lpj` 里写明）。

| 文件 | 作用 |
|---|---|
| `build.lpj` | 工程描述：包名 / 清单 / Java 与 native 源 / API 级别（Release 签名在 `.loppe/release_signing.conf`）|
| `AndroidManifest.xml` | package=`com.example.lopperelay_android`、label=`lopperelay_android`、入口 `.MainActivity` |
| `java/…` | MainActivity + SurfaceView + 平台类 + JNI 声明 |
| `cpp/{jni,platform,runtime,scene}` | JNI 桥 + Android 平台层 + 运行时 + 你的场景 |
| `assets/ui/main.lui` | **界面**（唯一真相：改它就能改界面）|
| `assets/fonts/` | **自带字体**（中文字形；换字体 = 换这个目录里的文件）|
| `build/{Debug,Release}/` | 构建产物（自动创建）|
| `../AGENTS.md` | 解决方案的 AI 说明（子工程里没有这份）|
| `../docs/loppe-ui/` | 引擎文档，解决方案根共用一份（人读在根，AI 速查在 `ai/`）|
| `../thirdparty/loppe-android-v<版本>/` | 引擎预编译包，解决方案根共用一份（不要手改）|

**界面 = 一个 .lui 文件**（`assets/ui/main.lui`）：`MainActivity` 只把 assets 句柄交给 native
（`configurePlatform`），装载由场景自己做 —— `cpp/scene/main_scene.cpp` 的 `setup()` 里
`LoadAndroidAssetText("ui/main.lui")` 读文本 → 解析 → 交给引擎。C++ 侧其余都是「平台胶水」
（SurfaceView/EGL/输入/IME/JNI）。想加交互：在同一个 `setup()` 里绑事件
（选择器 = `#id`，跨控件重建依然有效）：

```cpp
onClick("#btn-hello", [](UIEventSystem::UIEvent&) { /* ... */ });
```

`setup()` 由宿主在场景成为当前场景时调用（`Stage::replaceScene`），与桌面模板、UI 内核同一套写法：
界面在 `setup()` 里装载，需要按控件对象改状态（`setText` / `setEnabled` …）就重写
`onControlsSynced()` —— `setup()` 返回时控件还没建出来。它**每完成一次结构同步来一次**（换界面、
动态挂片段也会再来），而且**不要加一次性守卫**：控件被换掉时，新控件只能靠这一趟重新对上
模型状态；加了守卫就是「新控件停在 DSL 初值」。重放是幂等的。参数 `subtreeRoot` 为 `nullptr`
= 整个场景；非空 = 只同步了那棵子树（预览槽）。

DSL 语法（`@style` / `@layout` / 控件树三段）与可用属性：查解决方案根的 `../docs/loppe-ui/`
（`ai/` 下是 AI 速查，其余是用户指南 / 控件清单 / 布局 / 自定义控件）；拿不准就先照
`assets/ui/main.lui` 改样式和文案试。

### 字体：工程自带，不靠系统

引擎是**单 face 模型**——默认字体一旦落到纯拉丁字体（Roboto 等），所有中文都会变成缺字方块。
所以模板在 `assets/fonts/` 里带了一份中文字体，`cpp/runtime/android_runtime.cpp` 的
`initializeResources()` 在解析界面之前显式加载它：

```cpp
resourceManager.loadFont("fonts/AlibabaPuHuiTi-3-35-Thin.ttf", "AppFont");
resourceManager.setDefaultFont("AppFont", 14.0f);
```

换字体：把新文件丢进 `assets/fonts/`，改上面两行里的文件名即可。
**不要**指望引擎去扫系统字体——OEM 之间字体目录/文件名并不统一，`loadSystemDefaultFont()`
在 Android 上按设计返回 false（字体由工程资源提供）。

### 界面不止一份 `.lui`

`assets/ui/` 下可以放任意多份 `.lui`（整个 `assets` 目录都打进 APK），
`main.lui` 只是模板给的那一份：

- **整屏换**：改 `MainScene::uiAssetPath` 指向新的 assets 路径，再调一次 `scene->setup()`
  （setup 就是装载入口，可重复调用）；或者干脆在 `setup()` 里换成别的来源（磁盘 / 网络）。
- **外壳 + 每页一份**（推荐）：`main.lui` 末尾留空 `panel(id="page-slot") {}` 当挂载点，
  读 assets 文本后调 `ComponentInstantiator::SpawnElementViewUnderId(scene, "page-slot", 文本,
  documentRuntime)`；换页前对上次返回的 `ElementView` 调 `remove()`。

细节见 `../docs/loppe-ui/LOPPE_MULTI_UI.md`。

## 安装 / 看日志（不是 build 动作）

```
adb install -r build/Debug/LoppeRelay.apk
# Release 包：adb install -r build/Release/LoppeRelay.apk
# 应用日志：native 侧 tag 固定为下面三个（**不是工程名**；`adb logcat -s lopperelay_android` 会什么都看不到）
adb logcat -s LoppeAppPlatform LoppeAppRuntime LoppeAppScene
# 引擎日志（LOPPE_LOG/WARN/ERROR）：引擎在 Android 上直写 logcat（tag Loppe）
adb logcat -s Loppe
# 崩溃记录（Java 异常 / native tombstone）：单独看 crash buffer
adb logcat -b crash -v threadtime -d
```

## 注意

- **源文件自动发现**：`build.lpj` 的 `sources` / `java` 用 glob（`cpp/**.c`、
  `**.cpp`、`java/**.java`）—— 加减自己的源文件、新建子目录都不用改清单；
  `cpp/**.h` 写在 `view` 里（看得见、不编译）。引擎那侧不用管（链预编译包）。
- **`assets/` 整个目录都会打进 APK**（`assets` 那行指向它），换界面不用改构建。
- **每次构建都会重跑打包步骤**（aapt2 / javac / d8 / 签名），不做增量。
- 工具链 / JDK 找不到时，报错会点名缺什么、该放哪：工具链看 `<loppe 安装目录>/toolchain` 或
  `LOPPE_TOOLCHAIN`，JDK 看 `<loppe 安装目录>/jdk` 或 `LOPPE_JDK`。
