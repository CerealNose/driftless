# AGENTS.md — AI Agent Instructions & Release Maintenance Policy

This file governs **all AI coding agents** (Claude, Gemini, Codex, Copilot, Cursor, and automated contributors) operating on the **Driftless** repository (`https://github.com/avik-goon/driftless`, authored by **Avik Goon**).

---

## 1. Mandatory Release & Version Maintenance Policy

Every AI agent **must** maintain release versions strictly, consistently, and atomically across the entire repository. Never bump a version in only one platform or leave tags, packages, and changelogs out of sync.

### 1.1 Versioning Standard
- Driftless follows **Semantic Versioning (`MAJOR.MINOR.PATCH`)**:
  - **`MAJOR`**: Breaking wire-protocol changes (`PROTOCOL.md` / `kProtocolVersion`), incompatible `driftless://` URI changes, or breaking CLI/service behavior.
  - **`MINOR`**: Backward-compatible new features (new CLI flags, UI features, packaging improvements, adaptive codec/jitter enhancements).
  - **`PATCH`**: Bug fixes, latency/stability fixes, build/packaging fixes, and documentation updates.
- Git tags **must** use the annotated `vX.Y.Z` format (for example, `v1.0.0`).
- **Never** rewrite, force-push, or reuse an already-published `vX.Y.Z` tag. Always issue a new patch release (`vX.Y.(Z+1)`).

### 1.2 Synchronized Version Sources (Update Together)
When preparing any release `X.Y.Z`, update **all** of these locations in the same release commit:

1. **Linux `.deb` Packaging** — `pc/packaging/build_deb.sh`
   - Update `VERSION="X.Y.Z"`.
2. **Android App Version** — `android/app/build.gradle.kts`
   - Update `versionName = "X.Y.Z"`.
   - **Strictly increment `versionCode` by `+1`** (integer, monotonically increasing for every Android build/release so upgrades install cleanly over prior APKs).
3. **Changelog** — `CHANGELOG.md`
   - Move items from `## [Unreleased]` into `## [X.Y.Z] - YYYY-MM-DD`.
   - Group entries under `Added`, `Changed`, `Fixed`, `Removed`, or `Security`.
   - Update the bottom comparison links (`[Unreleased]` and `[X.Y.Z]`) for `https://github.com/avik-goon/driftless`.
4. **Documentation** — `README.md`
   - Update any versioned artifact examples (such as `driftless-pc_X.Y.Z_amd64.deb`) if referenced directly.

### 1.3 Wire Protocol Lockstep Rule
- `pc/include/protocol.hpp`, `android/app/src/main/cpp/protocol.hpp`, and `PROTOCOL.md` **must remain in strict lockstep** for:
  - `kProtocolMagic` (`0x4C44`), `kProtocolVersion`, ports (`48500`, `48501`), and `kMaxPayloadBytes` (`1200`).
  - Packed struct layouts and `static_assert` sizes (`AudioPacketHeader`, `TelemetryPacket`, `DiscoveryBeacon`).
- Any wire-breaking change requires incrementing `kProtocolVersion`, updating `PROTOCOL.md`, and performing a `MAJOR` release bump.

---

## 2. Pre-Release Verification & Publishing Workflow

Before committing or tagging a release `vX.Y.Z`, AI agents **must**:

1. **Verify Version Parity:** Confirm `pc/packaging/build_deb.sh` (`VERSION`), `android/app/build.gradle.kts` (`versionName` & incremented `versionCode`), and `CHANGELOG.md` all match `X.Y.Z`.
2. **Verify PC Build & `.deb` Package:**
   ```bash
   cd pc
   ./packaging/build_deb.sh
   ```
   Confirm `pc/dist/driftless-pc_X.Y.Z_amd64.deb` builds cleanly without errors.
3. **Verify Android Build:**
   ```bash
   cd android
   ./gradlew assembleDebug
   ./gradlew assembleRelease   # when release keystore is available
   ```
4. **Audit Working Tree & Secrets:**
   - Run `git status` and ensure **no** ignored artifacts or secrets are staged or tracked:
     - Never commit `android/keystore/`, `*.jks`, `android/local.properties`, `pc/build/`, `pc/dist/`, `android/**/build/`, `*.apk`, or `*.deb`.
5. **Commit, Tag, and Publish GitHub Release:**
   ```bash
   git add -A
   git commit -m "chore(release): vX.Y.Z"
   git tag -a vX.Y.Z -m "Release vX.Y.Z"
   git push origin main
   git push origin vX.Y.Z
   ```
   - Publish the GitHub Release and attach compiled binaries (`driftless-pc_X.Y.Z_amd64.deb` and `driftless-android-X.Y.Z.apk`) as **Release Assets** (never committed to git history):
     ```bash
     gh release create vX.Y.Z \
       pc/dist/driftless-pc_X.Y.Z_amd64.deb \
       android/app/build/outputs/apk/release/app-release.apk#driftless-android-X.Y.Z.apk \
       --title "Driftless vX.Y.Z" \
       --notes-file <extracted_changelog_section>
     ```

---

## 3. Non-Release Work & General Agent Rules

- **Track Ongoing Changes in `CHANGELOG.md`:** Whenever completing a user-visible feature, bug fix, or protocol update before a release is cut, add a concise bullet under `## [Unreleased]` in `CHANGELOG.md`.
- **Do Not Unintentionally Bump Versions:** Only bump release versions when preparing a release or when explicitly asked by the maintainer, and always follow Section 1.2 completely when doing so.
- **Respect License & Usage Policy:** Keep `LICENSE` (MIT, `Copyright (c) 2026 Avik Goon`) unmodified and keep operational guidelines aligned with `USAGE_POLICY.md`.
- **Keep Docs Grounded in Code:** Never document unimplemented CLI flags, ports, or features in `README.md`, `PROTOCOL.md`, or `CHANGELOG.md`. Always verify flags against `pc/src/main.cpp` and versions against `pc/packaging/build_deb.sh` and `android/app/build.gradle.kts`.
