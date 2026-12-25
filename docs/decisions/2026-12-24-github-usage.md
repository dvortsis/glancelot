# Use fewer GitHub machines

Date: December 24, 2026. Asked for by the user, because the account's hosted machines are shared with other projects.

## What was measured

In the 48 hours before the change, this repository used about 10,700 minutes of hosted machines. `viewer` (142 runs, 40 minutes on average) and `linux-viewer` (138 runs, 29 minutes) made up 91 % of it. About 2,000 minutes went into runs that were cancelled, and about 1,200 into testing `main` again after a merge.

## Decision

| Where | Before | Now |
| --- | --- | --- |
| Draft pull request | every job on every push | `guard`, `core` and, when needed, `fuzz-smoke` |
| Ready pull request | every job on every push | the same as before |
| `main` after a merge | every job | `guard` and `core`; the whole suite every Sunday |
| `hosted-windows (advisory)` | with every full gate | only on request (`-f hosted=true`) |

A pull request is marked ready once per round, when its code is complete, and goes back to draft before more work is pushed.

## What does not change

Every head that is merged and changes code still needs a green `viewer` and `linux-viewer` (through `ci-ok`; the `ci-known-red` exception in `AGENTS.md` stays), a review and the full gate. `ci-ok` is red on a draft with code, so it can't be merged. A merge that needs the full gate also needs a head that contains the code of `main`, so `main` holds what was tested. Pull requests that change only CI tooling are not checked for that, as before.

## Cost

Between Sundays, `main` has no fresh result of the long jobs. When one is needed, for example to show that a failure is also red on `main`, start it by hand: `gh workflow run build.yml --ref main -f suite=true`. The same run fills `main`'s caches after a change of the Qt or TIFF source versions.

A Linux or Windows fault that the targeted local tests miss shows up when the pull request is marked ready, not after each push.
