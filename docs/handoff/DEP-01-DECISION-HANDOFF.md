# DEP-01-DECISION handoff

Docs only. Branch `lead/dep-01-decision`, base `abf09e9`. The tip is the head of its pull request. No build and no `ctest` run: nothing here reaches a compiler.

**Changed:** `docs/decisions/2026-12-22-xmp-engine-and-qt-line.md` (new), `docs/DEP-DECISIONS.md`, the critical-path notes in `docs/audit/2026-12-21/REMEDIATION_ROADMAP.md`, this row in `docs/WORK-QUEUE.yaml`, this file.

## Acceptance

| Clause | Result |
| --- | --- |
| The decision file exists | Yes |
| `docs/DEP-DECISIONS.md` marks DEP-01 decided and links it | Yes, in the header, the summary table, the DEP-01 section and section 4 |
| The roadmap's critical-path note reads "DEP-01 decision, then C1" | Yes, in the December 21 roadmap, which is the current plan. The December 17 roadmap is an audit record and is unchanged |
| No 1.0 row names DEP-16 in `depends` or `outcome` | One match, and it is this row: its outcome says that DEP-16 is deferred. No other row matches. Checked with a script that reads every row's two fields |

## Decisions taken

- The rules under "Security-patch posture" are new text. The row asked for a posture without giving one. They reuse rule 8 of `docs/DEP-DECISIONS.md`.
- The fallback to Exiv2 stays in the design text, with a note that it needs a new decision, because it would add a library to 1.0.

## Open questions for the lead

1. The December 17 audit assumed that open-source Qt 6.8 releases ended at 6.8.3. They did not: 6.8.4 to 6.8.6 are published as source only. Does "6.8.3 for 1.0" stand with that known? This record says yes, because 6.8.3 is the newest one with prebuilt packages.
2. Who goes through the published 6.8 patches before the release, and in which row? F6 looks right, but its text does not mention it.

## Unverified

Which of the published Qt patches matter to Glancelot. Nobody has assessed that.
