# Using Syncthia

## Install

**We recommend Audacity 4.1 or later.** Audacity 4.0.2 is still supported.
If you use a beta, work on copies of your projects.

| Audacity | Syncthia installer |
| --- | --- |
| Apple silicon, macOS 13 or later | Mac, signed and notarised |
| Windows x64 | Windows x64, unsigned |
| Windows ARM64 | Windows ARM64, unsigned |

On Windows 11 on Arm, check `Audacity4.exe` in Task Manager → Details.
Right-click a column heading and choose **Select columns → Architecture**.

[Download Syncthia 0.2.0](../README.md#download-syncthia-020), check the
SHA-256 checksum, quit Audacity and run the installer under your usual account.

If you used the x64 installer and **Configure** was blank in ARM64 Audacity,
run the ARM64 installer to upgrade. Your settings carry over.

## First take

1. Connect your MIDI interface. Set the sequencer to follow external MIDI Clock and transport. Use only one clock source on the port.
2. Open the project and set its tempo in Audacity. Keep the toolbar time display visible. Stop playback and move the playhead to zero.
3. In **Tools → Syncthia → Configure…**, choose your **MIDI output**, leave **Clock delay** at **0.0 ms** and click **Apply**.
4. Click **Start** to arm Syncthia. When you see **Daemon running**, click **OK**. **Clock output** stays **Idle** until the take starts.
5. Press **Play** or **Record** in Audacity to start the sequencer. Press **Stop** in Audacity to end the take.

Syncthia stays ready between takes. After relaunching Audacity, open the project and choose **Tools → Syncthia → Start Clock Daemon** to use your saved output and delay.

## What the buttons do

The **Start**, **Stop** and **Restart** buttons in Configure control the clock daemon. **Stop** releases the MIDI port and cancels pending messages immediately. **Tools → Syncthia → Stop Clock Daemon** does the same.

Stop Audacity’s transport before changing settings or restarting Syncthia. **Apply** saves the settings and reopens the port if Syncthia is running. **OK** saves and closes. **Cancel** discards unsaved edits. Close Configure before opening Audacity Preferences or quitting.

## Starting partway through a song

At 120 BPM, a sixteenth note lasts 125 ms. Start 50 ms after a sixteenth and Syncthia waits 75 ms for the next one.

| Audacity | MIDI messages |
| --- | --- |
| Play or record from zero | Start and first Clock together |
| Start exactly on a later sixteenth | Song Position Pointer, Continue and Clock together |
| Start between sixteenths | Wait for the next sixteenth, then send Song Position Pointer, Continue and Clock together |
| Pause or stop while sending | Stop |
| Resume after sending | Continue and Clock at the saved pulse count |

At 120 BPM a sixteenth lasts 125 ms. Starting at 7.999 seconds puts the first pulse at 8 seconds. Starting at 8.001 seconds puts it at 8.125 seconds. **Clock delay** applies in addition to this wait. Stop cancels a pending start. Pause freezes the remaining wait until you resume.

Syncthia uses the tempo at Start until you stop. During playback a confirmed playhead jump stops the outgoing clock and starts it from the new position using the same sixteenth rule. Clicking in a track to set the return cursor leaves playback running. A short loop or a small jump can be missed. During recording, position reports never move the clock.

If your sequencer only starts from zero, check that it supports **Song Position Pointer** and **Continue**. The highest target is 16,383 sixteenths. A start or seek beyond that limit stops the clock.

MIDI Clock uses no channel. Syncthia sends neither MTC nor MMC.

## Troubleshooting

- **Blank Configure window on Windows** — check the Audacity architecture above. Both installers use the same folder. Quit Audacity and run the matching installer.
- **No outputs** — reconnect your interface and click **Refresh**. Syncthia never switches ports automatically. On Windows, only ports with a unique device interface path appear. Microsoft GS Wavetable Synth alone may leave the list empty.
- **No project clock** — open a project and show the time display on the toolbar.
- **Start is greyed out** — stop the transport, wait for MIDI Stop and apply any changes. Check whether the daemon is already running.
- **Clock stopped** — check the MIDI port and project position, then arm Syncthia again.
- **Sequencer plays early** — [measure the delay](timing.md) before adjusting it.

## Removal and settings

Quit Audacity first. On Windows, remove **Syncthia for Audacity 4** from Installed apps. On Mac or for a manual install, remove only Syncthia’s files from the folder below.

- [Mac](../packaging/macos/README.md) — `~/Library/Application Support/Audacity/Audacity4/extensions/Syncthia`
- [Windows](../packaging/windows/README.md) — `%LOCALAPPDATA%\Audacity\Audacity4\extensions\Syncthia`

Removal preserves your settings. To reset them, move the relevant file aside while Audacity is closed.

- Mac — `~/Library/Preferences/Syncthia/Syncthia.ini`
- Windows — `%LOCALAPPDATA%\Syncthia\Syncthia.ini`

## Manual installation

Quit Audacity. Copy the whole [staged Syncthia folder](../BUILD.md), including
`SyncthiaNative`, into the appropriate `extensions` directory above. Create
the directory if needed. Check that `manifest.json` sits directly inside
`Syncthia`. Local Mac builds use an ad hoc signature and may be blocked on
another Mac.
