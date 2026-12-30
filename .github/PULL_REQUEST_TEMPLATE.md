## Summary
<!-- Describe what this PR changes and why. -->

## Related Issue
<!-- Closes #123 -->

## Checklist
- [ ] Built and verified Linux PC target (`cmake --build build` / `./packaging/build_deb.sh` if `pc/` changed)
- [ ] Built and verified Android target (`./gradlew assembleDebug` if `android/` changed)
- [ ] Checked [`common/protocol.hpp`](common/protocol.hpp) and [`PROTOCOL.md`](PROTOCOL.md) remain in lockstep (if wire format touched)
- [ ] Added a concise bullet under `## [Unreleased]` in [`CHANGELOG.md`](CHANGELOG.md) (for user-visible changes)
- [ ] Did **not** commit build outputs, keystores, or unintended version bumps (see [`AGENTS.md`](AGENTS.md))
