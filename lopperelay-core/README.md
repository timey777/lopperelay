# lopperelay_core — 类库工程（模板）

用 **loppe-cli** 构建的静态库骨架：只产出库文件，不出可执行程序。

```
src/hello.h          公开头文件（用本库的代码 include 它）
src/hello.cpp        实现（换成你库真正的源码；新增文件放进 src/ 就会自动编译）
build.lpj            构建真相（loppe-cli build . Debug）
build/               构建产物（loppe-cli 生成，别手改）
```

> 本工程**不依赖 loppe 引擎**，所以本目录下没有 `thirdparty/`。引擎头文件在解决方案根的
> `../thirdparty/loppe-desktop-v<版本>/<目标>/include/`（子工程共用一份）；文档在
> `../docs/loppe-ui/`，AI 说明在根上的 `../AGENTS.md`。

## 构建

```bash
loppe-cli build . Debug          # 产物 build/Debug/liblopperelay_core.a
loppe-cli build . Release
loppe-cli config . Debug         # 只解析构建脚本、打印清单，不编译
```

本工程只有 `build.lpj` 一份构建描述，不要用 cmake / make / msbuild，也不用手敲 clang 命令行。

## 怎么用这个库

- **并进同一个解决方案**（推荐）：把本目录当作解决方案的子工程 —— 在它的根 `build.lpj` 里写
  `addsub "<本目录>"`，IDE 里右键解决方案 → 新建项目建出来的工程已经这么接好。
- **单独链接**：在对方工程的 `build.lpj` 里把 `build/<配置>/liblopperelay_core.a` 写进 `link`，
  并把 `src/` 加进对方的 `include`。

## 改这个库

- 接口写在 `src/lopperelay_core.h`（外部可见），实现放 `.cpp`；新增源码放进 `src/`（含子目录）就会自动编译，
  新增子目录要把目录加进 `build.lpj` 的 `include`。
- 要用引擎的类型/控件：`#include "loppe.h"`（头文件在 `../thirdparty/loppe-desktop-v<版本>/<目标>/include/`）。
- 想做成动态库：把 `kind = static` 改成 `kind = shared`（产物变成 `lopperelay_core.dll` / `liblopperelay_core.so`）。
