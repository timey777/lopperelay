# Architecture & Design Conventions

> [中文](ARCHITECTURE.md) | English

## Three layers (discovery / connection / application)

Each layer only knows the interface of the layer below it; swapping an implementation leaves the layer above untouched:

```
Application (UI)
   │  talks only to LoppeRelayService (facade)
LoppeRelayService ──┬── Identity        password → tag / authKey
               ├── DeviceRegistry  device list (observer)
               ├── IPeerSource     discovery strategy: LanPeerSource / LocalPeerSource
               ├── PeerLink        session management: who to connect to, connected or not
               ├── TransferService task queue + one read/write thread pair per session
               └── ClipboardSync   polls local clipboard ↔ sessions
                        │
        ┌───────────────┴────────────────┐
   IPeerLinkSink (discovery → connection)  IByteChannel (byte stream)
        │                                 │
   LanPeerSource                   TcpChannel / MemoryChannel
                                          │
                                   SecureChannel (decorator: encryption + replay guard)
                                          │
                                     ISeal (strategy: ChaCha20+HMAC)
```

`lopperelay-core` does not depend on the loppe engine: threading, sockets, and crypto all live in the library; the UI only receives callbacks. Anyone can build it (desktop / Android / CLI / eventually ESP32).

## Design conventions

- **Identity = password**. Same password → automatic mutual discovery; different → completely invisible. There is no "add device".
- **UI does not touch business logic**: the Scene only syncs "model → controls" and must be replayable (`onControlsSynced` fires every time).
- **Device cards are generated once, in core** (`lopperelay::BuildDeviceRowsDsl`); both ends only style them.
  So **changing card structure means changing core** — editing only `.lui` has no effect; only the styles bound to class names can be changed.
  Class contract: `device / device-off / dev-icon / dev-icon-off / ic-screen / ic-phone /
  dev-main / dev-name / dev-name-t / dot / dot-off / dot-warn`.
  Desktop lays them out in a row (`.devices`); Android in a column (`.rows`).
- **The left pane is one block** (`lopperelay::BuildFilePaneDsl`): inbox group + outbox group generated and mounted in one shot.
  Class contract: `group / group-fill / group2 / ghead / glabel / gpath / rows /
  row / row-fail / ri / ri-t / ri-fail / rmain / rname / rname-t / rpct / rpct-done /
  rpct-fail / rmeta / bar / seg / seg-on / seg-fail`;
  clipboard: `clip / clip-sel / ckind / ckind-t / cbody / ctop / ctop-t / ctext`.
- **No explanatory text in the UI**. No subtitles, no "drop files here", no status bar:
  identity lives in a title-bar chip, online state in the dot to the right of each card (green / orange / gray),
  queue count in the outbox pane, paths to the right of group headers. Say each fact once.
  Before adding text, ask "can the layout say it by itself?".
- **Only three information levels, distinguished by size + gray value, not color**:
  device name 14 (heaviest) → pane title 12 bold (region) → group title 11 gray (sub-region) → metadata 10 grayer.
  **Green means only "alive"**: online dot, switches, selected row, just received. Never green for text —
  too many accents means no accent (the secondary action `Open directory` uses gray, turning green on hover).

## Engine / host boundary

The engine only handles "a press is queryable, and recovers if lost" (pointer bookkeeping + per-frame reconciliation); window decoration and hit-arbitration policy belong to the host.
