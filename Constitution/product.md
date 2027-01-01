# Product contracts

## S2. Protect the first clock pulse

Arm while transport is stopped. Resolve the chosen MIDI destination, open it
and prepare the worker before any Play or Record edge. Timestamp at direct
native signal entry. Keep device discovery, logging, file I/O, waits, queued
GUI hops and network traffic off the timing path. Keep the single producer,
bounded queue and worker ownership intact. The worker advances absolute
24 PPQN deadlines independently of playhead reports. Filter noisy reports
without mistaking a delayed first sample for a seek.

Keep the Mac and Windows adapters behind the platform interfaces. A new backend must
define its clock domain, wait cancellation, event ordering, port identity
and loss behaviour. Recheck the Audacity model and Qt ABI on a host change.

**Checked by** the clock, timing and transport suites, the blocked-host
case and separate playback and overdub captures with cold starts retained.

## S13. Preserve the musician’s setup

The project supplies tempo. Delay is a nonnegative shift of the whole MIDI
timeline in tenths of a millisecond. Save the selected endpoint by stable ID.
Never silently reroute on disconnect. Preserve settings across upgrades.
Stop the service before tearing down its port. Closing an editor leaves the
armed service alive. Distinguish service actions from transport readouts.

Name the reading order before changing a layout. Keep controls with their
targets. Inspect the actual host window at the target size with stopped,
armed, active and missing-device states. Keep product guides and accessible
names aligned with the observed controls.

**Checked by** the lifecycle and service tests, host screenshots and
a saved-configuration upgrade check on the target platform.
