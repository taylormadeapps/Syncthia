# Maintaining the agent harness

Start at [AGENTS.md](../AGENTS.md). Each route points to a self-contained
project skill under `.agents/skills`. Matching guides and skill trees serve
Claude, Codex and Gemini. A fresh standalone checkout contains the commands,
tests and policies. No private parent checkout is required.

Edit the [constitution](../constitution.md) and the affected chapter first
when a rule changes. Keep existing rule IDs and the index aligned. Edit
AGENTS.md and the relevant source skill. Review any local edits in the
mirrors before synchronising them. From the repository root run the following.

```sh
python3 -B scripts/check-harness.py --sync
python3 -B scripts/check-harness.py
python3 -B -m unittest discover -s tests -p 'test_*.py'
```

The first command writes the three mirrors. It leaves obsolete entries in
place and reports any extra files so they can be reviewed. Without
`--sync` the checker is read-only. The standard-library tests use disposable
fixtures to exercise broken links, conflicting rules, version drift, malformed
captures and incorrect release assets. Add new rule and skill names to the
checker when the intended inventory changes.

Use [functional tests](functional-tests.md) to exercise the actual build and
[release checks](releases.md) for packaged files. The agent skills describe
when to use each path and which evidence to report. Automated tests run
without a GitHub token or Apple signing material.
