# Security Policy

## Supported Versions

Security fixes are released on the latest `1.2.x` version on `main`:

| Version | Supported |
| :--- | :--- |
| `1.2.x` | Yes |
| `< 1.2.0` | Upgrade to latest release |

---

## Security Model & Network Expectations

Driftless is a **peer-to-peer UDP audio bridge** (`48500`/`48501`) built for ultra-low latency:

- **Trusted LAN vs. Untrusted Wi-Fi:** Raw UDP audio datagrams are authenticated by a 64-bit `session_token` (`~/.config/driftless/token`, `0600`) rather than application-layer TLS/DTLS. On untrusted, shared, or public networks, route traffic over **Tailscale** (`100.x.y.z`) so WireGuard encrypts all audio and control packets end-to-end.
- **Discovery Privacy:** Use `--private` (or **Private Mode** in `driftless-tray`) to omit your session token from UDP broadcast beacons on port `48501`, and use `--rotate-token` if a QR code or `driftless://` URI is accidentally exposed.
- **Operational Guidelines:** See [`USAGE_POLICY.md`](USAGE_POLICY.md) for acceptable-use and firewall recommendations.

---

## Reporting a Vulnerability

Please **do not** open a public GitHub issue for security vulnerabilities (such as remote crashes in binary packet parsing, token leaks, or privilege issues).

Instead:
1. Open a private **Security Advisory** under the **Security** tab on [GitHub (`avik-goon/driftless`)](https://github.com/avik-goon/driftless/security/advisories/new), **or**
2. Contact the maintainer (**Avik Goon**) directly with:
   - Affected component (`pc/`, `android/`, or `common/protocol.hpp`) and version
   - Minimal reproduction steps or malformed packet sample
   - Expected vs. observed behavior

We aim to acknowledge reports promptly and coordinate a patch release (`vX.Y.(Z+1)`) before public disclosure.
