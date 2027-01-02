# Functional tests

Use the [automated tests](../.agents/skills/syncthia-test/SKILL.md) for a local build. Use the [host tests](../.agents/skills/syncthia-test-host/SKILL.md) to measure a live Audacity session or analyse saved captures.

## Automated matrix

Run on the target system from the checkout used for a fresh, single-configuration Ninja [build](../BUILD.md) with testing enabled. Assign the build directory to `build` and use a new, private report filename for each run. Keep the machine awake during deadline tests.

On Apple silicon use the Mac build.

```sh
mkdir -p evidence
python3 -B scripts/functional.py all --build "$build" --report evidence/mac-all.json
```

On Windows use the matching x64 or ARM64 Release environment with CTest and the target Qt 6.10.1 MSVC SDK's `bin` directory on `PATH`. The runner checks the original CMake cache and staged DLL. A copied set of executables alone cannot run this procedure. Use separate reports for native and emulated runs. Check the architecture in the Qt test banner.

```powershell
New-Item -ItemType Directory -Force -Path evidence | Out-Null
python -B scripts/functional.py all --build "$build" --report "evidence/windows-$arch-all.json"
if ($LASTEXITCODE -ne 0) { throw "Windows functional tests failed" }
```

Replace `all` with a named suite and choose a fresh report path for focused verification. The runner rejects suites unavailable on the current platform.

| Suite | macOS | Windows x64 and ARM64 |
| --- | --- | --- |
| `all` | CTest runs `clock`, `midi_loopback`, `service` | CTest runs `clock`, `win_midi`, `service` |
| `clock` | Clock worker with Mac deadlines | Clock worker with Windows deadlines |
| `midi_loopback` | Core MIDI bytes, timestamp ordering and virtual endpoint removal | Unavailable |
| `win_midi` | Unavailable | WinMM enumeration, synthetic port identity, disconnects, packet order, send failures and delayed worker submissions |
| `service` | All nine Qt cases below | All five Qt cases below |
| `lifecycle` | Four cases covering viewer lifetime, three menu forms, invalid settings, saved destination and disconnect | Three cases covering viewer lifetime, visible MIDI output and Clock delay labels in Configure, and invalid settings |
| `timing` | Two cases covering a take shorter than the delay and five simulated recording starts with the host thread blocked for 140 ms | Unavailable |
| `transport` | Three cases covering project and tempo changes, play, pause, resume, recording with lead-in, positioning and stop | Two cases covering project and tempo changes and disarmed playback, pause, recording and stop |

Both `clock` suites exercise 24 PPQN, latched tempo, delays, exact and off-grid starts, pending launch cancellation, late playhead reports, confirmed jumps and queue and port faults. The service tests load the staged native library using offscreen Qt and mock Audacity models. On macOS the MIDI tests create temporary virtual destinations.

On Windows `win_midi` enumerates real outputs but sends only to a simulated driver. A pass with zero selectable outputs is valid. The test runs the shared clock through the Windows timer and WinMM adapter. It checks each short message for order and early submission, including a cancelled launch, a nonzero start using both song position bytes, pause, resume and a confirmed seek at the original tempo. Windows loopback, armed transport in Audacity and hardware timing need separate checks.

Reports identify the platform and tests, hash the participating binaries and retain individual Mac timing samples when present. Rebuild after any source change. The separate `live` command analyses saved CSV captures from two cold starts and any supplied warm takes.

A nonzero exit, missing case, skip, crash or timeout needs investigation. The report's `failure_log` locates a private, per-run diagnostic relative to the build when a test process fails. Preserve it, the failing input and CTest's `Testing/Temporary/LastTest.log` before rerunning. Keep the raw logs private as they may include personal paths. Reproduce the first failure before changing a timing tolerance.

The runner's own tests are offline and need only Python's standard library. On Windows use `python` in place of `python3`.

```sh
python3 -B -m unittest discover -s tests -p 'test_functional.py' -v
```

## Live cold starts on macOS

Use an isolated test account or profile with no other projects. Agree on access to the foreground and audio device first. Record current Audacity and device preferences and arrange restoration before changing them. Some preferences can be shared even with a separate home directory. Keep hardware MIDI ports disconnected from this test. Use BlackHole 16ch only. Disable input monitoring to prevent feedback. Close the Syncthia form before opening Preferences or quitting Audacity.

Use the same `build` as above and a task-owned temporary `work` directory with cleanup already registered. Put capture files in a **new** private directory. This example uses the ignored evidence tree. If a take fails, preserve that directory and use a new one for the next experiment.

```sh
umask 077
mkdir -p evidence
captures="$(mktemp -d "$PWD/evidence/host.XXXXXXXX")"
python3 -B scripts/functional.py fixture --output "$work/probe48.wav"
clang -std=c11 -O2 -Wall -Wextra tests/AudioMarker.c -o "$work/audio_marker" \
  -framework CoreAudio -framework CoreFoundation
```

1. Record the Audacity build, macOS version, machine, loaded Syncthia library SHA-256, audio route, tempo and delay in a run note. Verify the loaded path against the test process, for example with `lsof -p "$pid"` and a search for `libsyncthia.dylib`. Keep personal paths private.
2. Configure a stereo output and eight recording inputs on BlackHole 16ch at 48 kHz. The reference setup requests a 128-frame buffer and 24-bit new tracks. The virtual audio device carries float32. The observer leaves device settings untouched and reports its actual block size. Record any departure from the reference.
3. Create `$captures/playback-cold` and `$captures/overdub-cold`. Use one fresh Audacity launch per cold take. Open the 10-second stereo `probe48.wav` at 120 BPM, rewind to zero and avoid any test play before the first start. A cold overdub must be the first transport action of its launch.
4. Set `take` to the matching take directory. Start the following two foreground commands in **separate terminals** with the same variable values. Wait for both READY diagnostics. The MIDI monitor prints its unique destination ID. If a second destination shares the name, check that ID explicitly.

```sh
"$build/midi_monitor" > "$take/midi.csv"
```

```sh
"$work/audio_marker" --blackhole-16ch > "$take/markers.csv"
```

5. Select **Syncthia Test**, apply 0.0 ms delay, arm the daemon and close the form. Choose Play for playback or **Record → Record on new track** for overdub. Let it run uninterrupted for about two seconds, then stop transport. Allow MIDI Stop to arrive before stopping the observers with Ctrl-C. Check both exit codes. The marker observer writes its result on shutdown and stops automatically after about two minutes. Retain failed or partial evidence.
6. For overdubs, verify the original stereo clip and eight separate new mono tracks. Record the nine actual accessibility labels in `tracks.txt` with one line per clip, each starting with `Clip: `. The original is `Clip: probe48`. Count clips separately from inspecting the track layout. For an English-language test session with only the test project open, the following reads the labels from the owned Audacity process. Use the test PID and existing accessibility permission only.

```sh
osascript -e 'tell application "System Events"' \
  -e "tell (first application process whose unix id is $pid)" \
  -e 'return name of buttons of window 1' -e 'end tell' -e 'end tell' \
  | tr ',' '\n' | grep 'Clip: ' > "$take/tracks.txt"
```

7. Optional warm repetitions go in separate directories named `playback-warm-01`, `overdub-warm-01` and so on. Use the same host process for warm repetitions of the corresponding cold take. Undo only the test recording, rewind and recheck the virtual ID before rearming. A new monitor can request its previous ID with `--id` after the prior monitor exits.
8. For separate manual checks outside the capture directory, verify Pause sends FC, resume sends FB then F8, and Stop sends FC. At two seconds and 120 BPM a fresh nonzero start should send F2 10 00, FB and F8. Check that a positive delay shifts the stream and that disarming leaves playback silent on MIDI. Keep these traces separate from uninterrupted starts.
9. Close the test host, stop only the owned helper processes, restore and verify the original preferences and device state, and remove disposable test copies. Retain the reports and raw evidence privately.

## Analyse a capture

```sh
python3 -B scripts/functional.py live --capture "$captures" --report "$captures/report.json"
```

The analysis reads timestamps in nanoseconds. The independent observer records the marker at frame 4,800. Subtracting 100 ms gives estimated virtual audio zero. The runner subtracts that origin from the first F8 host timestamp and the receiver arrival separately. Negative offsets mean MIDI led the estimated audio. The wall-clock column is diagnostic only.

Each take needs one marker, Start and its co-timed first Clock, at least 24 complete clock intervals and a final Stop. The runner checks timestamp order, rounded PPQN at 120 BPM and one pulse per interval when rounded to clock periods. It flags extra transport messages, duplicated captures and incomplete clip evidence. The reported extrema expose interval variation. Clip labels alone cannot prove channel routing. Review the actual tracks.

`measured` means the capture passed consistency checks. The runner sets no start latency limit. Report every cold and warm result separately, including outliers and invalid takes. The virtual route has uncalibrated latency. Measure hardware separately. See [timing results](timing.md).
