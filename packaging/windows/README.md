# Syncthia for Windows

Match the unsigned installer to the **Audacity 4.0.2 process**. Windows 11
on Arm can run either build of Audacity.

| Audacity build | Syncthia installer | Windows requirement |
| --- | --- | --- |
| ARM64 | `Syncthia-X.Y.Z-Windows-arm64.exe` | Windows on Arm |
| x64 | `Syncthia-X.Y.Z-Windows-x64.exe` | x64 Windows or Windows 11 on Arm with [x64 emulation](https://learn.microsoft.com/en-us/windows/arm/apps-on-arm-x86-emulation) |

Setup checks the native Windows architecture and, for x64 on Arm,
[whether Windows can run x64 applications](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-getmachinetypeattributes).
It cannot tell which Audacity build you use. Both share one extension folder
per user. Installing the matching package replaces the previous managed
copy. A mismatched DLL can leave the Configure window blank and Audacity's
log can report `file is for a different processor`.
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
  genuine, unsigned x64 or ARM64 Qt 6 plug-in at `SyncthiaNative/syncthia.dll` inside
  the staged Syncthia folder. Keep Qt runtimes, logs, symbols and signing
  material outside that folder. The installer and uninstaller are unsigned.
- The [version](../../VERSION) supplies all three public version fields.
  Each must fit in a Windows 16-bit resource field. The Windows binary
  resource uses zero for its required fourth field.

## Run from the repository root

Exercise both architectures with disposable fixtures.

```sh
python3 -B packaging/windows/test.py
```

The tests compile and extract installers around inert PE headers, check
that swapped architecture names fail, then clean up. Only the fixture round
trip substitutes the DLL section check. The actual builder, verifier and
checksum preparation must refuse a fixture with no executable code.
Never install or distribute a fixture.

With a real [Windows build](../../BUILD.md), set `stage` to the directory
containing the Syncthia folder, `out` to a clean output directory and
`arch` to the intended Audacity architecture (`arm64` or `x64`).
In a POSIX shell run the following commands.

```sh
python3 -B scripts/version.py check --payload "$stage/Syncthia"
python3 -B packaging/windows/build.py "$stage/Syncthia" "$out"
version="$(cat VERSION)"
python3 -B packaging/windows/build.py --verify "$out/Syncthia-$version-Windows-$arch.exe"
```

The builder selects the filename and installer checks from the staged DLL's
[PE machine type](https://learn.microsoft.com/en-us/windows/win32/debug/pe-format#machine-types).
It compiles and extracts the installer, verifies that the DLL architecture
matches the filename and compares the DLL with the staged bytes. It also
checks the bootstrapper and DLL image types, certificate tables, executable
code, an export directory, expected Qt plug-in identifiers, installer naming,
version and extracted assets. Both packages use a 32-bit NSIS bootstrapper.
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

The test checks that the stage's DLL architecture and version match the
installer name. It refuses an existing Syncthia installation, registry entry,
staging directory or settings folder. It installs for the current account,
compares all nine payload hashes with the stage, checks registration,
tries an update with the DLL locked, reinstalls the same version and
removes it. It checks that test settings and an unrelated file survive,
then deletes its own unchanged files and empty test directories. Record the
output for each installer and OS combination in the table. A change of
version, switching architecture and loading the installed extension in
Audacity require separate release checks.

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
