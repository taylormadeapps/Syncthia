---
name: syncthia-release
description: Check Syncthia release assets, produce SHA256SUMS or manage an explicitly authorised GitHub release for an existing X.Y.Z tag.
---

Use [delivery](../../../Constitution/delivery.md) and [releases](../../../docs/releases.md). Identify the requested repository, reviewed commit, remote tag and platforms. Compare history, functional reports and installer test results with the exact candidate. Resolve any disagreement before proceeding.

Run `python3 -B scripts/release.py prepare --tag "$tag" --assets "$assets"` for local verification and checksums. Review the resulting set. Never include source archives from a development build, test fixtures, diagnostics or signing inputs.

Check the remote before a write. Only create a draft or publish with the operator's specific approval for that action. Do not replace an existing release. Reconcile the remote after any uncertain response. Download the intended assets into a fresh directory and compare them to the local set with the documented verification command. Report what is actually live and what is still pending.
