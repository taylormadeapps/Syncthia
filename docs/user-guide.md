# Using Syncthia

## Install on Apple silicon

Use the signed Mac installer from [GitHub Releases](https://github.com/taylormadeapps/Syncthia/releases) when a release is available. Close Audacity and run the package under the account that uses it. Check the checksum before installing. See [Mac installation and removal](../packaging/macos/README.md).

For a local development build, copy the staged folder as described below. If you already used the installer, skip step 1.

## Install on Windows

Use [Audacity 4.0.2 x64](https://github.com/audacity/audacity/releases/tag/Audacity-4.0.2),
including on Windows 11 on Arm. The native Arm64 edition cannot load the x64 DLL.
Close Audacity, verify the installer checksum and run
`Syncthia-X.Y.Z-Windows-x64.exe` as the account that uses Audacity.
The installer is unsigned. See [installation and removal](../packaging/windows/README.md).

Connect a MIDI interface before starting. Windows must supply a unique
device interface path for the selected WinMM output. Ports without an ID
or with a shared ID are omitted. A machine with only Microsoft GS Wavetable
Synth may show **No outputs**. Connect the interface and click **Refresh**.

## Set up your rig

1. For manual installation only, quit Audacity. Open the staging directory from the [build guide](../BUILD.md) or unzip a local development archive. Copy the entire **Syncthia** folder, including **SyncthiaNative**, into `~/Library/Application Support/Audacity/Audacity4/extensions/` on macOS or `%LOCALAPPDATA%\Audacity\Audacity4\extensions` on Windows. Create the extensions folder if necessary. The manifest should be directly inside the installed Syncthia folder.
2. Launch Audacity 4.0.2 and open the project. Keep the toolbar time display visible. Set your project BPM in Audacity. Set the hardware to follow external MIDI Clock and transport.
3. With transport stopped, choose **Tools → Syncthia → Configure…**. Select the MIDI destination, leave delay at 0.0 ms initially and click **Apply**. Click **Start**, check that the daemon is running, then click **OK**.
4. Press Play or Record in Audacity. Closing the form leaves the daemon listening. The live status distinguishes the armed service from a clock that is actively sending.
5. On subsequent launches choose **Tools → Syncthia → Start Clock Daemon**. If setup is missing, this opens the controls. **Stop Clock Daemon** disarms the service and releases the port. Stopping the Audacity transport leaves the daemon armed.

Close the form before opening Audacity Preferences or quitting. A separate extension probe previously hit a host crash after Preferences reloaded extensions with its viewer still open. Avoid running two clock masters on the same port.

## Settings

- The MIDI destination is remembered by its Core MIDI unique ID on macOS or its device interface path on Windows. MIDI Clock is channel independent. Syncthia never picks another destination automatically. If a device disappears, reconnect it, click **Refresh**, check the destination and start again.
- **Clock delay** moves Start, Continue, position, clock pulses and transport Stop together by 0 to 250 ms in 0.1 ms steps. If hardware is 3 ms early, try 3.0 ms. A positive delay cannot correct a late start. The separate service Stop is immediate and cancels unsent events.
- **Apply** saves and reopens an armed output. **OK** saves and closes. **Cancel** discards unapplied edits. Service controls take effect immediately. Stop transport before applying settings, starting or restarting.
- Settings live in `~/Library/Preferences/Syncthia/Syncthia.ini` on macOS and `%LOCALAPPDATA%\Syncthia\Syncthia.ini` on Windows. The daemon starts disarmed after relaunch. To reset the settings, quit Audacity and move that file aside. For manual copies, quit and remove the installed Syncthia folder. For Windows installer builds, quit and use Installed apps.

## Transport behaviour

Start from zero sends Start (FA) and the first Clock (F8) together. A nonzero start sends Song Position Pointer (F2), Continue (FB) and Clock. Pause sends Stop (FC), resume sends Continue and Clock, and transport stop sends Stop. These are MIDI System messages. There is no MIDI channel, MTC or MMC configuration.

Song Position Pointer counts whole sixteenth notes. Positions are rounded down. Its maximum is 16,383 sixteenths. Start on a sixteenth boundary for the best alignment and check that the device implements position and Continue. Hardware response to simultaneous Start and first Clock varies. Seek and loop detection uses playhead observations, so small jumps may be missed. Clock generation follows the project BPM and applies limited drift correction after the display settles. It has no advance notice of transport start.

A lost port, invalid position, full queue or missed full clock interval can stop the service. Check Configure before restarting. Test timing on your own interface. The Windows host check covered x64 emulation and disarmed transport. Intel Mac and physical MIDI timing are unverified.

Local Mac development builds have an ad hoc signature and have not been notarised. A copy transferred to another Mac may be blocked by macOS. Syncthia depends on the host's Qt 6.10.1 runtime and internal Audacity model signals. Recheck compatibility before changing Audacity versions.
