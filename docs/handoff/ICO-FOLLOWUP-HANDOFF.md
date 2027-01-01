# ICO-FOLLOWUP handoff

**The code is complete. Nothing has been compiled or run yet:** three runs wait in the line of the Linux test machine ("Runs").

- **Branch:** `claude/ico-followup`, PR [dvortsis/glancelot#169](https://github.com/dvortsis/glancelot/pull/169), a draft
- **Base:** `main` at `bc77769a61` (`git merge-base origin/main HEAD`)
- **Code tip:** `c8c4cef190e0d3d3c54b5a7741a5f99e5f984e8d`. Later commits change only this document
- **Session:** local subagent of the lead. Nothing was built or run on the PC except `pr_guard.py`

## What changed

An icon file holds the same picture in several sizes, and Glancelot shows the largest. A PNG picture of 400 by 300 whose header says 8 by 300 because of damage counted as a small one, and the icon opened with a smaller picture.

| File | Change |
| --- | --- |
| `src/worker/icon_picture.hpp` | `pngHeaderIsWhole()`: the header chunk is 13 bytes long, is an `IHDR`, and its checksum is right. It reads 33 of the 40 bytes that `iconHeader()` gets anyway. Without that, the picture has no size, and the file is refused |
| `src/worker/main.cpp` | One line: the refusal after `selectFormat()` goes through `failDecode()`, which compares the file's revision first. The text is the same |
| `tests/format_tests.cpp`, `tests/decode_tier_tests.cpp` | Tests, below |
| `docs/WORK-QUEUE.yaml` | State of the own row |

All of these files are in the grant. `picture_reader.hpp` and `format-fixtures.json` needed no change.

Nothing new is allocated, and no size from the file is used before the check. The largest cost is 1,024 checksums of 17 bytes.

## What the user sees

| File | Before | Now |
| --- | --- | --- |
| The largest picture's header is damaged | A smaller picture, or an error, depending on which byte | The error |
| A smaller picture's header is damaged | The largest picture | The error |
| The largest picture is a damaged bitmap | No checksum exists, so this is as before | The same |
| The icon is replaced while its pictures are looked at | "This file isn't a photo Glancelot can read" | Tried again as a file that changed |

The error is the one that other damaged icons get: "This file isn't a photo Glancelot can read. It may be damaged, or its name may have the wrong extension."

For one kind of file the words change. A largest picture with a damaged header that still counted as the largest got as far as decoding, and the message was "This photo is damaged or incomplete. Try another copy of the file." It now gets the one above.

## Tests

| Test | What it shows | On `main` |
| --- | --- | --- |
| `testDamagedIcon`, 3 new rows | The decoder, the thumbnail, the reading functions and the information panel refuse a largest picture that says it is 8 wide, a smaller one with a wrong width, and a smaller one with a wrong length of its header | Should fail: each opens at 64 by 64 |
| `testIconWithDamagedHeader` | Each of the first 33 bytes of a PNG picture, changed in three ways, for the largest and for a smaller picture, first and last in the file | Should fail |
| `testIconReplacedWhileItIsRead` | Two pictures change places in a file whose directory stays the same, after each possible number of reads (a counting device, no timing). The larger one is shown or none; a change just before the last read is refused | **Guard row:** the check was there, without a test |
| `testIconLargerThanItsDirectoryCanSay`, changed | 30000 by 30000 with a right checksum gives exactly the 256 MiB message. Before, any error would do, and the wrong checksum caused it | **Guard row** |
| `aLargeIconIsRaisedToFullDetail` (icon, cursor) | The first step is 1024 by 768. Raised, it is the whole picture of 1600 by 1200, pixel by pixel | **Guard row** |

The guard rows pass on `main`, so each has a fault of its own.

## Fail-before evidence

One patch puts in four faults:

| Fault | Should turn red |
| --- | --- |
| The header's length and checksum aren't checked (the fix taken away) | `testDamagedIcon` (the 3 new rows), `testIconWithDamagedHeader` |
| The chosen picture's header isn't compared again, only that all its bytes came | `testIconReplacedWhileItIsRead` |
| No limit of 256 MiB before the size is announced | `testIconLargerThanItsDirectoryCanSay`, and the older `testBitmapOverSizeLimit` |
| A raised first step keeps its small size | `aLargeIconIsRaisedToFullDetail` (2 rows), and the older `theAdmissionMayOnlyRaiseAFit` |

These are expectations. The results follow when the run has ended.

## Runs

All on the Linux test machine, at the code tip, at an ordinary place in the line:

| Run | Content | Result |
| --- | --- | --- |
| `compile` | The decoder and the nine changed or dependent test programs | Waiting |
| Normal | `format`, `decode_tier`, `format_fixtures`, `format_gaps`, `gif_clear_pixels`, `metadata`, `reader_limits`, `thumbnails`, `fs_watch` | Waiting |
| `fault` | `format`, and three functions of `decode_tier`, with the four faults | Waiting; it has to fail |

`pr_guard.py`: `code=True, 0 error(s)`.

## Decisions taken

- **A damaged header refuses the whole icon, also when it belongs to a smaller picture.** The size in such a header means nothing, so that picture could be the largest. This is the rule that already holds for a picture that doesn't say its size. Alternative: believe the size in the file's directory instead. It is often wrong and ends at 256, and the icon could again open blurred without a word.
- **The length in front of the header is checked too.** The checksum doesn't cover it.
- **The revision is compared before a file is called unreadable.** An icon with a damaged header used to fail after that comparison in most cases, and now fails earlier. Without this line, an icon that is being saved would count as damaged and not be tried again (lesson `changed-while-read`). The line serves every file that no reader takes, not only icons: one that was replaced meanwhile is tried again, and the others get the same message as before.
- **Its own checksum function in eight lines.** The decoder doesn't link zlib itself, and root CMake isn't in the grant.

## Unverified

- Everything above until the runs have ended. Windows: nothing has been compiled there.
- No test reaches the changed line in `main.cpp` with a file that changes: nothing outside the process shows when the decoder is between its two looks at the revision, and a test by time isn't allowed. `aDamagedFileIsNotAnUnknownOne` covers files that stay the same.
- Real icons with a wrong checksum in a smaller picture, which opened before. None is known here. Only generated pictures were used.

## Open questions for the lead

1. `docs/SUPPORTED-CAPABILITIES.md`, line 98, isn't in the grant. It is still right, but could be clearer: "If that picture is damaged, or one of the pictures has a damaged header or doesn't say how large it is, the file doesn't open (`FormatTests::testDamagedIcon`, `FormatTests::testIconWithDamagedHeader`, `FormatTests::testCutShortIcon`)."
