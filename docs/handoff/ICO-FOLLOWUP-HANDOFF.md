# ICO-FOLLOWUP handoff

**The code is complete. The first version was built on Linux; the version after the review hasn't been compiled yet, and no test has run.** Three runs are queued on the Linux test machine ("Runs").

- **Branch:** `claude/ico-followup`, PR [dvortsis/glancelot#169](https://github.com/dvortsis/glancelot/pull/169), a draft
- **Base:** `main` at `bc77769a61` (`git merge-base origin/main HEAD`)
- **Code:** `c8c4cef1`, which the review read, then `2ddcac199c6ef1b225eb2cce147887ea52704ea8`. The other commits change only this document
- **Review:** `docs/verification/ICO-FOLLOWUP-REVIEW.md` on `claude/review-ico`. For the second round: `git diff 117e62d7 <tip>`
- **Session:** local subagent of the lead. Nothing was built or run on the PC except `pr_guard.py` and `check_capabilities.py`

## What changed

An icon file holds the same picture in several sizes, and Glancelot shows the largest. A PNG picture of 400 by 300 whose header says 8 by 300 because of damage counted as a small one, and the icon opened with a smaller picture.

| File | Change |
| --- | --- |
| `src/worker/icon_picture.hpp` | `pngHeaderIsWhole()`: the header chunk is 13 bytes long, is an `IHDR`, and its checksum is right. It reads 33 of the 40 bytes that were read anyway. `largestIconPicture()` passes over a PNG with a damaged header if the directory lists it as smaller than the largest whole picture, and refuses the file otherwise |
| `src/worker/main.cpp` | One line: the refusal after `selectFormat()` goes through `failDecode()`, which compares the file's revision first. The text is the same |
| `docs/SUPPORTED-CAPABILITIES.md` | One sentence about icons |
| `tests/format_tests.cpp`, `tests/decode_tier_tests.cpp` | Tests, below |
| `docs/WORK-QUEUE.yaml` | State of the own row |

All of these files are in the grant. Nothing new is allocated, and no size from a damaged header is used. The photo in both steps, the thumbnail, the information panel and the animation check all go through `selectFormat()`, so they take the same picture.

## What the user sees

| File | `main` | Now |
| --- | --- | --- |
| The largest picture's header is damaged | A smaller picture, or an error, depending on which byte | The error |
| A PNG with a damaged header that the directory lists as smaller than the largest whole picture | The largest picture, if the damage is in its size, colours or checksum | The largest picture |
| The same, listed with the same size, a larger one, or 0 (256 or more) | Depends on the byte | The error |
| All pictures are damaged | An error | The error |
| The largest picture is a damaged bitmap | No checksum exists | The same as before |
| The icon is replaced before the decoder knows what it is | "This file isn't a photo Glancelot can read" | Tried again as a file that changed |

The error is the one that other damaged icons get: "This file isn't a photo Glancelot can read. It may be damaged, or its name may have the wrong extension."

For one kind of file the words change. A largest picture with a damaged header that still counted as the largest got as far as decoding, and the message was "This photo is damaged or incomplete. Try another copy of the file." It now gets the one above.

## Tests

| Test | What it shows | On `main` |
| --- | --- | --- |
| `testDamagedIcon`, 4 new rows | The decoder, the thumbnail, the reading functions and the information panel refuse: the largest one damaged; a damaged one listed as large as the whole one; one listed as 256 or more beside a whole 400 by 300; all damaged | Should fail; the last row only by its message |
| `testIconWithDamagedHeader`, 5 rows | Each of the first 33 bytes of a PNG picture, changed in three ways, first and last in the file. Listed as the largest, the file is refused. Listed as a smaller one, the largest whole picture is taken | `length`, `size and colours`, `checksum` and `kind` should fail; `signature` is a guard row |
| `testIconWithDamagedSmallerPicture` | A whole 256 by 256 (0 in the directory) and a damaged 16 by 16, in both orders: right size and colours in both steps, the thumbnail and the reading functions; right size in the information panel; no animation | **Guard row:** it opens on `main` too |
| `testIconReplacedWhileItIsRead` | Two pictures change places in a file whose directory stays the same, after each possible number of reads (a counting device, no timing). The larger one is taken or none | **Guard row** |
| `testIconLargerThanItsDirectoryCanSay`, changed | 30000 by 30000 with a right checksum gives exactly the 256 MiB message. Before, any error would do, and the wrong checksum caused it | **Guard row** |
| `aLargeIconIsRaisedToFullDetail` (icon, cursor) | The first step is 1024 by 768. Raised, it is the whole picture of 1600 by 1200, pixel by pixel | **Guard row** |
| `aFileReplacedWhileItsFormatIsReadCanPass` (replaced, the same) | The change in `main.cpp`. The decoder opens a named pipe, which holds it until the test has the other end. Only then is the file replaced, so nothing depends on time | `replaced` should fail; `the same` is a guard row. Skipped on Windows |

## Faults

Each guard row except the signature and `the same` has a fault. Two patches, because the second set of faults can't be seen without the checks that the first one takes away.

| Patch | Fault | Should turn red |
| --- | --- | --- |
| `fault1` | The length of the header isn't checked | `testIconWithDamagedHeader(length)` |
| `fault1` | The checksum isn't checked | `testIconWithDamagedHeader(size and colours)` and `(checksum)`, and the 4 new rows of `testDamagedIcon` |
| `fault1` | The chosen picture's header isn't compared again, only that all its bytes came | `testIconReplacedWhileItIsRead` |
| `fault1` | No limit of 256 MiB before the size is announced | `testIconLargerThanItsDirectoryCanSay`, and the older `testBitmapOverSizeLimit` |
| `fault1` | A raised first step keeps its small size | `aLargeIconIsRaisedToFullDetail` (2 rows), and the older `theAdmissionMayOnlyRaiseAFit` |
| `fault1` | `failDecode()` is `fail()` again | `aFileReplacedWhileItsFormatIsReadCanPass(replaced)` |
| `fault2` | 0 in the directory is read as 256 exactly | `testDamagedIcon(PNG: damaged, listed as 256 or more)` |
| `fault2` | The same size is passed over too | `testDamagedIcon(PNG: damaged, listed as large as the whole one)` |
| `fault2` | The sizes are compared while the pictures are read, not at the end, so the order decides | `testIconWithDamagedSmallerPicture`, and `testIconWithDamagedHeader` except `signature` |

These are expectations. The results follow when the runs have ended.

## Runs

| Run on the Linux test machine | Content | Result |
| --- | --- | --- |
| Compile, at `c8c4cef1` | The decoder and nine test programs | Built |
| Normal, at the tip | `format`, `decode_tier`, `format_fixtures`, `format_gaps`, `gif_clear_pixels`, `metadata`, `reader_limits`, `thumbnails`, `fs_watch`, `diagnostics` | Waiting |
| `fault1`, at the tip | `format`, and four functions of `decode_tier` | Waiting; it has to fail |
| `fault2`, at the tip | `format` | Waiting; it has to fail |

`pr_guard.py`: `code=True, 0 error(s)`. `check_capabilities.py`: the page matches, 45 variants.

## Decisions taken

- **A damaged small picture doesn't take away a good large one** (the lead's decision after the review, D-1). Before, any damaged header refused the whole icon. What is left: a file with two faults, a damaged header and a directory that lists the largest picture as a small one, opens with a smaller picture.
- **A side of 0 in the directory means "any size", even if the other side is small.** Beside a whole picture of 400 by 300, a damaged one listed as 0 could still be larger.
- **A picture whose PNG signature is damaged still refuses the file,** as on `main`. Nothing says any more that it is a PNG with a checksum, and the rule for a picture that doesn't say its size holds.
- **The length in front of the header is checked too.** The checksum doesn't cover it.
- **The revision is compared before a file is called unreadable.** An icon with a damaged header used to fail after that comparison in most cases, and now fails earlier (lesson `changed-while-read`). The line serves every file that no reader takes, not only icons.
- **Its own checksum function in eight lines.** The decoder doesn't link zlib itself, and root CMake isn't in the grant.

## Unverified

- Every test result, until the runs have ended. On Windows nothing has been compiled, and `aFileReplacedWhileItsFormatIsReadCanPass` is skipped there.
- Real icons with a wrong checksum. None is known here. Only generated pictures were used.

## Open questions for the lead

None. The row's outcome in the queue is the lead's. Proposed: "A damaged PNG header inside an icon gives an error if that picture could be the largest; a damaged smaller one doesn't matter."
