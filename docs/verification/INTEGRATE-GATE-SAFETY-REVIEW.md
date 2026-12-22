# Integration review: PR 34, the gate, SAFETY-01, EN-12 and folder tree batch

- **Verdict: APPROVED** (no findings)
- **Scope:** the merges only. The four packets have their own reviews, listed below. This review read the merges and built nothing; the full gate is recorded separately.
- **Reviewer:** the Opus subagent that reviewed PR 35. It implemented none of the four packets and did not make this batch.
- **Reviewed head:** `af4b1a3cbfb056d0fec4a58e88cb60c3ab6af307` (`lead/integrate-gate-safety`)
- **Base:** `aba84eb3d82b094ea78ea6cea0f52b8b4cfd68b7` (`main`)

## The conflict resolution (`e89400e`) is correct

PRs 32 and 33 each added one include on the same line of root `CMakeLists.txt`. I repeated the merge with `git merge-tree --write-tree` and compared its result with the committed tree. The only difference is that the three conflict-marker lines are gone:

```
   include(cmake/StackConfirmTests.cmake)
-<<<<<<< e89400e^1
   include(cmake/SafetyTests.cmake) # SAFETY-01
-=======
   include(cmake/En12Tests.cmake) # EN-12 (lead grant)
->>>>>>> e89400e^2
   glancelot_attach_recovery_consumers()
```

- Both includes are kept, inside the `GLANCELOT_BUILD_VIEWER` block and before `glancelot_attach_recovery_consumers()`, as on each branch.
- The order does not matter. The two files define different targets and tests, neither uses anything from the other, and no target or test name in the CMake files is defined twice.

## The other three merges are clean

For each, the tree Git produces by itself is identical to the committed tree, so nothing was added by hand.

| Merge | PR | Merged head | Tree, automatic and committed | Packet review |
| --- | --- | --- | --- | --- |
| `be6cd67` | 31 | `e217834b237e3d4a362d5f351c650f7e9e5cb97c` | `f1513dd1d670bff52d5a7e25e3615351e277f4d7` | `GATE-PORTABLE-REVIEW.md` on `claude/review-gate-portable` |
| `8a5c9a2` | 32 | `81de078c7dbe2de57c15434b0d6a11c4eefdb250` | `76d1c469d23fc671359764414a1c922da1e6c1a6` | `SAFETY-01-REVIEW.md` on `claude/review-safety-01` |
| `e89400e` | 33 | `0bc7dbed8543f60f4ba23975ff926580d66e0b6e` | conflict, see above | `EN-12-REVIEW.md` on `claude/review-en-12` |
| `af4b1a3` | 35 | `3cd8831d6eeacdfdcd2d98e67a463a1a7867b0dd` | `e6a93191bfae3bf98d8f513c08087c61e1cfd6d8` | `FOLDER-TREE-LOCAL-REVIEW.md` on `claude/review-folder-tree` |

- The first-parent line from `main` holds these four merges and no other commit.
- Each merged head is the current head of its PR and has a `fresh-review` success status.
- `main` was still `aba84eb` at the time of review, so this head lacks nothing from it.
