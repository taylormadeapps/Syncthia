# Syncthia

**MIDI Clock for Audacity and hardware sequencers.** A free community project from [Ruminant Audio Works](https://www.ruminantaudioworks.com/).

Syncthia started with a live synth rig, a vintage mixer and a simple request.
Press Record in Audacity and have the hardware come in on the first beat.
Syncthia takes the tempo from your project and sends MIDI Clock at 24 pulses
per quarter note during playback and overdubs.

## Try it

The current [development version](VERSION) targets **Audacity 4.0.2 on
Apple silicon and Windows x64**. On Windows 11 on Arm, use the x64 edition
of Audacity. The Windows installer is unsigned. Windows host transport has
been checked in a VM. Output to hardware still needs a timing test.

[GitHub Releases](https://github.com/taylormadeapps/Syncthia/releases)
will host the installers when available. For the current development build,
follow the [build instructions](BUILD.md) and [installation guide](docs/user-guide.md).

1. Connect your MIDI interface and set the hardware to follow external MIDI Clock.
2. Open a project, set its tempo and choose **Tools → Syncthia → Configure…**.
3. Select the MIDI output, click **Apply**, then **Start** to arm the daemon, then **OK**.
4. Press Play or Record in Audacity. The clock service keeps listening with the window closed.

The output carries Start, Continue, Stop and Song Position Pointer. There is no
MIDI channel to choose. If your rig plays early, you can delay MIDI by up to
250 ms in 0.1 ms steps.

**Check the first downbeat on your rig.** In a virtual eight-input overdub
test the first start was about 120 ms late. Two later starts were around 3 ms
early. Positive delay cannot fix a late start. See [timing and limitations](docs/timing.md)
before relying on Syncthia for a take.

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
