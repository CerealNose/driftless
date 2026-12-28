# Driftless Usage Policy & Responsible Use Guidelines

**Author:** Avik Goon  
**Effective Date:** December 28, 2026  
**Applies To:** Driftless PC Daemon (`driftless-pc`), System Tray Companion (`driftless-tray`), Android App (`com.driftless.audio`), and the Driftless Wire Protocol (`PROTOCOL.md`).

---

## 1. Relationship to the Open Source License

Driftless is open-source software licensed under the [MIT License](LICENSE).

This Usage Policy is an **informational and community responsibility standard** — it does **not** add legal restrictions to, modify, or supersede the permissions granted by the MIT License. Instead, it documents intended usage, network safety expectations, privacy guarantees, third-party attributions, and branding guidelines for users, contributors, and maintainers.

---

## 2. Intended & Permitted Use Cases

Driftless is designed for personal, educational, accessibility, and local-network audio routing workflows, including:

- **Personal Wireless Audio Bridging:** Streaming audio from your Ubuntu or Debian Linux desktop/laptop over local Wi-Fi or a private Tailscale mesh network to an Android phone connected to Bluetooth or BLE headphones/hearing devices.
- **Accessibility & Assistive Listening:** Routing desktop media, speech, or system notifications to personal mobile audio hardware with predictable sub-25 ms buffering.
- **Local Development, Testing & Benchmarking:** Inspecting, extending, or self-hosting the C++20/Kotlin audio pipeline and binary UDP protocol (`PROTOCOL.md`) on hardware and networks you own or are authorized to administer.
- **Commercial or Redistribution Use (under MIT):** Embedding, packaging, or distributing modified or unmodified builds in accordance with the [MIT License](LICENSE) and Section 6 (Branding & Attribution) below.

---

## 3. Prohibited Misuse & Responsible Networking

When operating Driftless on any host or network, users are expected **not** to use the software for harmful, unauthorized, or unlawful activity, including:

1. **Unauthorized Audio Interception or Surveillance:** Capturing, transmitting, or recording audio from shared or multi-user systems without the explicit consent of all affected users and system owners.
2. **Network Disruption or UDP Abuse:** Using UDP ports `48500` (stream/control) or `48501` (LAN discovery broadcast), `--target` spoofing, or malformed datagrams to flood, probe, or disrupt third-party networks or devices you do not control.
3. **Bypassing Access Controls:** Sharing or reusing `driftless://` pairing URIs or 64-bit session tokens to access another user's audio stream without permission.
4. **Copyright or Policy Violations:** Redistributing copyrighted streams publicly or operating high-volume UDP broadcast traffic on managed enterprise, campus, or public networks where local IT policies prohibit it.

---

## 4. Network, Security & Pairing Best Practices

Because Driftless prioritizes **ultra-low latency over UDP**, audio payloads are transmitted without application-layer TLS/DTLS encryption. Follow these practices to keep your streams private:

- **Use Tailscale Outside Trusted Home LANs:** On public, hotel, cafe, or shared Wi-Fi, route traffic over your private **Tailscale** (`100.x.y.z`) interface so WireGuard encrypts all UDP packets end-to-end.
- **Protect Session Tokens & QR Codes:** The `driftless://` QR URI embeds your 64-bit `session_token`, LAN IP, and Tailscale IP. Treat pairing QR screenshots and CLI `--token` values like temporary credentials—do not post them publicly.
- **Scope Firewall Rules:** Only allow inbound/outbound UDP on ports `48500` and `48501` on trusted LAN interfaces or your `tailscale0` interface.
- **Monitor Active Virtual Sinks:** When finished streaming, stop `driftless-pc` or toggle the bridge off in `driftless-tray` so your default PipeWire/PulseAudio sink returns cleanly to your local speakers.

---

## 5. Privacy & Zero-Telemetry Guarantee

Driftless is **100% local and peer-to-peer**:

- **No Cloud Servers:** Audio never passes through external relays or third-party servers.
- **No Analytics or Tracking:** Neither the Linux daemon, GTK system tray, nor Android app collects usage analytics, crash telemetry, or advertising identifiers.
- **No Google Play Services Dependency:** QR pairing on Android uses an offline embedded scanner (`zxing-android-embedded`).
- **Reverse Telemetry Is Strictly Local:** Control packets (`msg_type` `0x02` in `PROTOCOL.md`) only exchange packet-loss, jitter, ring-buffer occupancy, and timestamp echoes directly between your Android receiver and your PC sender to adapt Opus bitrate and Drop-Over-Delay recovery.

---

## 6. Trademarks, Forks & Attribution

- **Author Credit:** Retain the copyright notice (`Copyright (c) 2026 Avik Goon`) and a copy of [LICENSE](LICENSE) in all distributions and substantial portions of the software.
- **Forks & Modified Releases:** If you distribute a modified version or custom `.deb` / `.apk` build, clearly indicate that it is a fork or unofficial build and do not imply endorsement by **Avik Goon** or the upstream Driftless project.
- **Signing Keys:** Official Android release builds must be signed with your own private keystore rather than reusing shared development/local release signing defaults.

---

## 7. Third-Party Components & Licenses

Driftless incorporates or links against open-source libraries, each governed by its own license:

| Component | Usage in Driftless | License |
| :--- | :--- | :--- |
| **Xiph Opus (`libopus` v1.5.2)** | 10 ms Opus encoding/decoding, In-Band FEC, and PLC | BSD-3-Clause |
| **Google Oboe (`1.9.3`)** | Android C++20 AAudio low-latency playback engine | Apache License 2.0 |
| **PipeWire / PulseAudio (`libpulse`)** | Linux virtual sink creation and PCM audio capture | MIT / LGPL-2.1+ |
| **Jetpack Compose & AndroidX** | Android Material 3 UI, lifecycle, and Foreground Service | Apache License 2.0 |
| **ZXing Android Embedded (`4.3.0`)** | Offline `driftless://` QR code pairing scanner | Apache License 2.0 |
| **GTK3, PyGObject & python3-qrcode** | Ubuntu/Debian system tray UI and QR code generator | LGPL-2.1+ / BSD / MIT |

---

## 8. Disclaimer & Reporting Issues

Driftless is provided **"AS IS"**, without warranty of any kind, as detailed in the [MIT License](LICENSE). Audio latency, Bluetooth codec delay, and packet stability depend on your local Wi-Fi hardware, Tailscale route, Android OEM battery policies, and Bluetooth headphone stack.

If you discover a security bug, protocol edge case, or unsafe behavior, please report it responsibly via [GitHub Issues](https://github.com/avik-goon/driftless/issues) or directly to the maintainer (**Avik Goon**) with reproduction steps before public disclosure.
