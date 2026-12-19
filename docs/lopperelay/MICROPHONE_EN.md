# Phone Microphone for PC

> [中文](MICROPHONE.md) | English

Streams the phone's microphone to the PC in real time, so the PC sees it as a microphone input (selectable in WeChat / Zoom / system recording). **The switch is on the phone and defaults to off** — audio is captured only while it is on, to avoid draining the battery. On the PC, once the virtual microphone is installed, reception is on by default.

## How to use

1. **Windows**: the driver ships with the installer and **is installed silently during setup**. The installer elevates itself at startup (one UAC prompt when it opens — click Yes); extraction and the post-install driver step then run in the same administrator process, so the driver setup does not raise a second UAC prompt. If your system policy still asks to confirm the driver publisher, Windows may show one "install this device software" prompt — click Install. When the driver was just installed, the wizard's finish page shows a check box: "The computer must be restarted to finish. Restart now"; clicking Finish reboots (uncheck it to reboot later yourself). If it wasn't installed during setup (UAC declined), the app tries once more on first launch; you can also run `LoppeRelay.exe --install-mic-driver` at any time. **Installation is detected only by the presence of `CABLE Input`** — an existing Voicemeeter doesn't count, because its input only produces sound when the Voicemeeter mixer is running with B1 routing enabled. Audio is written to `CABLE Input` (matching the always-recordable `LoppeRelay Output`) when present, falling back to `Voicemeeter Input` otherwise. After installing and rebooting, pick `LoppeRelay Output (VB-Audio Virtual Cable)` as the microphone in your meeting/voice app.
   **Linux**: nothing extra to install. The app creates a null sink named `lopperelay_mic` via `pactl` and writes audio into it; select its `Monitor of LoppeRelay Mic` as the microphone in Zoom / system sound settings. Requires PulseAudio (`pactl` and `libpulse-simple.so.0`) on the machine.
2. Phone and PC must be in the **same password** group and authenticated (the device card lights up).
3. On the phone, turn on the "Mic to PC" switch. The first time, a permission prompt appears — allow it.
4. On the PC, select the virtual microphone as the input device in the target app; you will hear the phone's audio.

Turning the switch off stops capture and streaming, so it uses no power. Capture continues while the phone is in the background or locked (kept alive by the foreground service) until you turn it off.

## Implementation

### Layers

```
Phone AudioRecord (Java, 8 kHz mono 16-bit)
   → JNI onMicFrame(short[]) → AndroidRuntime → MainScene → default group's MicBridge
   → μ-law encode → TransferService broadcasts MicOn/MicPcm/MicOff (over an authenticated encrypted session)
   → PC's LoppeRelayService MicBridge receives → μ-law decode to PCM
   → IMicSink: Windows WASAPI writes CABLE Input / Linux PulseAudio writes the null sink
```

### Protocol (`transport/wire.h`)

Three message types were added to the existing `[1-byte type][payload]` binary frame:

| Type | Byte | Payload |
|---|---|---|
| MicOn | `M` | stream id + sample rate |
| MicPcm | `N` | stream id + monotonic sequence + μ-law bytes (one 20 ms frame) |
| MicOff | `F` | stream id |

One stream id per push; MicOff carries the same id to close. Sequence numbers are monotonic and the receiver drops duplicates / out-of-order frames. All messages travel over the authenticated session, sharing the encrypted channel with files and clipboard — passwords and keys never go on the wire.

### Codec (`transport/ulaw.h`)

G.711 μ-law: 16-bit PCM → 8-bit, 8 kHz mono, 64 kbps, 20 ms per frame (160 samples = 160 bytes μ-law). Encode and decode both live in core, shared by both ends; the self-test covers full-range round-trip error and batch codecs.

### Sending (`MicBridge::BeginStream / PushFrame / EndStream`)

The phone uses a "passive push" mode: AudioRecord's blocking read naturally runs on a Java thread, so a full frame is pushed in over JNI, and core only encodes and broadcasts. There is no C++ capture thread. The switch defaults off; turning it on calls `BeginStream` (broadcast MicOn), each frame calls `PushFrame` (broadcast MicPcm), and turning it off calls `EndStream` (broadcast MicOff).

### Receiving (`MicBridge::OnMicOn / OnMicPcm / OnMicOff`)

The PC handles only one active stream at a time: a new MicOn replaces the old one (mixing multiple simultaneous phones is not supported yet). MicPcm is decoded to 16-bit PCM and fed to `IMicSink`. When the buffer is full, frames are dropped — for real-time audio it is better to lose a frame than to accumulate latency.

**Late join**: if the phone turns the mic on before the PC is connected, the `MicOn` broadcast went to 0 sessions and is lost; only `MicPcm` frames arrive afterwards. On receiving a `MicPcm` for an unknown stream id, the receiver adopts it as a new stream (opens the sink and starts receiving from that frame), without needing a re-sent `MicOn`.

### Platform output (`lopperelay-desktop/src/mic_output_*.cpp`)

- **Windows**: COM enumerates render endpoints, prefers VB-CABLE's `CABLE Input` (falling back to `Voicemeeter Input`), and pushes PCM through `IAudioClient` in shared mode with `AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY` (the device mix format is usually 48 kHz stereo; an 8 kHz mono stream is rejected without those flags). GUIDs are defined locally (MinGW does not export those symbols). If no virtual cable is found, output is silently absent — other features are unaffected.
- **Linux**: the build environment has no static libpulse, so `libpulse-simple.so.0` is loaded at runtime via `dlopen` (`pa_simple_*`), with zero compile-time dependency. A null sink is created with `pactl load-module module-null-sink` first, then PCM is written into it.

### Windows driver auto-install (`lopperelay-desktop/src/mic_driver_win.cpp`)

The driver pack lives in `lopperelay-desktop/driver/`; `install.cfg`'s `include` lands it as a `driver/` folder beside the exe. Only the 64-bit INFs (`vbMmeCable64_*.inf`) are touched: one string in `[Strings]`, `VBCABLE.INPUTNAME` (`CABLE Output` → `LoppeRelay Output`, the recording endpoint's display name; `CABLE Input` is unchanged). The x64 `.cat` catalogs only the `.sys` (no INF hash), so this edit does not affect driver signature validation; `.sys`/`.cat`/the setup executable are untouched. The 32-bit INFs are left alone (their `.cat` includes the INF hash, so editing would break the signature). **Elevation**: in `selfx::RunApp`, when the role is installer and the process is not elevated, the installer relaunches itself via `ShellExecuteEx(runas)` (a single UAC prompt at startup); extraction and the post-install step then run under the administrator token. **Installer UI**: `lopperelay_installer/wizard_lui.h` supplies a fully custom wizard via `ProductHooks::wizardLui` (brand colors + cards); the progress page has two bars — overall install progress (extraction 80% + configuration/integration 8% + finishing 11%) and a dedicated "Virtual microphone driver" sub-progress. **At install time**: `lopperelay_installer/main.cpp` uses `ProductHooks::postInstall` to call in-process `driver_post.h::InstallBundledMicDriver`: it first enumerates `CABLE Input` (skip if present), then launches the bundled `driver/VBCABLE_Setup_x64.exe -i -h` directly (already elevated, no `runas`), reporting driver progress (0→94% by elapsed time and driver-file/service registration, 100% after it exits) back to the wizard; on success `3010` (reboot required) is returned so the finish page shows the "Restart now" check box and reboots on Finish — no command-line hook. **Fallback**: after the single-instance check and before window creation, `main.cpp` still calls `EnsureInstalled` to retry (in case setup was skipped or cancelled); `LoppeRelay.exe --install-mic-driver` remains as a manual force-reinstall entry. A cancelled UAC or a completed install writes `HKCU\Software\LoppeRelay\VbCableSkipped=1`, so later launches don't prompt; `--install-mic-driver` ignores that flag and forces a reinstall. The elevated installer itself raises no further UAC prompts; if system policy still shows a publisher trust prompt for the driver (VB-Audio notes this is a system dialog), Windows shows it and scripts cannot bypass it. A reboot is required to register the audio endpoint.

**VB-CABLE is VB-Audio donationware.** Its license (`vb-audio.com/Services/licensing.htm`) permits bundling the base edition AS IS and embedding it in an installer for silent deployment, provided the docs credit the source `www.vb-cable.com` and its donationware status, and organizations buy licenses for bulk deployment. **A+B / C+D editions may not be bundled** — only the base edition is included. The driver's own `driver/readme.txt` is left unmodified with its source and donation notice.

## Permissions & power

- Android requests `RECORD_AUDIO`, prompted on first use; denying it prevents capture.
- The foreground service declares `dataSync|microphone` (required on Android 14+) so the capture thread is not frozen while the screen is locked.
- Turning the switch off calls `AudioRecord.release()`, truly releasing the microphone hardware — no power used.
- With no online devices, a broadcast returns 0 and frames are silently dropped, while capture continues (the user left the switch on); only turning the switch off stops it.

## Self-test

`--selftest` includes three audio tests: μ-law round trip, codec of the three microphone messages, and an end-to-end push over an in-memory pipe (fake capture → encode → broadcast → decode → fake output, verifying enough PCM arrives).
