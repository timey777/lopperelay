# Transport & Clipboard

> [中文](TRANSPORT.md) | English

## File transfer (`transport/`)

**One session = one read thread + one write thread** (`transport::Worker`). N devices = N write threads sending at once —
that is the "multi-threaded sending": a slow device does not block a fast one. **Multiple files on the same session are still serialized** —
a TCP connection has a single write direction, and forcing parallelism would scramble frames (the peer unpacks by frame boundaries; mixing them ruins everything).

```
Sender (write thread)                    Receiver (read thread)
  ── O offer {id,name,size} ────────────▶  create .<id>.part
  ── D data block #0 (64 KiB) ──────────▶  append; offset must be strictly contiguous, else abort
  ── D data block #1 … ─────────────────▶
  ── E end {sha256} ────────────────────▶  verify → flush → rename to final name
  ◀────────────────────────── A ack {ok|error}
```

- On the wire: binary frames of `[1-byte type][payload]`: `O` offer / `D` data / `E` end / `A` ack / `X` abort / `C` clipboard
- **A session may have only one reader**: frames are ordered, and acks are interleaved with file data on the same stream.
  So "waiting for an ack" cannot read on its own — the read thread collects acks into an `acks` table, and the write thread waits on that table with `ackCv.wait_for` (30 s cap)
- **Atomic writes**: write `.{id}.part` first, `rename` only after verification. A mid-transfer disconnect leaves just a `.part`,
  never something that "looks complete but is half a file"
- **Inbox directory**: default `~/Downloads/LoppeRelay` (or `~/LoppeRelay` if no Downloads); `--inbox=` overrides
  - Android uses the app-specific external directory `Android/data/com.example.lopperelay_android/files/LoppeRelay`
    (falls back to internal `files/LoppeRelay` if external is unavailable). Retrieve with a file manager or
    `adb pull /sdcard/Android/data/com.example.lopperelay_android/files/LoppeRelay/`
- **Offline queueing**: while no session exists, jobs are `Queued`; `PeerLink::SetOnSession` starts a Worker automatically when a session opens
- **Progress**: the UI takes a snapshot every 120 ms (`jobs()`), no per-block notification.
  The progress bar is ten small cells rather than one stretching bar: the engine's `width` is reliable only at 100%,
  so each of the ten cells has a fixed width and the filled count is the percentage

## Clipboard sync (`ClipboardSync`)

**Polling, not a hook**: every 400 ms it checks `GetClipboardSequenceNumber()` and reads the content only if it changed
(a hook needs a window handle and a `WM_CLIPBOARDUPDATE` message loop — not worth changing the window procedure for one feature).

- Writing remote content back to the local clipboard changes the sequence number again — **loop prevention uses two conditions, `suppressSeq_ + lastApplied_`**:
  skip the one sequence number we just wrote ourselves, and do not send back content identical to the peer's
- At most 40 history entries, with repeat content moved to the front; an `http(s)://` prefix classifies as "link", everything else as "text"
- The footer toggle calls `SetEnabled(false)` to stop sync only (no broadcast, no receive); local history and "Copy" still work

## Transfer self-test

The transfer self-test runs one full round trip in memory (two `TransferService`s + a `MemoryChannel` session pair), covering:
frame codec round trip, filename sanitization, **a digest mismatch must be rejected and must not produce a final name**, **a non-contiguous offset must abort**,
clipboard type classification, and end-to-end equality of a 300 KiB + 7 byte payload with no `.part` residue.

```
build/Debug/LoppeRelay.exe --selftest
```

## Transfer a file from the CLI

Auto-sent once the first device authenticates:

```
build/Debug/LoppeRelay.exe --name=Alice --port=47811 --inbox=D:/inboxA
build/Debug/LoppeRelay.exe --name=Bob --port=47812 --inbox=D:/inboxB --send=D:/big.bin
```
