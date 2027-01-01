# Build Syncthia

## Apple silicon

Use Xcode command line tools, CMake 3.22 or later, Ninja, Python 3.9 or later
and the macOS Qt **6.10.1** SDK. Include Core, Gui, Qml, Quick, Quick Controls,
Test and the offscreen platform plugin. This matches Audacity 4.0.2. Use a
fresh build directory for each SDK, architecture and configuration.

From the repository root, point `QTDIR` at the SDK containing
`lib/cmake/Qt6`. The example keeps reusable build products under the
ignored `build/` directory. The install prefix is a private staging folder.
Check disk space and keep your personal Audacity profile separate.

```sh
df -h . /private/tmp
python3 -B scripts/check-harness.py
build="$PWD/build/mac-arm64-release"
stage="$build/stage"
cmake -S . -B "$build" -G Ninja \
  -DCMAKE_PREFIX_PATH="${QTDIR:?Set QTDIR to your Qt 6.10.1 SDK}" \
  -DCMAKE_INSTALL_PREFIX="$stage" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0
cmake --build "$build" --parallel 3
python3 -B scripts/functional.py all --build "$build"
cmake --install "$build"
python3 -B scripts/version.py check --payload "$stage/Syncthia"
library="$stage/Syncthia/SyncthiaNative/libsyncthia.dylib"
codesign --verify --strict "$library"
lipo -archs "$library"
otool -L "$library"
shasum -a 256 "$library"
```

Stop on a failed command. The architecture should be `arm64`. Qt references
resolve through the frameworks that ship with Audacity. A source build has a
local linker signature. Use the [Mac package builder](packaging/macos/README.md)
for releases. The [user guide](docs/user-guide.md) explains manual testing.

The [functional tests](docs/functional-tests.md) use private settings, a
virtual Core MIDI destination and offscreen Qt windows. Keep the build for
focused retests. The test monitor and SDK stay outside the installed extension.

## Windows x64

Use the x64 Developer PowerShell for Visual Studio 2022 with the Windows SDK,
CMake 3.22 or newer, Ninja and Python 3.9 or newer. Install the Qt 6.10.1
MSVC 2022 x64 SDK with Core, Gui, Qml, Quick, Quick Controls, Test and the
offscreen platform plug-in. Point `QTDIR` at its `msvc2022_64` directory.
Use the Release build with the dynamic MSVC runtime to match Audacity.
Keep source, build and stage paths separate. Run on a local volume.

```powershell
$ErrorActionPreference = 'Stop'
if (!$env:QTDIR -or !(Test-Path "$env:QTDIR\lib\cmake\Qt6")) { throw 'Set QTDIR to the x64 SDK' }
$env:Path = "$env:QTDIR\bin;$env:Path"
$build = Join-Path $PWD 'build\windows-x64-release'
$stage = Join-Path $build 'stage'
if (Test-Path $stage) { throw 'Select a fresh staging path' }
Get-PSDrive -PSProvider FileSystem
python -B scripts/check-harness.py
if ($LASTEXITCODE) { throw 'Harness check failed' }
cmake -S . -B "$build" -G Ninja "-DCMAKE_PREFIX_PATH=$env:QTDIR" "-DCMAKE_INSTALL_PREFIX=$stage" -DCMAKE_BUILD_TYPE=Release
if ($LASTEXITCODE) { throw 'Configure failed' }
cmake --build "$build" --parallel 3
if ($LASTEXITCODE) { throw 'Build failed' }
python -B scripts/functional.py all --build "$build"
if ($LASTEXITCODE) { throw 'Tests failed' }
cmake --install "$build"
if ($LASTEXITCODE) { throw 'Staging failed' }
python -B scripts/version.py check --payload "$stage\Syncthia"
if ($LASTEXITCODE) { throw 'Payload check failed' }
$dll = "$stage\Syncthia\SyncthiaNative\syncthia.dll"
if ((Get-FileHash $dll).Hash -ne (Get-FileHash "$build\test-extensions\Syncthia\SyncthiaNative\syncthia.dll").Hash) { throw 'Wrong staged DLL' }
Get-FileHash -Algorithm SHA256 $dll
dumpbin /headers /exports /dependents $dll
if ($LASTEXITCODE) { throw 'DLL inspection failed' }
```

Expect machine `8664`, exports `qt_plugin_instance` and
`qt_plugin_query_metadata_v2`, and dependencies on the host Qt runtime,
WinMM and AVRT. Only the DLL and extension files belong in the package.
Use the [unsigned Windows installer builder](packaging/windows/README.md)
and [release checks](docs/releases.md) for installation tests.

The first Windows development build used clang-cl 19 targeting
`x86_64-pc-windows-msvc`, the 10.0.26100 SDK, MSVC 14.44 libraries and
matching Qt 6.10.1 host tools. The test binaries ran under x64 emulation
on Windows 11 on Arm. For a cross-build supply the Windows CMake toolchain,
target Qt prefix and `QT_HOST_PATH` for the build host. Run the three
Windows executables on Windows. Preserve the `test-extensions` directory
beside `service_test.exe` and supply the matching Qt DLLs, platform
plug-ins and QML modules. The [native test runner](docs/functional-tests.md)
requires the original CMake cache and checkout.
