# B1-REVIEW-R3: round 3 of PR 16

**Status: IN PROGRESS. There is no verdict yet.** Everything below is from reading only. No probe, test or mutation of this review has run: the builds were queued behind a full gate, then stopped by a restart.

- **Reviewing:** `git diff b316ced..7fd7739` on `claude/b1-asset-ui`, with the code it touches.
- **Read so far:** the diff, B1-REVIEW-R2, the round 3 handoff and fail-before record, ASSET-GROUP, and the same functions on `main`.

## Candidate findings, each to be confirmed by a probe

| # | Where | What |
| --- | --- | --- |
| C-1 | `src/app/copy_move_service.cpp:1449`, `:1476-1477` | A move that copies takes the source's size before reading and never looks at the source again before `QFile::remove(src)`. An edit of the same size during the copy, or an append while the copy is synced, would be deleted with the source. Possible data loss; it predates B1 |
| C-2 | `src/app/copy_move_service.cpp:1240` | `entryInfoList` can't report an error, so a folder that can't be listed would be copied as an empty folder and reported as a clean success. The implementer lists this as open question 5; it predates B1 |
| C-3 | `src/app/copy_move_service.cpp:1177`, `:1252` | Junctions inside a folder moved file by file, live, dangling and unlistable: behaviour to be compared with `main` |

## Still to run

Windows probes on this head and on `main`, the four targeted test targets, nine mutations, and the service tests in WSL.
