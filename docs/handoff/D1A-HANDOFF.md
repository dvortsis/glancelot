# D1A handoff: decode tiers

Packet D1A comes as two stacked pull requests. This is part 1, PR 67. Part 2 (PR 69, branch `claude/d1a-fit-first`) switches the ladder on and adds its own section here.

## Part 1: decode tiers behind a switch (PR 67)

- **Branch:** `claude/d1a-decode-tier`. Code and tests as of `91ac1f5`; what follows it only adds this document.
- **Base:** `4f2775846c4784236226554d2b0d89fba46438cf` (`main` after batch 5; not stacked). `main` at `55f646d` (batch 6) is merged in as `64cfe66`; see "The merge of `main`".
- **What changes for the user:** nothing. `DecodeLadder::enabled` is false, and one full decode runs per photo as before. One new message exists for a viewer and a decoder of different versions, which happens only in a broken installation.

### What it does

1. `DecodeClient::start` retires a session that is still live, also when it is called from inside the decoded handler.
2. The protocol between viewer and decoder has a version, which is checked before anything else.
3. The decoder accepts `--tier fit --edge <bucket>` and `--tier preview`. The whole photo has no tier argument. It says before it decodes how large the photo is and whether its codec scales. The viewer may raise a Fit to Full in its reply, never the other way round, and checks memory again for the full size.
4. The cache key names the tier and the bucket. A higher tier meets a lower request, and an insert never replaces a higher tier of the same photo.
5. The controller asks for a Fit, shows it, then asks for the Full. Generation, source revision and tier decide whether a result may be shown. `DisplayManager` refuses a lower tier of the same generation too.
6. A Full that fails leaves the Fit on screen with the reason in the status. A Fit that fails goes on to the Full.

### Files

`git diff --name-only 55f646d..91ac1f5` against the grant:

| Files | Grant |
| --- | --- |
| `src/worker/main.cpp`, `src/app/decode_cache.*`, `src/app/decode_client.*`, decode region of `src/app/viewer_controller.cpp`, `tests/*`, `cmake/DecodeTierTests.cmake`, one include line in `CMakeLists.txt` | packet |
| `include/glancelot/display_manager.hpp`, `include/glancelot/viewer_controller.hpp` | packet, the diffs frozen in the contract |
| `src/app/display_manager.cpp`, `translations/glancelot_en_XA.ts`, Amendment 1 in `docs/contracts/DECODE-TIER.md` | the lead's answers |
| `src/worker/decode_protocol.hpp` | packet (`src/worker/*`); included by the client as well |
| `src/app/decode_ladder.hpp` | **not named in the grant.** A new header with the switch and the rule for when two decodes pay. Without it both would sit in `viewer_controller.cpp`, where a test can't reach them. |

### Test output

Built and run on Windows, offscreen, one program at a time: the first at `91ac1f5`, the others at the merge `64cfe66`, after which only a test was added to the first.

```
decode_tier_tests           Totals: 55 passed, 0 failed, 0 skipped, 0 blacklisted, 48684ms
cache_tests                 Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 7853ms
decode_client_tests         Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 12331ms
late_baseline_tests         Totals: 6 passed, 0 failed, 0 skipped, 0 blacklisted, 1786ms
fs_watch_tests              Totals: 82 passed, 0 failed, 0 skipped, 0 blacklisted, 118781ms
format_tests                Totals: 94 passed, 0 failed, 0 skipped, 0 blacklisted, 10249ms
diagnostics_tests           Totals: 125 passed, 0 failed, 0 skipped, 0 blacklisted, 36006ms
own_plugins_tests           Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 30603ms
```

`decode_client_tests` failed once in between: `startFromTheDecodedHandlerLeavesNoWorker` counted the leases a moment before the event loop had given the last one back. It waits for that now.

No baseline failures in these programs. The whole suite was not run here; the hosted `viewer` and `linux-viewer` jobs run it on the pull request.

### Fail-before evidence

Thirteen protections were taken out of the code one at a time. Each time the test program was rebuilt and run, and the code put back:

| Taken out | First test that failed |
| --- | --- |
| A new start ends the live session | `startRetiresALiveSession` |
| Check of the protocol version | `anotherProtocolVersionIsNamed` (two rows) |
| Tier floor of `DisplayManager` | `theOutputNeverGoesDownATier` |
| A refresh waits for the Full it replaces | `aLateBaselineRefreshesWithoutGoingDown` (Fit on screen) |
| Tier named in `probe` | `theClientChecksWhatTheWorkerSays` (another tier) |
| Tier named in `decoded` | `theClientChecksWhatTheWorkerSays` (raised, but still Fit) |
| Decoder: only a Fit may be raised | `theAdmissionMayOnlyRaiseAFit` |
| Decoder: the edge must be a bucket | `onlyTheContractsArgumentsAreARequest` (two rows) |
| The ladder needs a codec that scales | `theLadderPaysOnlyForLargePhotosThatScale` |
| A failed Fit goes on to the Full | `aFailedFitGoesOnToFull` |
| A Full of another size than the Fit's photo is refused | `aFailedFullKeepsTheFit` (another size under the same token) |
| Cache: an insert never goes down | `insertNeverGoesDown` |
| Cache: nothing without a source token | `anotherTokenMissesAndIsReplaced` |

The tier named in `probe` was not noticed at first, because the check of `decoded` caught the same decoder later. The test now also requires that no memory is asked for. These thirteen cover the rules of the contract, not every single assertion; the remaining new assertions (facts of the colour, sizes in `probe`) check values that did not exist before.

### Failure and cancellation cases covered

A step away while the Fit or the Full is decoding, and thirty quick steps; a failing Fit, a failing Full, and both; a decoder of another version; answers with the wrong tier, size or facts; a session replaced from inside its own handler, and output that arrives after its end; a source file that changes between the tiers; a late baseline while the Full runs; the shared decode memory taken by background jobs.

### Numbers

Time from the request to the photo's pixels in the viewer process, with generated photos already in the disk cache and the gate lock held. Medians of 9 in ms, lowest and highest in brackets. These are for the ladder as this part has it, one tier after the other:

| JPEG, view | Today, full | Fit | Full after the Fit |
| --- | --- | --- | --- |
| 24 MP, 4096 | 451 (427-570) | 334 (315-449) | 884 (792-1045) |
| 48 MP, 4096 | 925 (834-991) | 480 (452-553) | 1368 (1300-1620) |
| 12 MP, 2048 | 271 (247-325) | 187 (154-197) | 491 (464-543) |
| 24 MP, 2048 | 493 (452-604) | 203 (170-229) | 698 (601-791) |
| 48 MP, 2048 | 903 (796-968) | 280 (267-353) | 1170 (1046-1363) |

Part 2 shortens the last column, moves the copying of the pixels off the interface thread, and has the numbers from the viewer itself.

### Decisions taken

- **The ladder runs only where it pays:** the codec scales while it decodes (JPEG), and the photo has at least twice the pixels of the Fit. Otherwise the decoder that is already running is told to decode the full photo. The alternative, always two decodes, does the work of a PNG or a small photo twice.
- **Every tier of the photo on screen runs at `Foreground`** (agreed with the lead, Amendment 1). At `Visible` it would stay scaled while two background jobs run.
- **A refresh waits until the decoder before it has ended,** in every case, so two decodes of one photo never overlap. Until the review this held only while a Full was still decoding: a decoder that had just delivered its picture could still be ending (see "After the review").
- **The tests set the memory allowance themselves,** through `DecodeLadder::memoryLimit`, so that they don't depend on what else runs on the PC.

### After the review

`docs/verification/D1A-REVIEW.md` on `claude/review-d1a` asked for changes at `b82a48d`.

| Point | What was done |
| --- | --- |
| B1, `aLateBaselineRefreshesWithoutGoingDown` fails in 8 of 20 runs | **The product was wrong.** The refresh started while the decoder that had delivered the Full was still ending. It now waits for that one too. 8 of 20 runs failed before (the review), 25 of 25 are clean after it, and 60 of 60 on a second round, each a process of its own, while other builds ran on the PC. |
| B2, open acceptance | The list of the whole contract, item by item, is in part 2 (PR 69), where the ladder is on. New here: a result that comes twice (`aResultThatComesTwiceIsDropped`). |
| 1, a refusal reaches a session started meanwhile | Fixed. `aRefusalNeverReachesTheSessionStartedMeanwhile` |
| 2, 3 and 4, only with the ladder on | Part 2 |
| 5, arguments of the decoder | Corrected above |
| 6, a late baseline spares a photo too large for the cache a second decode | True, and meant so. It is the one difference with the ladder off, besides the wait in B1. |
| 7, checks that no test noticed | `final` and the size of a Full: new rows of `theClientChecksWhatTheWorkerSays`. The others are in part 2. |
| 8, a Fit with its sides swapped | Refused now: the picture must have the sides that the probe named. New rows. |
| 9, a line that is a JSON array | An invalid response now. `aLineThatIsNoObjectIsRejected` |
| 10, a Fit that is published again | Part 2 |

B1 also has a test that doesn't depend on luck now: in `aRefreshWaitsForADecoderThatHasDelivered` the old decoder has delivered its picture and lives on. It fails without the fix, and passed 15 of 15 times with it.

### The merge of `main`

`64cfe66` merges `main` at `55f646d`. Two files conflicted:

- `CMakeLists.txt`: both include lines are kept.
- `src/worker/main.cpp`: this branch's decoder is kept. In its new `main()`, `diagnostics::Session` comes before the `QCoreApplication`, and `setLibraryPaths` right after it. These two lines and their includes are all that `main` had changed in the file.

Each line was taken out once, and the decoder rebuilt:

| Taken out | First test that failed |
| --- | --- |
| `diagnostics::Session` | `theAppAndTheDecoderAreCovered` in `tests/diagnostics_tests.cpp` (all 5 rows of the decoder) |
| `setLibraryPaths` | `decoder` in `tests/own_plugins_tests.cpp` (3 failures) |

### Open questions for the lead

None.

### Known limits and unverified

- **A file that hangs.** The refresh starts when the old decoder has ended, and Windows ends a process only when its read is over. On a network drive that doesn't answer, the refresh waits as long as that takes.
- **Position of a scaled JPEG.** If the width or height is not a multiple of eight, the Fit is out of place by up to one pixel at the far side (measured: 0.47 pixels for 3997 by 2999 at 2048). Nobody sees it with the ladder off. Part 2 corrects it, and has the test.
- **Merging.** PR 55 lands before this one and conflicts in `CMakeLists.txt` and `viewer_controller.cpp`, so `main` has to be merged once more.
- **Not run:** the full gate, and anything on a hard disk or on a real camera's files. All photos were generated.
