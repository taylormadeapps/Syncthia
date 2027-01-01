---
name: syncthia-build
description: Build or refresh Syncthia for Apple silicon or Windows x64 and verify staged output for Audacity 4.0.2.
---

Use [BUILD.md](../../../BUILD.md) from the checkout root. Inspect the existing build and check disk space. Use the exact Qt SDK and a clean, owned stage. Do not install into a live Audacity profile.

1. Run `python3 -B scripts/check-harness.py`. Configure the documented Ninja target. For C++ work confirm the selected compile database resolves the affected declarations before editing.
2. Build and stage the extension. Run `python3 -B scripts/version.py check --payload "$stage/Syncthia"`. On Mac confirm arm64 and host framework references. On Windows confirm an unsigned x64 DLL with the Qt plug-in exports and no bundled Qt runtime. Match the stage digest to the tested library.
3. Run the focused [functional tests](../../../docs/functional-tests.md). Report the build and stage paths, version, tested binary digest and actual coverage. Keep the requested output. Clean up temporary copies.

Use x64 Audacity on Windows, including under Windows 11 Arm emulation. State the host architecture. Keep simulated sends, actual host transport and hardware timing results separate.
