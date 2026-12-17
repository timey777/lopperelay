# LoppeRelay

A cross-device dropbox + clipboard. The password *is* the identity: devices with the same password discover each other, authenticate, and transfer over an encrypted channel; devices with a different password are completely invisible to each other.

One solution, three projects, one core:

| Project | What it is | Output |
|---|---|---|
| `lopperelay-core` | Common library: identity derivation, device model, device list, row DSL generation | `build/<config>/liblopperelay_core.a` |
| `lopperelay-desktop` | Windows / Linux desktop app | `build/<config>/LoppeRelay.exe` |
| `lopperelay-android` | Android app | `build/<config>/LoppeRelay.apk` |

This directory is a **solution**: the engine package (`thirdparty/`), engine docs (`docs/loppe-ui/`), and the AI guide (`AGENTS.md`) live only at the root, not in each subproject.

## Get the build tool

Builds use `loppe-cli`, shipped with the LOPPE IDE. Download it here: <https://loppe.cn>. The toolchain, sysroot, aapt2, android.jar, and JDK are all located by the tool itself — you do **not** need CMake / gradle / msbuild, and should not invoke clang / javac by hand.

## Build

From the solution root, one command builds everything (core is pulled in by `lopperelay-desktop`'s `addsub`; the engine builds the library before linking):

```
loppe-cli build . Debug          # → build/Debug/{liblopperelay_core.a, LoppeRelay.exe, LoppeRelay.apk}
loppe-cli build . Release
loppe-cli config . Debug         # only parse and print the build manifest, no compilation
```

Build just one: `loppe-cli build . Debug --targets=lopperelay_desktop` (or `loppe-cli build . Debug` from inside the subproject). Outputs all land in the solution root's `build/<config>/`.

Android compiles the core sources directly and does not link the desktop `.a`: a `.a` is a platform artifact (a Windows `.a` cannot go into an APK), while core is pure platform-independent logic, so one copy of the source feeds both ends.

To produce an installer, follow the order in `AGENTS.md`: first `loppe-cli build . Release` (then `--os=linux`), and finally `loppe-cli setup .`, which only packages. `setup` does not compile — it just picks up the Release outputs.

## Features

Done: password → identity (tag / fingerprint / authKey), device model, LAN discovery, handshake and session key, encrypted sessions, file transfer (concurrent sessions, progress, atomic writes, SHA-256 verification, offline queueing), bidirectional clipboard sync, multiple groups, send confirmation, per-group directories, random device names. The inbox, outbox, and clipboard panes all show real data — no placeholders.

| Area | Status |
|---|---|
| Identity / device strip | Real (discovery + per-device auth; device cards carry a group badge) |
| Outbox | Real (`--send=` / drag onto a device card / drag onto blank space to pick recipients; 10-cell progress bar) |
| Inbox | Real (writes on arrival, `.part` → verify → rename, organized per group) |
| Clipboard | Real (bidirectional text sync, toggle defaults: shared group off / own groups on, persisted; 40 history entries) |
| Multiple groups | Default shared group + self-created groups online at once, managed in the Settings dialog |
| Send confirmation | Shared group asks the peer to accept before sending; own groups skip it |
| Microphone | Phone mic streamed to the PC as an input device; switch is on the phone, off by default (see [docs](docs/lopperelay/MICROPHONE_EN.md)) |

**Groups**: a default shared group exists on startup (password `lopperelay-demo-2026`); everyone with the app joins it automatically. Click "Settings" in the title bar to rename this device or add an own group (name + password of at least 10 characters). The shared group asks the peer "Accept / Reject" before sending a file and has clipboard sync off by default; own groups skip confirmation, default clipboard sync to on, and put received files under `inbox/<group>/` (shared group uses `inbox/shared/`). The clipboard toggle is in the right footer and is saved to `groups.cfg`.

**Drag to send**: drag onto a device card → send to that device only; drag onto blank space → a "Send to whom" picker; `--send=` → auto-send to the first authenticated device.

**Not done yet**: group config persistence (passwords live only in memory, intentionally); an Android transfer panel; clipboard images; a per-group "Open directory" entry in Settings.

## Quick start

Run two processes on one machine, same password (they must use **different `--port` values** — the windowed process is single-instance):

```
build/Debug/LoppeRelay.exe --name=Laptop --port=47811
build/Debug/LoppeRelay.exe --name=Phone --port=47812      # both logs show "[link] authenticated …"
build/Debug/LoppeRelay.exe --name=Stranger --port=47813 --password=another-password-xyz   # cannot see the first two
build/Debug/LoppeRelay.exe --demo               # no networking, back to three fake devices
```

Transfer a file (auto-sent once the first device authenticates):

```
build/Debug/LoppeRelay.exe --name=Alice --port=47811 --inbox=D:/inboxA
build/Debug/LoppeRelay.exe --name=Bob --port=47812 --inbox=D:/inboxB --send=D:/big.bin
```

Other flags: `--port=47811`, `--group=239.255.42.99`, `--inbox=<dir>`, `--send=<file>` (repeatable).

## Self-test

```
build/Debug/LoppeRelay.exe --selftest    # headless: hash/KDF/ChaCha20/HKDF vectors, handshake accept and reject,
                                        #   encrypted channel, real TCP loopback, two PeerLinks authenticating, full transfer path
build/Debug/LoppeRelay.exe --check       # open a window → build the scene → exit immediately, only to verify .lui parsing
```

Run `--check` after editing a `.lui` — faster than opening the app each time. It flashes a window (the parser depends on engine initialization; unavoidable).

## Documentation

| Document | Contents |
|---|---|
| [Architecture](docs/lopperelay/ARCHITECTURE_EN.md) | Three-layer structure, module boundaries, design conventions |
| [Discovery & handshake](docs/lopperelay/NETWORK_EN.md) | LAN discovery, beacon protocol, challenge-response, encrypted sessions |
| [Transport & clipboard](docs/lopperelay/TRANSPORT_EN.md) | Transfer frame format, atomic writes, progress, clipboard sync |
| [Phone microphone](docs/lopperelay/MICROPHONE_EN.md) | Phone audio to PC, virtual mic, permissions and power |
| [Desktop](docs/lopperelay/DESKTOP_EN.md) | Borderless window, differences from the design mockup |
| [Pitfalls](docs/lopperelay/PITFALLS_EN.md) | Build and runtime gotchas |
| [Engine docs](docs/loppe-ui/) | LOPPE UI manuals for DSL / controls / CLI |
| [AGENTS.md](AGENTS.md) | Build, layout, per-subproject notes (for AI assistants) |

Every document has a Chinese counterpart (the non-`_EN` file of the same name).
