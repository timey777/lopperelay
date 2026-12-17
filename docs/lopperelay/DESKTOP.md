# 桌面端窗口与设计取舍

> 📖 中文 | [English](DESKTOP_EN.md)

## 无边框窗口

窗口本身没有系统标题栏，一切窗口动作都自己接（`src/app_delegate.h`）：

| 动作 | 做法 |
|---|---|
| 去掉边框 | `glfwSetWindowAttrib(win, GLFW_DECORATED, GLFW_FALSE)`，建窗后在 `build()` 里调。两个平台都做（`ApplyBorderless()` 里这条在 `#if` 外面） |
| 拖动 / 缩放 | Windows：按下时按客户区坐标算系统命中码（`HTCAPTION` / `HTLEFT` / `HTTOPLEFT` …），`ReleaseCapture()` + `SendMessage(WM_NCLBUTTONDOWN, 命中码)` 交给系统走原生拖拽（带贴边吸附） |
| 拖动（Linux） | 没有 WM 标题栏可点，是手动的：按下时记 `grab*`（光标在客户区里的偏移），`onMouseMove` 里 `glfwSetWindowPos(窗口位置 + 当前本地坐标 - grab)`。用偏移当锚点不累加位移，窗口动了本地坐标会自己变，不会漂 |
| 双击标题栏 | 自己判双击（间隔 350ms、位移 6px 内）→ 最大化 / 还原。**必须在按下这一下判**：拖动走的是系统消息，第二次按下的抬起事件被系统接管，等抬起再判永远判不到 |
| 最小化 / 关闭 | 标题栏按钮 → `IWindowHost` 回调到 `AppDelegate`（`glfwIconifyWindow` / `glfwMaximizeWindow` / `glfwRestoreWindow` 跨平台，别再套 `#if`） |
| 圆角 | Windows：`DwmSetWindowAttribute(hwnd, 33 /* CORNER_PREFERENCE */, DWMWCP_ROUND)`；老系统上失败无害。Linux 无此调用 |

标题栏可用区判定抽成 `IsCaptionArea`：右侧 130px 让给窗口按钮、150–215 让给"设置"，Windows 命中测试和 Linux 拖动共用同一份。
标题栏右侧 118px 留给三个按钮，其余整条都能拖（`HitTestChrome` 里的常量）——按钮改位置或改宽度，这些数都要跟着改，否则"点按钮变成拖窗口"。

Linux 目前没有边缘拖拽缩放：Windows 的四边 5px 命中在 `HitTestChrome` 里，Linux 没对应实现（要做就得给 X11 发 `_NET_WM_MOVERESIZE`）。窗口尺寸是设计稿固定的 1120×720，先不用。
这份 Linux GLFW 包只编了 X11（`DT_NEEDED` 里没有 libwayland），`glfwSetWindowPos` 在 Wayland 会话下也有效（走 XWayland）。

## 与设计稿的已知差异

| 设计稿 | 现在 | 原因 |
|---|---|---|
| 设备卡虚线边框 | 实线边框 | DSL 不支持 `border-style: dashed`（`LOPPE_DSL_AI_REFERENCE.md` 第 311 行） |
| 矢量图标（显示器 / 手机 / 文件 / 图片） | 几何小方块 + 文字（PDF / PNG / ZIP / 目录 / 文图链） | DSL 没有图标控件；`background-image` 得先有成套 PNG 资源 |
| 行悬停才出现的「打开 / 定位」 | 不显示 | DSL 没有"父级 hover 改子级"的选择器，做不出悬停才出现 |
| 拖到某张设备卡就只发给它 | **已实现**：drop 回调触发瞬间取光标坐标，对设备卡做命中判定——拖到卡片上只发该设备，拖到空白处弹"选择接收方" | 内核 drop 回调只给路径，坐标由应用侧在回调里用 `glfwGetCursorPos` 补取 |
| 发件箱有固定目录 `D:/发件箱` | 显示当前这批文件**真实的来源目录**，空闲时不显示 | 发出去的文件是用户从哪儿拖来的，没有"发件箱目录"这回事 |
| 窗口外圈圆角 14px + 描边 | DWM 系统圆角 | 边框盒贴着窗口边界，DSL 的 `border-radius` 只能切自己那块矩形，切不出透明角 |
