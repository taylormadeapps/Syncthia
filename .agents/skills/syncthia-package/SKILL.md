---
name: syncthia-package
description: Prepare or verify GitHub release installers for Syncthia with Apple signing on Mac and unsigned NSIS on Windows.
---

Read [delivery](../../../Constitution/delivery.md) and [the release checklist](../../../docs/releases.md). Use a clean, reviewed stage. Run `python3 -B scripts/version.py check --payload "$stage/Syncthia"` first. Select an empty output directory outside source.

- [Mac](../../../packaging/macos/README.md) uses `packaging/macos/build.sh --dry-run "$stage/Syncthia" "$out"` for rehearsal. Only with explicit signing and Apple upload authority use `--release` in its place. Never print credentials. On a notary timeout reconcile submission history first.
- [Windows](../../../packaging/windows/README.md) uses `python3 -B packaging/windows/build.py "$stage/Syncthia" "$out"` for each genuine x64 or ARM64 stage. Check the architecture in the output filename against the target Audacity process. Both native DLL and installer must remain unsigned. A missing runtime blocks packaging for that target.

Record the version, source revision, digest and verification results. Do not replace assets, tag, commit, push or create a GitHub release during packaging.
