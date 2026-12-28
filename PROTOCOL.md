# Driftless Wire Protocol v1 (`PROTOCOL.md`)

**Driftless** uses a zero-allocation binary UDP protocol designed for sub-25 ms LAN / Tailscale audio transport with a strict **Drop-Over-Delay** policy.

---

## 1. Transport Ports

| Port | Protocol | Purpose |
| :--- | :--- | :--- |
| `48500` | UDP | Primary audio datagrams (PC -> Android) & reverse control/telemetry (Android -> PC) |
| `48501` | UDP | LAN auto-discovery broadcast/multicast beacon (`_driftless._udp` fallback) |

---

## 2. Binary Encoding

- All multi-byte integers are **Little-Endian** (native on x86_64 and ARM64).
- Maximum UDP payload size is capped at **1,230 bytes** so every datagram fits inside a standard 1,280-byte Tailscale/IPv6 MTU without fragmentation.

---

## 3. Packet Types

### 3.1 Audio Data Packet (PC <-> Android, Port `48500`)

Header size: **26 bytes** (`#pragma pack(push, 1)`).

| Offset | Type | Name | Description |
| :--- | :--- | :--- | :--- |
| `0` | `uint16_t` | `magic` | `0x4C44` (`'D'`, `'L'` in memory) |
| `2` | `uint8_t` | `version_flags` | Low nibble (`0x0F`): version (`1`). Flags: `0x10` Opus, `0x20` In-Band FEC enabled, `0x40` Discontinuity/Reset, `0x80` Mic Uplink (Android -> PC) |
| `3` | `uint8_t` | `audio_profile` | `0x01` = 48 kHz, 2 channels (Stereo), 10 ms; `0x02` = 48 kHz, 1 channel (Mono), 10 ms (phone mic uplink) |
| `4` | `uint32_t` | `seq_num` | Monotonic frame sequence number (detects loss & reordering) |
| `8` | `uint64_t` | `tx_timestamp_us` | Sender monotonic clock in microseconds |
| `16` | `uint16_t` | `payload_len` | Payload size in bytes (`<= 1200`) |
| `18` | `uint64_t` | `session_token` | 64-bit random session token (rejects stray traffic) |
| `26` | `uint8_t[]` | `payload` | Opus frame (48 kHz stereo for PC -> Android; 48 kHz mono VOIP for Android mic -> PC) |

---

### 3.2 Control & Reverse Telemetry Packet (Android <-> PC, Port `48500`)

Fixed size: **40 bytes**.

| Offset | Type | Name | Description |
| :--- | :--- | :--- | :--- |
| `0` | `uint16_t` | `magic` | `0x4C44` (`'D'`, `'L'`) |
| `2` | `uint8_t` | `msg_type` | `0x01` HELLO/KEEPALIVE, `0x02` TELEMETRY, `0x03` GOODBYE, `0x04` SERVER_ACK |
| `3` | `uint8_t` | `target_buffer_ms` | Lower 6 bits (`0x3F`): requested jitter buffer ceiling (`10`..`30` ms). Bit 7 (`0x80`): `POOR_SIGNAL` flag |
| `4` | `uint32_t` | `last_seq_num` | Highest audio `seq_num` received |
| `8` | `uint64_t` | `echo_tx_timestamp_us` | Echoed sender `tx_timestamp_us` for exact RTT computation |
| `16` | `uint64_t` | `client_timestamp_us` | Receiver local timestamp in microseconds |
| `24` | `uint64_t` | `session_token` | Pairing session token |
| `32` | `uint16_t` | `loss_permille` | Observed packet loss over last 1s window (`0`..`1000`, e.g., `25` = 2.5%) |
| `34` | `uint16_t` | `jitter_us_div10` | Inter-arrival jitter in units of 10 us (0..655 ms) |
| `36` | `uint16_t` | `buffer_fill_ms` | Current receiver ring-buffer occupancy in ms |
| `38` | `uint16_t` | `late_drops` | Packets dropped due to exceeding hard latency cap (since last report) |

---

### 3.3 LAN Discovery Beacon (PC -> `255.255.255.255:48501`, every 2s)

Fixed size: **78 bytes** (`0x4C44` magic + `0x10` type + `uint16_t stream_port` + `uint64_t session_token` + `char hostname[32]` + `char tailscale_ip[32]`).
Note: `session_token` is omitted (set to `0`) in unauthenticated broadcast beacons if `--private` is enabled, or included when pairing on trusted home LANs; QR code always carries the full `driftless://` URI (`driftless://<ip>:<port>?ts=<tailscale_ip>&token=<hex>&name=<host>`). Non-zero `session_token` is strictly required for audio and control packets.

---

## 4. Adaptive Bitrate & Drop-Over-Delay Rules

1. **Good Link (`loss < 0.5%`, `jitter < 5 ms`):** Opus **192 kbps**, In-Band FEC OFF.
2. **Moderate Congestion (`loss 0.5%..2.5%` or `jitter 5..12 ms`):** Step down Opus to **128 -> 96 kbps** and enable **In-Band FEC** (`OPUS_SET_INBAND_FEC(1)`). Frame duration remains **10 ms** (zero added lag).
3. **Poor Link (`loss >= 2.5%`, `jitter >= 15 ms`, or repeated buffer underruns):** Drop Opus to **64 kbps** + **In-Band FEC ON**. Surface `POOR_SIGNAL` warning in UI and signal PC via `0x80` bit in `TelemetryPacket::target_buffer_ms`.
4. **Hard Latency Cap Enforcement (Receiver):**
   - If ring buffer fill exceeds `target_buffer_ms + 10 ms` (e.g., > 25 ms), **advance read pointer / discard oldest frames** immediately to snap latency back to `target_buffer_ms`.
   - If a packet arrives with `seq_num < expected_seq` (too late), **drop it immediately**.
   - If gap is `1..2` frames, invoke Opus PLC (`opus_decode(..., NULL, 0, ...)`). If gap > 30 ms, output silence cleanly and increment `underruns` + raise Poor Signal alert.
