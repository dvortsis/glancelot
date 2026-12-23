# D1A handoff: decode tiers

Packet D1A comes as two stacked pull requests. This is part 1, PR 67. Part 2 (PR 69, branch `claude/d1a-fit-first`) switches the ladder on and adds its own section here.

## Part 1: decode tiers behind a switch (PR 67)

- **Branch:** `claude/d1a-decode-tier`. Code and tests as of `2a1b0f2`; what follows it only adds this document. `2a1b0f2` itself changes one test and no product code against `19ebc31`.
- **Base:** `4f2775846c4784236226554d2b0d89fba46438cf` (`main` after batch 5; not stacked).
- **What changes for the user:** nothing. `DecodeLadder::enabled` is false, and one full decode runs per photo as before. One new message exists for a viewer and a decoder of different versions, which happens only in a broken installation.

### What it does

1. `DecodeClient::start` retires a session that is still live, also when it is called from inside the decoded handler.
2. The protocol between viewer and decoder has a version, which is checked before anything else.
3. The decoder accepts `--tier fit --edge <bucket>`, and `--tier full`. It says before it decodes how large the photo is and whether its codec scales. The viewer may raise a Fit to Full in its reply, never the other way round, and checks memory again for the full size.
4. The cache key names the tier and the bucket. A higher tier meets a lower request, and an insert never replaces a higher tier of the same photo.
5. The controller asks for a Fit, shows it, then asks for the Full. Generation, source revision and tier decide whether a result may be shown. `DisplayManager` refuses a lower tier of the same generation too.
6. A Full that fails leaves the Fit on screen with the reason in the status. A Fit that fails goes on to the Full.

### Files

`git diff --name-only 4f27758..2a1b0f2` against the grant:

| Files | Grant |
| --- | --- |
| `src/worker/main.cpp`, `src/app/decode_cache.*`, `src/app/decode_client.*`, decode region of `src/app/viewer_controller.cpp`, `tests/*`, `cmake/DecodeTierTests.cmake`, one include line in `CMakeLists.txt` | packet |
| `include/glancelot/display_manager.hpp`, `include/glancelot/viewer_controller.hpp` | packet, the diffs frozen in the contract |
| `src/app/display_manager.cpp`, `translations/glancelot_en_XA.ts`, Amendment 1 in `docs/contracts/DECODE-TIER.md` | the lead's answers |
| `src/worker/decode_protocol.hpp` | packet (`src/worker/*`); included by the client as well |
| `src/app/decode_ladder.hpp` | **not named in the grant.** A new header with the switch and the rule for when two decodes pay. Without it both would sit in `viewer_controller.cpp`, where a test can't reach them. |

### Test output

Built and run on Windows from a clean configure of `19ebc31` (`decode_tier_tests` again at `2a1b0f2`), offscreen, one program at a time:

```
decode_tier_tests    Totals: 50 passed, 0 failed, 0 skipped, 0 blacklisted, 47698ms
cache_tests          Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 8264ms
decode_client_tests  Totals: 16 passed, 0 failed, 0 skipped, 0 blacklisted, 12383ms
fs_watch_tests       Totals: 82 passed, 0 failed, 0 skipped, 0 blacklisted, 105109ms
late_baseline_tests  Totals: 6 passed, 0 failed, 0 skipped, 0 blacklisted, 2063ms
format_tests         Totals: 94 passed, 0 failed, 0 skipped, 0 blacklisted, 10411ms
```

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
- **A refresh waits until the Full it replaces is gone,** so two decodes of one photo never overlap.
- **The tests set the memory allowance themselves,** through `DecodeLadder::memoryLimit`, so that they don't depend on what else runs on the PC.

### Open questions for the lead

None.

### Known limits and unverified

- **Position of a scaled JPEG.** If the width or height is not a multiple of eight, the Fit is out of place by up to one pixel at the far side (measured: 0.47 pixels for 3997 by 2999 at 2048). Nobody sees it with the ladder off. Part 2 corrects it, and has the test.
- **Merging.** `git merge-tree` against `main` is clean. Conflicts are expected with PR 55 (`CMakeLists.txt`, `viewer_controller.cpp`), PR 58 (`CMakeLists.txt`, `src/worker/main.cpp`) and PR 61 (`src/worker/main.cpp`), and with PRs 24, 27, 66 and 68 in `CMakeLists.txt` only. PR 24 and 27 also conflict in `cmake/ViewerSources.cmake`, and PR 12 in `ui/PhotoGrid.qml`; this branch does not touch either file, so those conflicts come from `main`.
- **Not run:** the full gate, and anything on a hard disk or on a real camera's files. All photos were generated.
