---
name: syncthia-test-host
description: Measure live Audacity playback and eight-input overdub starts, or analyse captured marker and MIDI files for Syncthia.
---

Read [functional tests](../../../docs/functional-tests.md). For existing captures go straight to analysis. For new takes agree on foreground access, isolated project and profile, tap, virtual endpoint and shared device settings. Save originals and register restoration before changing anything. Close the form before opening Preferences or quitting.

Record the loaded library digest, host, tempo, audio configuration and delay. Use `python3 -B scripts/functional.py fixture --output "$work/probe48.wav"`. Arm before Play or Record. Keep the first playback and first overdub, even when late or incomplete. Include the eight new clips and separate warm takes. Observe pause, resume, nonzero start and disarming separately.

Run `python3 -B scripts/functional.py live --capture "$captures" --report "$report"`. Report both timestamp and receiver offsets, missing markers and unexpected transport events. A measured offset needs a separate acceptance decision. Never claim physical timing from a virtual route. Restore and verify original state and retain the evidence outside public source.
