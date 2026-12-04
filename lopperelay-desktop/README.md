# lopperelay_desktop — 桌面工程（模板）

用 **loppe-cli** 构建的桌面工程骨架：界面写在 `ui/main.lui`，C++ 只负责把它读进来交给引擎。

```
ui/main.lui          界面（改这个文件就能改界面；重跑即可，不用重编）
src/main.cpp         入口（建 AppDelegate 并 run）
src/app_delegate.h   开窗 + 资源根 + 系统字体 + 装场景
src/MainScene.*      读 ui/main.lui → 解析 → 交给引擎（想加交互在这里绑事件）
build.lpj            构建真相（loppe-cli build . Debug）
build/               构建产物（loppe-cli 生成，别手改）
```

> 工程在**解决方案**里：`AGENTS.md`（合并的一份）、`docs/loppe-ui/`、`thirdparty/` 都在
> **解决方案根**，本目录下都没有 —— 引用它们写 `../AGENTS.md`、`../docs/loppe-ui/…`、
> `../thirdparty/…`；具体路径看 `build.lpj` 里 `pkg =` 那一行。
>
> 引擎包 `thirdparty/loppe-desktop-v<版本>/{win-x64,linux-x64}/` 是所有子工程共用的一份。

引擎的 C++ API 只有一个入口：`#include "loppe.h"`（包里的总入口）。只需要某一层就用目录汇总头
（`components/loppe_components.h` / `engine/loppe_engine.h` / `render/loppe_render.h` …）——
本模板各源文件就是这么引的，见 `src/app_delegate.h`。

## 构建 / 运行

```bash
loppe-cli build . Debug          # 产物 build/Debug/lopperelay_desktop.exe
loppe-cli build . Release        # 无控制台窗口
loppe-cli config . Debug         # 只解析构建脚本、打印清单，不编译
```

参数（`--targets` / `--out`）与产物位置、编译输出怎么读：`../docs/loppe-ui/LOPPE_CLI_GUIDE.md`。
本工程只有 `build.lpj` 一份构建描述，不要用 cmake / make / msbuild，也不用手敲 clang 命令行。

## 改界面

只改 `ui/main.lui`。exe 启动时按这个顺序找它（相对 exe 所在目录）：

1. `ui/main.lui`（把 `ui/` 拷到 exe 旁边 = 发布形态）
2. `../ui/main.lui`
3. `../../ui/main.lui`（工程布局：exe 在 `build/<配置>/`）
4. 再往上还有 `../../../…/ui/main.lui`，以及 `../../<exe 名>/ui/main.lui` 这一路
   （工程被放进解决方案时：exe 在 `<解决方案>/build/<配置>/`，界面在 `<解决方案>/<项目目录>/ui/`）

DSL 语法（`@style` / `@layout` / 控件树三段）与可用属性：查解决方案根的 `../docs/loppe-ui/`
（`ai/` 下是 AI 速查，其余是用户指南 / 控件清单 / 布局 / 自定义控件）；拿不准就先照
`ui/main.lui` 改样式和文案试。

### 界面不止一份 `.lui`

`ui/main.lui` 是模板给的那一份，**不是上限**。想拆成多个界面（像网页多页那样）：

- **外壳 + 每页一份**（推荐）：`ui/main.lui` 末尾留一个空 `panel(id="page-slot") {}` 当挂载点，
  每页写一份 `ui/xxx.lui`，在 `src/MainScene.cpp` 里读文本后调
  `ComponentInstantiator::SpawnElementViewUnderId(scene, "page-slot", 文本, getDocumentRuntime())`；
  换页前对上次返回的 `ElementView` 调 `remove()`。
- **整屏换**：每份 `.lui` 写完整界面，切换时重新 `parse` + `notifyASTUpdated`（入门指南 §4 那条路）。

挂载点高度、卸载、多文件共享样式（`ResolvedRuleScope::Local` / `Global`）、常见错误：
`../docs/loppe-ui/LOPPE_MULTI_UI.md`。

图片（`image` 的 `src` / `background-image`）两种路径基准：

- `images/logo.png` —— 相对 **exe 所在目录**
- `~/images/logo.png` —— 相对 **`ui/main.lui` 所在目录**（图片和界面放一起时用这个）

## 加交互

DSL 只需要给控件一个 id：

```lui
button(id="btn-hello", class="primary") { text(value="Say hi") }
```

C++ 侧在 `src/MainScene.cpp` 的 `setup()` 里绑（选择器 = `#id`，跨控件重建依然有效）：

```cpp
onClick("#btn-hello", [](UIEventSystem::UIEvent&) { /* ... */ });
```

改文字按 id 找控件 setText（引擎标准做法，控件 API 见包里的 `components/loppe_components.h`）。
「首帧就要看到的运行期状态」写进重写的 `onControlsSynced()`——`setup()` 返回时控件还没建出来，
那里才是控件已就绪的时机（与 Android / ESP32 模板同一个契约）。

它**每完成一次结构同步来一次**，而且**不加一次性守卫**：控件被换掉时（编辑让节点身份对不齐、
换界面、挂片段），新控件只能靠这一趟重新对上模型状态；加了守卫就是「新控件停在 DSL 初值」。
重放本身是幂等的（`setText` 同值空转、`bind` 默认替换同槽位）。
参数 `subtreeRoot` 为 `nullptr` = 整个场景；非空 = 只同步了那棵子树（预览槽）：

```cpp
void AppMainScene::onControlsSynced(ResolvedNode* /*subtreeRoot*/) {
    auto ctrl = getControlManager()->findControlById("lb-hint");
    if (auto* hint = dynamic_cast<Text*>(ctrl.get()))
        hint->setText("ui: " + uiRel_);   // 模板里用它显示实际读到的 .lui
}
```

## 发布

把 `ui/` 拷到 exe 旁边（或打进安装包），exe 就能独立跑；引擎是静态库，已经链进 exe。

## 渲染后端（OpenGL / 纯 CPU）

默认走 OpenGL（显卡驱动）。在 `build.lpj` 的 `define` 里加上 `LOPPE_RENDER_CPU`，就编成纯 CPU 渲染：
不创建 OpenGL 上下文、不加载显卡驱动，内存能省掉驱动那部分（实测 61MB → 5MB 量级）。

```lua
    define  = [ LOPPE_STATIC, LOPPE_RENDER_CPU ]
```

`src/main.cpp` 里据此调 `SetRenderBackend(RenderBackend::Cpu)`（已有 `#if defined(...)` 包着，
不加 define 就等于没写）。默认不设 = OpenGL，行为与以前完全一致。

代价是逐像素软件光栅：画面与显卡路径几乎一致（99.3% 像素完全相同、最大差 1/255），帧率低一些。
适合：远程桌面 / 虚拟机 / 没有可用显卡驱动的机器，或者对常驻内存敏感的工具类程序。
细节与实测数字：仓库 `knowledge/app-memory-footprint.md`。
