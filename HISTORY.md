# Syncthia history

## 0.1.1 — 2027-01-01

- Added an unsigned installer for native ARM64 Audacity 4.0.2 on Windows. This fixes the blank **Configure** window caused by the x64 extension.
- Both Windows installers name the Audacity architecture they require. Packaging checks the DLL against the filename.
- Updated the setup guide and [timing results](docs/timing.md). The Mac and x64 clock code is unchanged.

## 0.1.0 — 2027-01-01

First release for Audacity 4.0.2 on Apple silicon and Windows x64.

- MIDI Clock runs at 24 pulses per quarter note and follows the project tempo during playback and overdubs.
- Syncthia sends Start, Continue, Stop and Song Position Pointer. It remembers the MIDI output and clock delay (0–250 ms).
- Includes automated tests, agent skills and GitHub release tooling.
