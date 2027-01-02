# Syncthia

Press **Play** or **Record** in Audacity and your sequencer follows the
project tempo. Syncthia takes the tempo at the start of each take and sends
24 MIDI Clock pulses per quarter note throughout playback and overdubs.

We built it for a mate recording his live synth rig through a vintage
Fostex mixer. It’s free from [Ruminant Audio Works](https://www.ruminantaudioworks.com/).

## Download Syncthia 0.2.0

**We recommend Audacity 4.1 or later.** Audacity 4.0.2 is still supported.

- [Mac](https://github.com/taylormadeapps/Syncthia/releases/download/0.2.0/Syncthia-0.2.0-macOS-arm64.pkg) for Apple silicon, macOS 13 or later. Signed and notarised.
- [Windows x64](https://github.com/taylormadeapps/Syncthia/releases/download/0.2.0/Syncthia-0.2.0-Windows-x64.exe) for x64 Audacity.
- [Windows ARM64](https://github.com/taylormadeapps/Syncthia/releases/download/0.2.0/Syncthia-0.2.0-Windows-arm64.exe) for native ARM64 Audacity.

On Windows 11 on Arm, [check which Audacity you run](docs/user-guide.md#install).
Use the x64 installer if Audacity runs under x64 emulation.

Both Windows installers are unsigned. Quit Audacity before installing.

[SHA-256 checksums](https://github.com/taylormadeapps/Syncthia/releases/download/0.2.0/SHA256SUMS) · [Release notes](https://github.com/taylormadeapps/Syncthia/releases/tag/0.2.0)

## First take

1. Set your sequencer to follow external MIDI Clock and transport.
2. Open your project, set the tempo and move the playhead to zero. Keep the toolbar time display visible.
3. In **Tools → Syncthia → Configure…**, choose your **MIDI output** and click **Apply**.
4. Click **Start** to arm Syncthia, then **OK**. Press **Play** or **Record** in Audacity.

Next time you open Audacity, choose **Tools → Syncthia → Start Clock Daemon**.
Syncthia remembers the output and delay. MIDI Clock needs no channel.

If your sequencer plays consistently early, use [Clock delay](docs/timing.md).
To start partway through a song, your sequencer needs to support Song
Position Pointer and Continue.

## Guides

- [Setup and troubleshooting](docs/user-guide.md) · [Timing and test results](docs/timing.md) · [Version history](HISTORY.md)
- [Build](BUILD.md) · [Architecture](docs/architecture.md) · [Functional tests](docs/functional-tests.md)
- [Agent guide](AGENTS.md) · [Harness](docs/harness.md) · [Versioning](docs/versioning.md) · [Release procedure](docs/releases.md)

## Licence

Syncthia is an independent project. Its code is available under the
[MIT licence](LICENSE.md). Audacity, Qt and the platform libraries retain
their own licences.
