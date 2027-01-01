# Verification

## S5. Own the run

Check free space before building or staging. Use separate build directories
per platform and configuration. Register cleanup for disposable files at
creation, including failure and interruption. Keep requested deliverables
and diagnostic evidence. Confirm cleanup afterwards.

Use an isolated profile, disposable project and virtual MIDI endpoint.
Protect real sessions and devices. Check process identity before stopping
a test instance. Agree on foreground use before taking the desktop. Save
and restore any shared settings and verify restoration.

**Checked by** the build identity, test report, before and after settings
and teardown observations.

## S7. Preserve failures

Use the narrowest suite that exercises the changed behaviour. A missing
test, timeout or skipped dependency is a gap. Retain the first failure.
Stop after a crash, preserve the input and diagnostics, identify the cause
and rerun the affected check after correction. Never relax a threshold
to get a passing result.

Report simulated timing, virtual-device captures and physical measurements
separately. Preserve cold-start outliers and transport discontinuities.
Report unsupported platforms explicitly.

**Checked by** the named tests, negative controls and capture analysis
described in [functional tests](../docs/functional-tests.md).

## S9. Route agent work consistently

Keep four matching root guides and matching project skills under
`.agents`, `.claude`, `.codex` and `.gemini`. Use AGENTS.md and
`.agents/skills` as the editing sources. Document each reusable procedure
once. Keep routes relative to this standalone public checkout.

**Checked by** [check-harness.py](../scripts/check-harness.py) and the
negative tests in [test_harness.py](../tests/test_harness.py).
