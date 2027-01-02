# Batch 27: the join

Branch `lead/integrate-27`, PR 201 (draft), on `lead/integrate-26` at `ae5d83d2`. Merged in this order, each with `--no-ff`:

| What | Tip | Merge |
|---|---|---|
| `lead/integrate-25` | its tip then | `8824c9a4` |
| Keys and clipboard (PR 191) | `c32113b3` | `a3d696a9` |
| Kept marks (PR 192) | `5c46270d` | `019628a2` |
| Ratings files (PR 195) | `28c9572d` | `41e1e333` |
| Clear words, presets, Adobe RGB, incomplete photos (PR 196) | `2aab2a45` | `0b96b18c` |
| `lead/integrate-25` once more | `e8fba10f` | `22ca324f`, no conflict |

The packets have their own reviews. This lists what was written for the join, for the reviewer. Where only include lines, lists or tables of both sides stand one after the other, nothing is listed.

**Nothing has been compiled or run yet**, neither the packets' tips nor this head. All of it was read against the joined code.

## Keys with batch 26

| Place | What both sides wanted | Now |
|---|---|---|
| `src/worker/main.cpp`, start of `main()` | Both begin here | The line of keys first, then `showOnlineOnlyFiles()` |
| `ui/HeldStep.qml`, `arrived()`; `src/app/recovery_ux.hpp`, `downloads`; `viewer_controller.cpp`, its facts and `contentIsOnline()` | A held key waits until each photo is shown; a photo that is only online is downloaded after a rest of 0.6 seconds | Found without a conflict: a held key would have stopped at the first such photo and downloaded it. Now it goes by, in the photo view and in a comparison, and only where the person stops is downloaded. `viewer.recovery.downloads` says that the wait or the download is on |
| `ui/PhotoGrid.qml`, tile, tooltip, label, list row | ", cut" and a paler tile; "online only" and a new request for the picture | Both, in this order: name, marks, "online only", "cut" |
| `ui/Main.qml`, `commandBlockedReason()` | Commands on a photo that nobody sees are held back; `kept-marks` has its own reason | Held back first, then `kept-marks` |
| `src/app/viewer_controller.cpp`, `open()` | Whose wish it is, and the name in "Opening …" | Both |
| `tests/layout_presets_ui_tests.cpp`, `tests/translation_coverage_ui_tests.cpp` | Both build the window's context themselves | They also set `fileClipboard` |

## Kept marks with batch 26

| Place | What both sides wanted | Now |
|---|---|---|
| `ui/SavingMarks.qml`, `patience` | Keep the marks when the question opens; the question comes at once when nobody can see the window | `keepUnsaved()` is in the handler of the timer, which `mayCloseUnseen()` calls. `tooSoon()` is still asked first in `onClosing` |

## Ratings files with batch 26

| Place | What both sides wanted | Now |
|---|---|---|
| `src/app/mutation_service.cpp`, `whyNoCopy()` | A rename makes a copy of an `.xmp` file that another photo needs, too; nothing is downloaded unasked | Found without a conflict. Where that file is only online, the rename is refused with a sentence, in the question and once more right before the first step. Every other rename reads nothing |
| `src/app/file_operation_service.cpp`, `execute()` | The ratings go last and may stay; each file is checked for being online | Both. An `.xmp` file that is only online isn't put in the Recycle Bin, and the result says so, as for a photo |
| `ui/DeleteFlow.qml`, `startPlan()` | One file goes without a question; a look into a folder can take a while | The progress is there for several files and for a folder |
| `src/core/read_target.hpp`, `src/app/compare_controller.hpp` | Constants and comments of both | Both |

## Clear words with the rest

| Place | What both sides wanted | Now |
|---|---|---|
| `src/worker/decode_protocol.hpp`, `docs/contracts/DECODE-TIER.md` | Both made a version 7, each with a field of its own | 8, with both fields |
| `src/worker/main.cpp`, `decodePhoto()` | "Its header is damaged" for a known format; the answer for unknown content | The signature decides, as in the packet; unknown content is answered as batch 26 does |
| `ui/Main.qml`, text over a photo that loads | "Downloading…", and the name as it can be read | While it downloads, the status; else "Loading" with the name |
| `ui/TransferFlow.qml`, question, result and reasons | New sentences of keys and of ratings files | Every name goes through `displayNames.of()`, "From …" too |
| `ui/DeleteFlow.qml`, `ui/AssetCompanions.qml`, `ui/RestartReport.qml`, `ui/LeftOutPhoto.qml`, `ui/CompareView.qml`, `ui/KeptMarks.qml` | The same | The same. Comparisons and commands keep the real name |
| `src/app/mutation_service.cpp`, `src/app/culling_controller.cpp`, `src/app/file_operation_service.cpp` | The same for sentences made in C++ | `displayName()`, for one name at a time |
| `ui/Filmstrip.qml` | `chosen` by the key of the path (batch 25), the name as it can be read | Both |

## The packets with each other

| Place | What both sides wanted | Now |
|---|---|---|
| `ui/TransferFlow.qml`, `confirmDialog` | An old cut asks first; a name that is there, or "Same photo", asks as well | One question in one window. The button for going on has the keyboard only when nothing is left to answer |
| Notices of a start | The restart report, kept marks, presets that were put aside, a restored window | No change: all go through the queue in `ui/DeleteFlow.qml`. What happened to files comes first, then what can wait, in the order of arrival |
| `CMakeLists.txt`, `tests/path_writes_tests.cpp` | Include lines; reasons for places that write | All of them. New reasons: the temporary copy of a rename, the file with the presets, the fourth way to the Recycle Bin |
| `translations/glancelot_en_XA.ts` | | No entry is double and none is lost, compared with all five branches. One is new |

## New tests

- `tests/batch27_join_tests.cpp` (`cmake/Batch27JoinTests.cmake`): one window of the shipped `Main.qml`, six functions, nine cases. A held key and photos that are only online, also in a comparison; an old cut with a name that is there, and with "Same photo", each in one question with names that can be read; a rename whose ratings are only online, known in the question or found later; a kept mark and a rename that takes the `.xmp` file along; the order of the notices of a start; marks when nobody sees the window close.
- `theyStayWhenTheSettingsCantBeWritten` in `tests/unreadable_presets_tests.cpp`: the case R1 of `HONEST-REVIEW-R2.md`.

## Decisions taken

- **A rename that would have to download ratings is refused.** The alternative was to download them as a part of the rename. That can take as long as the sync program likes, while the dialog waits, and the rule of the cloud files is that only what was asked for is downloaded. The sentence says what to do.
- **Copying and moving take an `.xmp` file that is only online along as any other file**, so a copy or a move to another drive downloads it. The person asked for the content there.
- **A held key goes by a photo that is only online as soon as it is known to be that.** The alternative, a short stop at each, makes a folder in the cloud slow to pass and shows nothing more.
- **The ui-design-skills weren't read again for this join.** It adds no control and no layout, only joined sentences.

## Known and left

- The offer to save kept marks names a photo as it was called when the offer came. After a rename the mark goes to the right photo, and the window of the command "Marks that weren't saved" has the new name; the notice still says the old one.
- A photo goes to the Recycle Bin even when its `.xmp` file is only online and stays. The result says so, and the ratings are where the photo comes back to when it is restored. This was read and has no test: the check is where the real Recycle Bin is used.
- The commit `16b435d5` has the line `Task: SIDECAR-LEFTOVERS`. It belongs to `SIDECARS`. Changing it would need a forced push.

## Runs

Queued for the code of this branch: the whole Linux suite, and one run with eight faults, each of which takes back one thing. With the faults, red are all nine cases of `batch27_join`, `theyStayWhenTheSettingsCantBeWritten` in `unreadable_presets`, and `path_writes`. Everything else in these three programs stays green. In the run without faults everything has to be green; compile errors are possible, because nothing of the four packets has been compiled.
