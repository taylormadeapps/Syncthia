---
name: syncthia-test
description: Run Syncthia’s macOS or Windows functional tests for clock timing, Core MIDI or WinMM, service lifecycle and transport, and produce a JSON report.
---

Run from the original checkout on the target platform. Use a current [Ninja build](../../../BUILD.md) with testing enabled and a new, private report path. Follow [the test matrix](../../../docs/functional-tests.md).

- Choose `all` for the platform's three CTest targets, `clock` for worker deadlines or `service` for all Qt cases. Choose `lifecycle` or `transport` to focus the service tests.
- On macOS use `midi_loopback` for Core MIDI or `timing` for delayed and blocked-host starts. Use only the temporary virtual destination.
- On Windows use `win_midi` for WinMM enumeration and synthetic sends. The service tests run disarmed. Record any gaps in actual device, loopback and host coverage.
- Run `python3 -B scripts/functional.py "$suite" --build "$build" --report "$report"`. Use `python` in place of `python3` on Windows. Check the exit status, platform, binary digests and named results. A missing case is a failure. Preserve the first failure log under `Testing/Temporary` before retrying.
- For runner changes use `python3 -B -m unittest discover -s tests -p 'test_functional.py'` and verify a negative case.

Report simulated timing separately from actual host measurements. Use [syncthia-test-host](../syncthia-test-host/SKILL.md) for macOS host timing or saved captures.
