---
name: syncthia-version
description: Update or check Syncthia’s X.Y.Z version across VERSION, CMake, the Audacity manifest, history, installers and release tags.
---

Read [versioning](../../../docs/versioning.md). Run `python3 -B scripts/version.py check` to report the current version. For checks against an existing tag add `--tag "$tag"`.

For an agreed bump edit [VERSION](../../../VERSION), prepend an accurate entry to [HISTORY.md](../../../HISTORY.md) and run `python3 -B scripts/version.py sync`. Check the exact diff and run `python3 -B scripts/check-harness.py`. Reconfigure, build and verify the stage before packaging. Never invent a release date, change a published tag or publish as part of a version edit.
