# Syncthia agent guide

Start with the [engineering agreement](constitution.md) and its
[working agreement](Constitution/working-agreement.md). Work from this
repository root. All procedures below are local until a specific external
action is approved.

| Task | Procedure |
| --- | --- |
| Read the product and scope a change | [README](README.md) and [product contracts](Constitution/product.md) |
| Build for Apple silicon, Windows x64 or Windows ARM64 | [syncthia-build](.agents/skills/syncthia-build/SKILL.md) |
| Test clock timing, MIDI or service behaviour | [syncthia-test](.agents/skills/syncthia-test/SKILL.md) |
| Measure a real Audacity session | [syncthia-test-host](.agents/skills/syncthia-test-host/SKILL.md) |
| Verify packaging, upgrades and removal | [syncthia-test-installers](.agents/skills/syncthia-test-installers/SKILL.md) |
| Change the version and history | [syncthia-version](.agents/skills/syncthia-version/SKILL.md) |
| Prepare a signed Mac or unsigned Windows installer | [syncthia-package](.agents/skills/syncthia-package/SKILL.md) |
| Verify or deliver GitHub release assets | [syncthia-release](.agents/skills/syncthia-release/SKILL.md) |
| Maintain agent instructions or checks | [Verification](Constitution/verification.md) and [harness maintenance](docs/harness.md) |

1. Inspect `git status --short --branch`, `git diff` and `git diff --cached`.
   Preserve other work. Agree on material changes to timing, routing, UI,
   privacy or release scope. Keep platform work within its confirmed target.
2. Commit or push only with explicit operator approval for that change.
   Follow [S4](Constitution/working-agreement.md) for other Git writes,
   signing, notarisation, uploading and publication.
3. The operator sends email. Only an explicit override for a specific message
   at the time of sending permits an exception.
4. Confirm semantic tools use the actual build before C++ edits. Preserve
   direct native transport signals, the ready worker, stable device selection
   and settings. Verify UI work in the host.
5. Check disk space, scope scratch cleanup, protect real DAW sessions and
   restore shared state. Stop on crashes and diagnose the first failure.
6. Test the changed entry points. Report exactly what ran, what failed,
   the build and host used and what still needs hardware or platform proof.
   Update the owning docs and [history](HISTORY.md) with the change.

Run `python3 -B scripts/check-harness.py` after changing the agent guides,
skills, policy, navigation or version. Follow [delivery](Constitution/delivery.md)
before packaging or publishing.
