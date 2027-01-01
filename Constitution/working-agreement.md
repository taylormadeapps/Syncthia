# Working agreement

## S0. Resolve material ambiguity

Start with the musician’s task. Describe the intended result and what could
break. Distinguish a discussion from an implementation request. If a decision
changes behaviour, privacy, licensing or platform scope, give the operator
the evidence and a recommendation before changing the affected part.
Continue work independent of that choice. Keep settled requirements intact.

**Checked by** reviewing the intended outcome, file owners, staged and
unstaged diffs, and untracked files against the final report.

## S4. Keep authority with the operator

Commit or push only with explicit operator approval for that change.
Obtain specific authority before writing Git history, changing visibility,
tagging, using signing identities, uploading to Apple, creating a GitHub
draft or publishing assets. Check the intended remote and version before
each external action. Approval for one action does not grant the next.
The operator sends email. Only an explicit override for a specific message
at the time of sending permits an exception.

Keep credentials, signing identities, private source, local machine data,
capture files and unreleased binaries out of public changes. Preserve existing
work. Inspect the exact file list before staging or sharing anything.

**Checked by** the operator’s instruction for the action, the repository
state, a review of the selected files and the read-only harness checker.
