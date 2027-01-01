# Syncthia for Windows

The unsigned NSIS installer targets the standard x64 Windows build of
Audacity 4.0.2. Use the same x64 Audacity build on native x64 Windows and
Windows 11 on Arm with [x64 emulation](https://learn.microsoft.com/en-us/windows/arm/apps-on-arm-x86-emulation).
The DLL requires an x64 host process. On Arm the installer checks that
[Windows can run x64 applications](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-getmachinetypeattributes).
Any MIDI hardware requiring its own kernel driver still needs a driver for
the guest OS architecture.

## Tools and inputs

- Use Python 3.9 or later, NSIS 3.13 with the Unicode System plug-in, and
  7-Zip. Put `makensis` and either `7zz` or `7z` on PATH. An existing installer
  can be checked without NSIS. On Windows substitute `py -3` for `python3`.
- Use a private scratch directory with sufficient free space and an output
  filesystem supporting hard links, such as APFS or NTFS. The output directory
  must be separate from the payload. Existing artifacts are never replaced.
- A release needs the eight files from [Syncthia](../../Syncthia) and a
  genuine, unsigned x64 Qt 6 plug-in at `SyncthiaNative/syncthia.dll` inside
  the staged Syncthia folder. Keep Qt runtimes, logs, symbols and signing
  material outside that folder. The installer and uninstaller are unsigned.
- The [version](../../VERSION) supplies all three public version fields.
  Each must fit in a Windows 16-bit resource field. The Windows binary
  resource uses zero for its required fourth field.

## Run from the repository root

Exercise the builder on a disposable fixture without installing anything.

```sh
python3 -B packaging/windows/test.py
```

This compiles an installer around an inert PE header fixture with no machine
code, extracts it and tests rejection paths. The fixture and installer are
removed on exit. The test substitutes the DLL section check only inside
the fixture round trip. It proves the actual builder, verifier and checksum
preparation all refuse the inert input. The test covers packaging only. Never install or distribute
a fixture.

With a real [Windows build](../../BUILD.md), set `stage` to the directory
containing the Syncthia folder and `out` to a clean output directory.
In a POSIX shell run the following commands.

```sh
python3 -B scripts/version.py check --payload "$stage/Syncthia"
python3 -B packaging/windows/build.py "$stage/Syncthia" "$out"
version="$(cat VERSION)"
python3 -B packaging/windows/build.py --verify "$out/Syncthia-$version-Windows-x64.exe"
```

The builder stages a private copy, checks the payload, compiles and extracts
the installer and compares the extracted DLL with the staged bytes. It also
checks the bootstrapper and DLL image types, certificate tables, executable
code, an export directory, expected Qt plug-in identifiers, installer naming,
version and extracted assets. NSIS uses a 32-bit bootstrapper. The Qt DLL
must be x64.
These static checks cannot prove that the DLL works inside Audacity. Run the
[release checks](../../docs/releases.md) before publishing to GitHub.

## Test on Windows

Use a disposable Windows account with Audacity closed. Transfer only the
verified installer, the matching staged extension and
[test-install.ps1](test-install.ps1). Compare the installer SHA256 with
the packaging host before execution. In 64-bit Windows PowerShell 5.1 or
newer supply absolute paths to the installer and the staged folder that
contains `manifest.json`.

```powershell
Get-FileHash -LiteralPath $installer -Algorithm SHA256
.\test-install.ps1 -Installer $installer -Stage $payload
```

The test refuses an existing Syncthia installation, registry entry,
staging directory or settings folder. It installs for the current account,
compares all nine payload hashes with the stage, checks registration,
tries an update with the DLL locked, reinstalls the same version and
removes it. It checks that test settings and an unrelated file survive,
then deletes its own unchanged files and empty test directories. Record the
output on both x64 and Windows 11 on Arm. A change of version and loading
the installed extension in Audacity require separate release checks.

## Install, upgrade and removal

Close Audacity first. Run the unsigned installer under the account that uses
Audacity. It requires no administrator privileges. It installs under
`%LOCALAPPDATA%\Audacity\Audacity4\extensions\Syncthia` and registers
**Syncthia for Audacity 4** under that user's Installed apps. The default
service settings at `%LOCALAPPDATA%\Syncthia\Syncthia.ini` are outside the
installation and survive upgrades and removal.

The installer refuses to overwrite a manual copy or downgrade a newer
installation. It prepares `Syncthia.pending` next to the extensions directory,
then moves a previous managed copy to `Syncthia.previous` during the switch.
If setup reports either directory already exists, inspect and back up its
contents before retrying. An interrupted switch can leave the old extension
in `Syncthia.previous`. Preserve it until the replacement is verified.
Uninstall from Windows Installed apps. Removal targets the known extension
files and the installer's own marker and uninstaller. Extra files can leave
a nonempty folder behind.

The [Audacity 4.0.2 application names](https://github.com/audacity/audacity/blob/Audacity-4.0.2/src/app/main.cpp#L96-L113)
combine with the pinned Muse framework's [user application data directory](https://github.com/musescore/muse_framework/blob/dc29e8c4dde7bb7de379f74f19a71034e889099f/framework/global/internal/globalconfiguration.cpp#L145-L154)
and [extension lookup](https://github.com/musescore/muse_framework/blob/dc29e8c4dde7bb7de379f74f19a71034e889099f/framework/extensions/internal/extensionsconfiguration.cpp#L59-L62).
[Qt 6.10.1 on Windows](https://github.com/qt/qtbase/blob/v6.10.1/src/corelib/io/qstandardpaths_win.cpp#L42-L104)
uses the user's local application data directory. Portable and development
builds have different paths and are outside this installer's scope.
