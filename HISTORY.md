# Syncthia history

## 0.1.0 — Unreleased

- Added a MIDI Clock service for Audacity 4.0.2 on Apple silicon. It follows the project tempo at 24 pulses per quarter note, including during overdubs.
- Added Start, Continue, Stop and Song Position Pointer, a saved MIDI output and a 0–250 ms delay control.
- Tested playback and eight-input overdubbing on a virtual Mac rig. One cold overdub started 120 ms late. Revised playhead handling and thread scheduling have passed automated tests. Hardware timing remains unverified.
- Added agent-guided tests and installer tooling for GitHub Releases.
- Added an unsigned Windows x64 build for Audacity 4.0.2, a WinMM output and a high-resolution clock worker. Verified installation, reinstall, removal and the transport display on Windows 11 on Arm with x64 emulation. The Windows MIDI send tests used a simulated device.
