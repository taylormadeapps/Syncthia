# Syncthia

**MIDI Clock for Audacity and hardware sequencers.** A free community project from [Ruminant Audio Works](https://www.ruminantaudioworks.com/).

Syncthia started with a live synth rig, a vintage mixer and a simple request.
Press Record in Audacity and have the hardware come in on the first beat.
Syncthia takes the tempo from your project and sends MIDI Clock at 24 pulses
per quarter note during playback and overdubs.

## Download Syncthia 0.1.0

Use **Audacity 4.0.2**. Quit Audacity before installing Syncthia.

| System | Installer |
| --- | --- |
| macOS 13 or later on Apple silicon | [Signed and notarised Mac package](https://github.com/taylormadeapps/Syncthia/releases/download/0.1.0/Syncthia-0.1.0-macOS-arm64.pkg) |
| Windows with x64 Audacity | [Unsigned Windows x64 installer](https://github.com/taylormadeapps/Syncthia/releases/download/0.1.0/Syncthia-0.1.0-Windows-x64.exe) |

Check the [SHA-256 checksums](https://github.com/taylormadeapps/Syncthia/releases/download/0.1.0/SHA256SUMS)
and read the [release notes](https://github.com/taylormadeapps/Syncthia/releases/tag/0.1.0).
On Windows 11 on Arm, install the x64 edition of Audacity. The Arm64
edition cannot load this DLL.

## Set up your rig

1. Connect your MIDI interface and set the hardware to follow external MIDI Clock.
2. Open a project, set its tempo and choose **Tools → Syncthia → Configure…**.
3. Select the MIDI output and click **Apply**. Click **Start** to arm the daemon and **OK** to close the window.
4. Press Play or Record in Audacity. The clock service keeps listening with the window closed.

The output carries Start, Continue, Stop and Song Position Pointer. There is no
MIDI channel to choose. If your rig plays early, you can delay MIDI by up to
250 ms in 0.1 ms steps.

**Check the first downbeat on your rig.** In a virtual eight-input overdub
test on Mac, the first start was about 120 ms late. Two later starts were around 3 ms
early. Positive delay cannot fix a late start. See [timing and limitations](docs/timing.md)
before relying on Syncthia for a take. On Windows, we verified the transport
display in Audacity and tested MIDI sends with a simulated driver. Physical
MIDI timing is unverified on both platforms.

## Documentation

| For | Read |
| --- | --- |
| Musicians | [Installation, setup and transport](docs/user-guide.md) · [Timing](docs/timing.md) |
| Developers | [Build](BUILD.md) · [Architecture](docs/architecture.md) · [Functional tests](docs/functional-tests.md) |
| Maintainers | [Agent guide](AGENTS.md) · [Harness](docs/harness.md) · [Versioning](docs/versioning.md) |
| Releases | [History](HISTORY.md) · [Installer and release checks](docs/releases.md) |

Syncthia is an independent project. If you report a timing issue, include the
Audacity version, OS, interface, receiving device, BPM, buffer size and whether
it happened on the first start, playback or overdub. Keep personal projects
and private logs out of public reports.

## Licence

Ruminant Audio Works publishes Syncthia’s own code under the [MIT licence](LICENSE.md).
Audacity, Qt and the platform libraries retain their respective licences.
