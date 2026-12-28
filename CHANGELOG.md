# Changelog

All notable changes to **Driftless** are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).
Release versioning rules for contributors and AI agents are defined in [`AGENTS.md`](AGENTS.md).

## [Unreleased]

## [1.0.0] - 2026-12-28

### Added
- **PC Sender (`pc/`):**
  - C++20 daemon (`driftless-pc`) capturing Ubuntu/Debian PipeWire/PulseAudio audio via a dedicated virtual sink (or `--no-virtual-sink` monitor tap).
  - Adaptive Opus encoder (`192 → 128 → 96 → 64 kbps`, 10 ms stereo 48 kHz frames) with In-Band FEC and UDP sender capped at 1,230-byte datagrams for Tailscale/IPv6 1,280-byte MTU compatibility.
  - GTK3 system tray companion (`tray_ui.py` / `driftless-tray`) with live connection notifications, virtual sink toggle, and `driftless://` QR pairing window.
  - Debian `.deb` packaging script (`pc/packaging/build_deb.sh`), desktop entry, SVG icon, and `systemd` user service (`driftless-pc.service`).
- **Android Receiver (`android/`):**
  - Kotlin + Jetpack Compose Material 3 app (`com.driftless.audio`, `minSdk 26`, `targetSdk 35`, `versionCode 1`).
  - NDK C++20 low-latency playback engine using Google Oboe (`AAudio`) and Xiph Opus (`v1.5.2`) with Packet Loss Concealment (PLC) and Drop-Over-Delay ring buffer (`10–30 ms` target ceiling).
  - Foreground playback service (`AudioBridgeService`), Wi-Fi/wake locks, offline ZXing QR scanner, LAN UDP auto-discovery (`48501`), and onboarding permissions/battery checklist.
- **Protocol & Documentation:**
  - Binary UDP Wire Protocol v1 specification (`PROTOCOL.md`).
  - MIT License (`LICENSE`, Copyright © 2026 Avik Goon), Usage Policy (`USAGE_POLICY.md`), SEO-friendly `README.md`, and `AGENTS.md`.

[Unreleased]: https://github.com/avik-goon/driftless/compare/v1.0.0...HEAD
[1.0.0]: https://github.com/avik-goon/driftless/releases/tag/v1.0.0
