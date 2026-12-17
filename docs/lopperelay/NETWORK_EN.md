# Discovery & Handshake

> [中文](NETWORK.md) | English

## LAN discovery (`LanPeerSource`)

One UDP multicast endpoint per machine (default `239.255.42.99:47811`), broadcasting its beacon every 40 seconds (±20% jitter):

```
RLY1\t<tag>\t<id>\t<platform>\t<tcpPort>\t<name>
```

- **tag** is derived from the password (`PBKDF2(pwd, "lopperelay-tag-v1")`, first 10 chars) and is used only to find peers — it carries no password information; `id` is a digest of `tag + device name` and stays stable across restarts.
- A received packet is compared by tag first: **a mismatch is dropped immediately** (not recorded, not answered, not shown) — that one line is what makes "different passwords cannot see each other".
- No beacon for 120 seconds → offline: the card grayes out but stays in the list (offline queueing is by design, not a disappearing device).
- **A multicast "ping" is answered with a unicast beacon** (`RLYR`, at most once per source every 5 seconds). This is the fast path to "make the other side see me immediately": the peer's downlink multicast may never arrive (phone WiFi IGMP snooping drops multicast frames), leaving it waiting for its own subnet scan (up to 10 seconds). So this **must not** gain preconditions like "only answer new devices" — misjudging whether a peer "was already online" produces one-way visibility: one sees the other, the other never sees it.
- Where multicast fails (different subnets / AP isolation / VM NAT), unicast ping covers it: known addresses are pinged every 10 seconds, and the subnet is scanned once every 10 seconds (253 addresses in batches of 64 to smooth the spike). **So worst case discovery is about 10 seconds**.
- Packets arrive on a background thread and **never touch the registry**: changes are posted back to the UI thread with `UiDispatcher::post` before the list is modified (engine rule: controls are not thread-safe).
- **Android must hold `WifiManager.MulticastLock`** (`LoppeRelayKeepService`, put in a service so it survives swiping the UI away): a Manifest permission is not enough — the WiFi chip filters multicast frames, and without the lock the phone only broadcasts itself and never sees others. It must also be on the same LAN as the PC (emulator NAT / cellular / AP isolation all fail).
- If Android cannot enumerate interfaces (SELinux blocking ioctl, half-initialized IPv6-only state), discovery falls back to treating the default-route exit address as a /24 interface: no multicast group, but subnet scanning still works — otherwise the phone would be "seen but never seeing anyone".

One machine is enough to verify: run two processes; same password sees and authenticates each other, different passwords are mutually invisible and never handshake.
**Same-machine tests must use different `--port` values**: the windowed process is single-instance (only one per discovery port, otherwise two instances fight over the same `device.cfg` and UDP/TCP ports, and the peer sees two devices with the same identity taking over repeatedly).

## Handshake & encrypted session (`link/`)

Each machine opens a TCP port to accept connections (system-assigned, not hard-coded, so multiple instances on one host do not collide); discovery writes it into the beacon, so "seeing" someone means you can connect directly.

```
RLY1\t<tag>\t<id>\t<platform>\t<tcpPort>\t<name>
```

Four handshake steps (`link/handshake.cpp`):

```
Dialer                                     Listener
  ── HELLO card + nonceA ────────────────▶  compare tag, silently hang up if wrong
  ◀───────────────── CHAL nonceB ─────────
  ── PROOF HMAC(authKey,"dialer",…,card) ─▶  verify, silently hang up if it fails
  ◀──── OK HMAC(authKey,"listener",…,card) ─
```

- **The password and authKey never go on the wire** — only nonces and HMACs; packet capture yields nothing.
- Failed verification **always closes without a reply**: replying "wrong password" gives an attacker an online password-guessing probe.
- **Both directions are verified**: verifying only the dialer lets a man-in-the-middle impersonate the listener and receive files.
- Session key `HKDF(authKey, salt = nonceA||nonceB) → 128 bytes`, 64 per direction (32 encryption + 32 authentication).
- Each frame carries a monotonic sequence number, used both as the ChaCha20 nonce and inside the MAC — replay, reordering, or a single-byte change are all dropped.

On "why not XChaCha20-Poly1305": Poly1305's 26-bit limb multiplication is easy to get subtly wrong, while ChaCha20 + HMAC-SHA256 (encrypt-then-MAC) is an equally respected construction with half the code and a smaller error surface. `ISeal` is an interface and can be swapped at any time.

## Same-machine verification

```
build/Debug/LoppeRelay.exe --name=笔记本 --port=47811
build/Debug/LoppeRelay.exe --name=我的手机 --port=47812   # both logs show "[link] authenticated …"
build/Debug/LoppeRelay.exe --name=陌生人 --port=47813 --password=another-password-xyz   # cannot see the first two
```

**Same-machine tests must use different `--port` values**: the windowed process is single-instance.
