# Timing and limitations

Timing depends on when Audacity reports transport start and when the receiving
hardware actually plays. The daemon opens the selected port and prepares its
worker before transport starts. The first clock is sent on the transport
signal. It does not wait for an advancing playhead report.

## Windows development build

On Windows 11 on Arm, stock x64 Audacity 4.0.2 loaded the installer DLL
and reported Play, Pause, Resume and Stop in a silent project. The worker
test used a simulated WinMM destination to check packet order and prevent
early delivery with a 25 ms delay. The guest exposed only Microsoft GS
Wavetable Synth. There is no measured Windows MIDI-to-audio offset yet.

WinMM delivers [short messages](https://learn.microsoft.com/en-us/windows/win32/api/mmeapi/nf-mmeapi-midioutshortmsg)
immediately and the driver can block the caller. The worker waits for the
deadline on Windows. Test first playback and first overdub separately on
the intended rig before choosing an offset.

## Observed on the Mac development build

Stock Audacity 4.0.2, Apple silicon, 120 BPM, a 48 kHz stereo 24-bit WAV and
eight BlackHole recording inputs. An independent observer saw 128-frame
float32 blocks. Its marker was 100 ms into the file. Subtracting 100 ms
from the marker timestamp estimated virtual audio zero. Negative values
mean MIDI was early. Each value is a single observation.

| Take | Configured delay | First MIDI Clock against virtual audio |
| --- | ---: | ---: |
| Playback | 0 ms | −2.865 ms |
| First overdub | 0 ms | +120.357 ms |
| Second overdub | 0 ms | −3.237 ms |
| Playback before pause | 0 ms | −3.349 ms |
| Overdub before pause | 0 ms | −3.632 ms |
| Playback | 50.5 ms | +46.651 ms |
| Overdub | 50.5 ms | +48.801 ms |

A separate initial playback had no usable marker. That take and the first
overdub also produced unexpected reposition messages. Subsequent changes
compare movement between playhead reports, accommodate a stale report
followed by a catch-up and use a time-constrained Mac clock thread.
The changes passed automated regressions. A repeat cold-start test in
Audacity and measurements on physical hardware are still needed.

## Calibrate against sound

Start at project zero with delay set to 0.0 ms. Record a percussive sound
from the hardware alongside a reference click. Compare several cold and
warm starts separately. If the hardware consistently sounds early, add
that much positive delay and measure again. A fixed delay cannot correct
a late or inconsistent start.

The [functional test procedure](functional-tests.md) distinguishes MIDI
timestamps, arrival at the virtual receiver and the audio marker. The
virtual route has no physical DAC, MIDI cable or receiving synthesiser.
A test that blocks the simulated host thread after a signal excludes any
delay before the real host emits the signal.
