---
name: syncthia-test-installers
description: Rehearse Syncthia’s Mac package and Windows installer without signing, then guide isolated install, upgrade and uninstall tests.
---

Follow the [installer matrix](../../../docs/releases.md). Use [Mac packaging](../../../packaging/macos/README.md) and [Windows packaging](../../../packaging/windows/README.md) for tool requirements. From the repository root run the applicable inspection tests.

- `packaging/macos/test.sh "$stage/Syncthia"` uses a genuine staged library and checks the unsigned rehearsal and refusal paths.
- `python3 -B packaging/windows/test.py` uses disposable fixtures. Never distribute or install the fixtures.

For an authorised, disposable Windows profile, run [test-install.ps1](../../../packaging/windows/test-install.ps1) with absolute `-Installer` and `-Stage` paths as described in the Windows packaging guide. Verify the same DLL loads in Audacity separately.

Keep package inspection separate from an actual install. Only use a disposable profile or authorised VM for a real test with a genuine payload. Record install path, version, loaded library, settings, preservation of unrelated files, uninstall outcome and cleanup. Report missing target coverage explicitly. Do not sign, publish or modify a musician’s profile as part of rehearsal.
