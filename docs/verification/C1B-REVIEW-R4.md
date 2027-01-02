# C1B review, round 4: the third fixes for ratings in sidecars

**Verdict: APPROVED** (December 30, 2026), by reading. It has to compile and pass its queued runs before it can be merged.

| | |
| --- | --- |
| Pull request | 131, branch `claude/c1b` |
| Reviewed | `git diff aea7322fef9bd9100fa9d449b087e55b631d3cb1 8635ffdaee95728161adcd188ec480fb7fb2bd39`: 2 commits, 6 files |
| Earlier reviews | `C1B-REVIEW.md`, `C1B-REVIEW-R2.md`, `C1B-REVIEW-R3.md` |
| How | By a fresh reviewer. Nothing was built or run for this round |

Nothing blocks. Two findings that don't block were sent to the lead. The line numbers are those of `8635ffda`.

## Finding A of round 3: closed

A write that waits now holds back every later write that could share a sidecar with any of its photos, also with those it has already written (`src/app/sidecar_service.cpp:533` and `546`).

- **Order:** before a write begins, each waiting write that it could share a sidecar with is finished. So no two waiting writes share one, and the results of a photo come in the order of the calls. This also holds for three writes where the third touches the first two.
- **Every way to end** (the sidecar is saved, stays empty, is refused, or the app closes) goes through the same `finish()`, and each write is taken out of the list first. So there is one result for each write, never none and never two.
- **`pendingEdit()`** joins the edits in the order of the calls, and the older one goes with its own result. The newer mark shows all the time.
- **The two promises** in `src/app/sidecar_service.hpp` (lines 48 and 101-103) are true again for what this app writes.
- **No endless wait:** a write waits for its own moment only, two seconds in the app. Marks that need several such writes wait for one after the other.
- **Cost:** the names are collected once, and only for a write that waits. The search is linear in the photos of the new write, for each write that waits.

## The other changes

- **`mutation_journal.cpp:121-137`:** the first reason is kept when the second attempt fails too. If the file is in use again by then, that newer reason is given, which is right.
- **`sidecar_server.hpp:137-151`:** a trial edit that is refused proves nothing. The case that can be missed is named in the handoff (decision 19).
- **`sidecar_service.cpp:683` and `732`:** a rejection that the worker fails says so, and a stop still counts as cancelled.
- **`add()`, `sidecar_service.cpp:425`:** stars, flag and label were gone through for the own and the shared sidecar. The result of a write, a read and the grid's overlay all use this one function, so the three agree with each other.

## Tests

- By reading, each new test fails without its change. All waits have 60 seconds. The one short wait asserts that nothing happens, and is marked. All files are in a `QTemporaryDir`.
- The six patches with deliberate faults apply to this head, and the ones for the new tests break what those tests check.
- In run b, two faults touch the names that `concerns()` compares. The two rows with the RAW show that the new list matters. The two rows with the JPEG would fail from either fault, and the table rightly doesn't claim them.
- `aWriteThatIsPartlyDoneComesFirst` covers a waiting write that succeeds. One that gives up or is cancelled takes the same path and was only read.

## Handoff

What it says about the code is right, and the grant check lists all files. Two parts are still open: the table of deliberate faults and the output of the runs. Both have to be filled in, and the row "State" updated, before the merge.

## Unverified

- That it compiles, on Linux and with MSVC. By reading, nothing was found that shouldn't.
- All test results of this head, and that the deliberate faults are really caught.
- Everything on Windows. The row for a long path is known to wait for `main`.
- As before: real sidecars from other programs, network drives, full disks, and the time for one key press.

## d4bb6c58

**Still APPROVED**, by reading (December 30, 2026). Looked at: `git diff 8635ffdaee95728161adcd188ec480fb7fb2bd39 d4bb6c589d608c45314b4f2e6fee25cb461b312c`, 2 commits and 3 files, by the same reviewer. The line numbers are those of `d4bb6c58`. Nothing is open from the notes to the lead.

- **Which stars count beside a rejection** (`src/app/sidecar_service.cpp:438` and `719-742`): both rules do what decisions 5 and 6 of the handoff say. Results, reads and the grid's overlay still share `add()`. Only pairs with a rejection in at least one of the two sidecars are touched. All others mean the same as before.
- **`aRejectionInOnlyOneSidecar`:** by reading, each row passes, and fails without its rule. The rating is checked through the grid's own loader.
- **`aWriteThatIsPartlyDoneCanEndEarly`** covers the two ends that round 4 had only read: the write gives up, and the app closes. By reading, both rows pass on this code. They don't depend on how fast the machine is: a slow one could only make the first row check less.
- **Compiling:** nothing found by reading that shouldn't, also with MSVC.
- **Deliberate faults:** the updated patches apply to this head, and each new row has one that it should catch.
- **Still open before the merge:** the runs, and with them the table of faults and the test output in the handoff. The section "Unverified" above holds for this head too.
