# Clock delay and timing

Set **Clock delay** to **0.0 ms**. From the start of the project, record
a drum hit from the sequencer against a click in Audacity. Compare the first
take with a few repeats. Check playback and overdubs separately.

If the sequencer consistently plays 3 ms early, set **Clock delay** to
**3.0 ms**, click **Apply** and try again. You can delay the clock and
transport together by 0–250 ms in 0.1 ms steps. A fixed delay can’t
correct a late or inconsistent start.

## What we measured

Syncthia opens the MIDI port when you arm it. It starts the clock on
Audacity’s transport signal without waiting for the playhead to move.
We haven’t measured physical MIDI timing on either platform.

### Mac, signed release 0.1.0

Across five tests, MIDI Start reached a virtual Core MIDI port **0.050–0.092 ms**
after a simulated Record signal. This excludes any delay before Audacity
signals Record and the time the instrument takes to respond.

Start and the first Clock shared a timestamp. Seven pulses arrived at
120 BPM while the test blocked the host thread for 140 ms.

### Windows 11 on Arm

In Audacity 4.0.2, the transport display followed Play, Pause, Resume and Stop
on emulated x64 (0.1.0) and native ARM64 (0.1.1). The VM had no selectable
MIDI output. We tested [WinMM sends](https://learn.microsoft.com/en-us/windows/win32/api/mmeapi/nf-mmeapi-midioutshortmsg)
with a simulated driver.

In five foreground clock tests per 0.1.1 build, ARM64 passed all five and
emulated x64 passed four. One pulse timestamp was 6.492 ms late against a
6 ms limit. Other x64 runs also missed deadlines. The cause is unknown.

### Mac development build before 0.1.0

We measured the first Clock against virtual audio in Audacity 4.0.2.
The first overdub was late. We haven’t established why or repeated that
cold start on the signed build.

| Take | Delay | Clock vs audio |
| --- | ---: | ---: |
| Playback | 0 ms | 2.865 ms early |
| First overdub | 0 ms | 120.357 ms late |
| Second overdub | 0 ms | 3.237 ms early |
| Playback before pause | 0 ms | 3.349 ms early |
| Overdub before pause | 0 ms | 3.632 ms early |
| Playback | 50.5 ms | 46.651 ms late |
| Overdub | 50.5 ms | 48.801 ms late |

The test used Apple silicon, 120 BPM, a 48 kHz 24-bit stereo file and eight
BlackHole inputs. We observed 128-frame float32 blocks and estimated audio
zero from a [marker at 100 ms](functional-tests.md#analyse-a-capture).
The virtual route was uncalibrated.

The first playback had no usable marker. Syncthia sent unexpected
reposition messages on that take and the first overdub. We revised seek
detection and thread scheduling before release. Automated regression
tests passed.

## Reporting a timing problem

Include OS, Audacity and Syncthia versions, interface, sequencer, BPM and
buffer size. Say whether it was playback or an overdub and whether the
first take differed. Keep projects and private logs out of public reports.
