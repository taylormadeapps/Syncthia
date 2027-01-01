---
name: syncthia-build
description: Build or refresh Syncthia for Apple silicon, Windows x64 or Windows ARM64 and verify staged output for Audacity 4.0.2.
---

Use [BUILD.md](../../../BUILD.md) from the checkout root. Inspect the existing build and check disk space. Use the exact Qt SDK and a clean, owned stage. Do not install into a live Audacity profile.

1. Run `python3 -B scripts/check-harness.py`. Configure the documented Ninja target. For C++ work confirm the selected compile database resolves the affected declarations before editing.
2. Build and stage the extension. Run `python3 -B scripts/version.py check --payload "$stage/Syncthia"`. On Mac confirm arm64 and host framework references. On Windows confirm an unsigned DLL with the intended machine type (8664 for x64, AA64 for ARM64), Qt plug-in exports and no bundled Qt runtime. Match the stage digest to the tested library.
3. Run the focused [functional tests](../../../docs/functional-tests.md). Report the build and stage paths, version, tested binary digest and actual coverage. Keep the requested output. Clean up temporary copies.

Match the DLL to the Audacity process. Windows 11 on Arm can run native ARM64 Audacity or emulated x64 Audacity. Verify that Configure shows the MIDI output and Clock delay controls. Record the host architecture. Keep simulated sends, actual host transport and hardware timing results separate.
