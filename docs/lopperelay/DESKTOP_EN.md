# Desktop Window & Design Trade-offs

> [中文](DESKTOP.md) | English

## Borderless window

The window has no system title bar; every window action is wired up manually (`src/app_delegate.h`):

| Action | How |
|---|---|
| Remove the border | `glfwSetWindowAttrib(win, GLFW_DECORATED, GLFW_FALSE)`, called in `build()` after the window is created. Done on both platforms (this line sits outside `#if` in `ApplyBorderless()`) |
| Drag / resize (Windows) | On press, compute a system hit code from client coordinates (`HTCAPTION` / `HTLEFT` / `HTTOPLEFT` …), then `ReleaseCapture()` + `SendMessage(WM_NCLBUTTONDOWN, hitCode)` to let the system do native dragging (with snap-to-edge) |
| Drag (Linux) | No WM title bar to click, so it is manual: on press record `grab*` (cursor offset within the client area), then in `onMouseMove` call `glfwSetWindowPos(windowPos + currentLocalCoord - grab)`. Using the offset as an anchor instead of accumulating deltas avoids drift as local coordinates change when the window moves |
| Double-click title bar | Detect a double-click ourselves (within 350 ms and 6 px) → maximize / restore. **Must decide on the press itself**: dragging goes through system messages, so the second press's release is consumed by the system and waiting for release never fires |
| Minimize / close | Title-bar buttons → `IWindowHost` callback into `AppDelegate` (`glfwIconifyWindow` / `glfwMaximizeWindow` / `glfwRestoreWindow` are cross-platform; do not wrap them in `#if`) |
| Rounded corners | Windows only: `DwmSetWindowAttribute(hwnd, 33 /* CORNER_PREFERENCE */, DWMWCP_ROUND)`; failure on older systems is harmless. Linux has no equivalent |

Caption-area hit testing is factored into `IsCaptionArea`: 130 px on the right is reserved for window buttons and 150–215 for "Settings"; the Windows hit test and Linux dragging share this one definition.
The right 118 px of the title bar is for the three buttons; the rest of the strip is draggable (constants in `HitTestChrome`). When buttons move or resize, these numbers must be updated together, or "clicking a button drags the window".

Linux has no edge-drag resizing: Windows' four-edge 5 px hit zones live in `HitTestChrome`, with no Linux equivalent (it would require sending `_NET_WM_MOVERESIZE` to X11). The window is the mockup's fixed 1120×720, so this is deferred.
This Linux GLFW build is X11-only (no libwayland in `DT_NEEDED`), so `glfwSetWindowPos` also works in a Wayland session (via XWayland).

## Known differences from the design mockup

| Mockup | Now | Reason |
|---|---|---|
| Dashed device-card border | Solid border | DSL does not support `border-style: dashed` (line 311 of `LOPPE_DSL_AI_REFERENCE.md`) |
| Vector icons (monitor / phone / file / image) | Geometric squares + text (PDF / PNG / ZIP / folder / link) | DSL has no icon control; `background-image` needs a full PNG asset set first |
| Open / locate controls appear on row hover | Not shown | DSL has no "parent hover changes child" selector, so hover-reveal is impossible |
| Dropping on a device card sends only to it | **Implemented**: the drop callback grabs the cursor position at that instant and hit-tests device cards — drop on a card sends to that device, drop on blank space opens a recipient picker | The kernel drop callback gives only a path; the app recovers the coordinates with `glfwGetCursorPos` in the callback |
| Outbox has a fixed directory `D:/outbox` | Shows the **real source directory** of the current batch, blank when idle | Sent files come from wherever the user dragged them; there is no "outbox directory" |
| Window outer corner radius 14px + outline | DWM system corner radius | The border box hugs the window edge; DSL `border-radius` only clips its own rectangle and cannot produce transparent corners |
