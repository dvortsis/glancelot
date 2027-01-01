# FILE-SAFETY-02 review, part b, second round: PR 170

**Current verdict: APPROVED** for the code at `e4fff8af331c09b529fa3a197f11d61040d83934`, by reading. It counts only once the build and the test runs on that code are green, the Windows runs included. See "Confirmation" at the end.

| Round | Code | Verdict, by reading |
| --- | --- | --- |
| Second | `2b0572e8ebdcc320255300dc2f3f95c677c77917` | APPROVED, on condition of green build and test runs |
| Last | `2bddcf64eedd686014bee76a1eec4bdc115ecb52` | CHANGES REQUIRED: one test, nothing in the program |
| Confirmation | `e4fff8af331c09b529fa3a197f11d61040d83934` | APPROVED, on condition of green build and test runs |

Everything up to "Last round" is about the second round.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of this packet and didn't do its first review.
- **Reviewed:** `git diff 0ea54b04934b99b73da255b00cba0b693c35fc5d 2b0572e8ebdcc320255300dc2f3f95c677c77917`, commit by commit: `576be9c1` (import and key scan), `b355a657` (long target paths) and `2b0572e8` (links and server folders in a move). The handoff is the one at `528a0d2f`. The code before that has its own review, `FILE-SAFETY-02B-REVIEW.md`.
- **How:** by reading only. Nothing was built or run, the packet's Python scan included. At the time of writing the logs of the Linux build, tests and fault run for this code were still empty.

## Blocking

None.

## Not blocking

**N-1. A server folder inside another folder can still be moved along** (`src/app/copy_move_service.cpp`, the rename in one step).

- The decision says that a nested folder with a DFS or NFS mark stays. It does when the files are moved one by one. When the folder around it is renamed in one step on the same drive, the marked folder goes along. The handoff says so under "Limits".
- What happens: no file is lost, but the server's folder then has another path.
- Smallest fix, if the decision covers this case: the walk that counts the files already meets the marked folder. It can note it, and the rename in one step is then not tried for that item. Otherwise, record the exception in the decision.

**N-2. One message about layouts can be untrue** (`src/app/viewer_controller.cpp`, `src/app/settings_file.cpp`).

- The file has one layout that can't be read and a good one for a window whose layout here is newer. None is taken over, so the message says "The pane layouts in the file couldn't be read, so yours stayed." The good one could be read.
- When the newer layout here is the only reason, nothing is said at all.
- Smallest fix: count the layouts that were kept because they are newer, and use "Some pane layouts in the file couldn't be read, so yours stayed." when there is one.

**N-3. The key scan can still miss an edit without a word** (`tests/settings_keys_scan.py`).

- A call is skipped when `std::function<` stands anywhere between its brackets. That is meant for the declarations. An edit that uses such a type in its body, or is wrapped in one, is skipped too. No call in the sources does so today.
- A second name for the settings that is a reference, as in `auto& other = root;`, isn't followed. The handoff names only the object that is handed to another function.
- What happens: a new setting isn't exported, and nobody is told. Nothing private gets out.
- Smallest fix: skip a call only when `std::function<` belongs to its parameter list and not to a lambda, and allow `&` in the pattern for a second name. One row each in the self-test.
- The other way round, `updateSettings(std::move(edit))` and a function of another class with one of the three names fail although they are harmless. Both fail with a clear message, so that is fine.

**N-4. A drive that goes away is reported as a change** (`src/app/copy_move_service.cpp`, the second look at a folder in a move).

- If the drive is lost right after the folder was listed, the message says that the folder changed while it was being moved. Nothing of that folder was made or removed, so this is only about the words.
- Smallest fix: ask `conditionOf` there, as the failed listing above it does, and say "Unreadable" when it can't tell.

**N-5. No test has a temporary name over the limit** (`tests/long_paths_tests.cpp`, `copyingToALongPath`).

- A short name in a folder of about 250 characters is allowed, and the temporary file beside it then has more than 260. By reading this works: making, naming, removing and sweeping it all use the form of the path that has no limit. But the test's folder has 230 characters, so it never gets there.
- Smallest fix: one more row with a folder of 250 characters and a name such as `a.png`.

**N-6. A sidecar can leave a photo that stays** (`src/app/copy_move_service.cpp`, the plan of a move).

- Which sidecars stay is settled before the length of the targets is looked at. Example: `IMG.CR2`, `IMG.tiff` and `IMG.xmp` are moved together, and only `IMG.tiff` is one character too long. It stays, and `IMG.xmp`, which may belong to it too, goes with `IMG.CR2`.
- What happens: nothing is lost, and the confirmation names the photo that stays. But the rule in `asset_group_internal.hpp` is that such a sidecar stays. A name for which no number is free has the same gap, as before.
- Smallest fix: check the length before the sidecars are sorted out, or sort them out once more after it.

## What I checked

| Question | Result |
| --- | --- |
| A marked folder that was picked itself | Copied, and never moved. The check comes before the rename in one step |
| A folder that can't be looked up | In a move it counts as a link, and its files aren't moved one by one. The rename in one step is tried first, as decided. The walk that counts doesn't enter it either. A copy goes on |
| A move, step by step | Look, list, look again, make the new folder, then for each file: copy, save, check, and only then remove. A folder that is a link at either look is left where it is |
| Removing an original | Only the very file that was copied goes, by its number, size and times, and only after the copy was seen whole under its own name. A file that was added or replaced meanwhile stays |
| Removing the source folder | Only while it is the same folder, and only when it is empty |
| Cancel, errors, a lost drive | I found no order in which a photo or a sidecar is lost or half-written. A copy that may be the only one left is kept and named |
| What is counted for 260 | The characters of the whole target path as Windows counts them, as for delete and rename. A destination given with the prefix `\\?\` counts without it, because Qt takes the prefix away first |
| When it is said | For a photo and its sidecars together in the confirmation, for a folder when its turn comes, and again when a taken name gets a number. Each time before anything is written to the destination. A name that is taken during the copy ends with the temporary removed |
| Overwrite, Linux | What an Overwrite replaces may keep its long path. Linux has no limit, unless a test sets one |
| Rename in the same folder | Has its own check, unchanged |
| Types in an import | The listed types are those that the app writes. `backdrop` and `nearest` match the two open pull requests that add them |
| Layouts in an import | Only version 1 is taken over, for the same window number, and never over a newer one here |
| An import that is refused | Writes nothing, the last good copy included. At most one byte more than the limit is read |
| Messages | True apart from N-2, and in plain words. The longest has about 340 characters. It wraps, and the page in Settings scrolls |
| Tests | Each new assertion can fail for its own reason. No fixed waits, deadlines of at least 10 s, and files only in folders of their own |
| `longPathsMoveAndCountAsTaken` | Still tests something real, on both systems: that a file is renamed to a long path and that a taken name there is noticed. On Windows a person can reach that only by replacing a file that is there already |
| Other tests with long targets | `overwriteLongPath` overwrites a file that is there, so it isn't refused. I found no other test that copies or moves to such a path on Windows |
| Compile errors | None by eye, for GCC and MSVC. All callers of the changed functions fit |

## Not verified

- The build and every test on Linux and Windows, and the fault runs. Nobody has compiled the Windows code of this round.
- The Python scan and its self-tests after the change: by reading only.
- A real DFS or NFS folder.
- How Windows answers when a whole network share is looked up as if it were a folder. If it can't tell, a move of a whole share is refused, and a copy works.
- The messages on a screen with the largest text.

# Last round

**Verdict: CHANGES REQUIRED** for `2bddcf64eedd686014bee76a1eec4bdc115ecb52`, by reading. One new test fails on Windows each time. I found nothing in the program that has to change before a merge. The fix is mechanical, so a look at its diff is enough.

- **Reviewed:** `git diff 2b0572e8ebdcc320255300dc2f3f95c677c77917 2bddcf64eedd686014bee76a1eec4bdc115ecb52`: `bc7b4c72` (names and sidecars), `f2071442` (message about layouts), `e819993f` (long temporary name), `31bff01c` and `2bddcf64` (the look at the folder before each thing in it, and `ui/TransferFlow.qml`). `1395279c` after it changes only the handoff.
- **How:** by reading only, by the same reviewer as the second round. Nothing was built or run. The logs of the Linux build, tests and fault run for this code were still empty.

## Blocking

**B-1. `copyingWithALongTemporaryName` can't pass** (`tests/long_paths_tests.cpp`, line 652, both rows, Windows only).

- The test notes the longest temporary name that a fault point reports, and then wants it to be longer than 260. In a copy that succeeds, no fault point reports that name: reading and writing report the target (`writePath` is `destPath` unless it overwrites), `RemovePartial` is skipped once the copy has its name, and `RenameClosed` comes only when the open file couldn't be renamed. So `longest` stays 0.
- What happens: nothing to anyone's files. The Windows gate goes red. A Linux run doesn't show it, because the test is compiled only on Windows. The two faults for this test (T12w and T12cw) also fail without their fault, so they prove nothing yet, and the run `ok_folder` is red.
- Smallest fix: leave out the measuring and check the length itself, `QVERIFY(copy_safety::temporaryPathFor(made).size() > 260);`. It is 267 here. That keeps the ordinary way, the rename of the open file, under test. A further row in which `RenameOpen` returns true would also cover the rename after closing.

## Not blocking

**L-1. After a folder was replaced partway, the person isn't told why or what to do** (`ui/TransferFlow.qml`, `failureText`).

- For `Incomplete: Changed`, `Unreadable`, `LinkKept` and `LinkUnknown` the result says only "Not everything in this folder was moved." The line that the rest is still where it was is now left out, and nothing takes its place.
- Smallest fix: one sentence for these four, for example "Not everything in this folder was moved, because the folder was replaced or couldn't be checked. Check both folders before you delete anything." It changes the four new rows of `whatCouldNotBeCheckedIsSaid` and `translations/glancelot_en_XA.ts`. Worth doing with B-1, since a push is needed anyway.

**L-2. A folder that is gone is said to be left in place** (`src/app/copy_move_service.cpp`, `whyAnother`).

- When the folder is proven to be gone before anything of it was moved, the result says "It changed after you confirmed, so it was left in place.", and below the list "Files that weren't transferred are still where they were." Neither is known then. The words were the same before this round.
- Smallest fix: return "Missing: it no longer exists." for `Condition::Gone`, add `Missing` to the codes after `Incomplete:` in `originalUncertain`, and change the row "by nothing, while it is listed".
- A folder that another one replaced before anything was moved also still gets the line below the list. `originalUncertain` can't tell it from a changed file, whose original is there. A code of its own would solve both.

**L-3. The journal doesn't say why the rest stayed** (`src/app/copy_move_service.cpp`, the end of a batch).

- Files that were recorded ahead and then stay are closed as cancelled when the batch ends, so nothing is left open and the next start reports nothing. Their reason is empty, because `stopWhy` is.
- Smallest fix, if the history is to say it: close them with the reason where the loop ends.

## The notes of the second round

| Note | Now |
| --- | --- |
| N-1, N-3 | Not part of this diff, unchanged |
| N-2 | Resolved, with a test row |
| N-4 | Resolved: a drive that is gone is "Unreadable", with two test rows. For a folder that is gone see L-2 |
| N-5 | The test is there, but can't pass: B-1 |
| N-6 | Resolved, with a test for the length and for the number |

## What I checked

| Question | Result |
| --- | --- |
| Names chosen again | Each pass starts from what is in the destination, so a name of an item that stays isn't kept reserved, and no name is given out twice. Numbers are as before when nothing stays. It ends, because each further pass has fewer items |
| A sidecar and its photos | When a photo can't go, for its length, for want of a number or because the sidecar's own name is too long, all of its group stays, and so does a sidecar of another group that may belong to it. In a move only. A copy takes both, as decided. I found no combination in which a sidecar goes alone or is left without being named |
| A target that exists | Found and shown as before, for the names that are left at the end |
| The look before each thing | It comes after the pause and after the journal was written. When the folder isn't the same one any more, or is a link, or can't be looked up, nothing more of it is touched |
| The new folder | Removed only when this move made it and it is empty. Otherwise it stays, and the result says "Incomplete" |
| The line below the list | Left out as soon as one result is uncertain. In a mixture that is careful and never untrue. An inner folder that stopped gets a row of its own, and the one around it says only that it is incomplete |
| UI skills | `application-interface-design` and `design-review` applied to the text and to the order of the results. Colors, spacing, focus and icons are unchanged. By the source only |
| Tests | Apart from B-1, each new row can pass and can fail for its own reason. No fixed waits, deadlines of at least 10 s, and files only in folders of their own |
| Compile errors | None by eye, for GCC and MSVC |
| Speed | A move to another drive looks at the folder once more for each thing in it, which is little beside the copy and its save |

## Not verified in the last round

- The build, every test and the fault runs, on Linux and on Windows.
- The result dialog on a screen.

# Confirmation

**Verdict: APPROVED** for `e4fff8af331c09b529fa3a197f11d61040d83934`, by reading, on condition of green build and test runs on that code.

- **Reviewed:** `git diff 2bddcf64eedd686014bee76a1eec4bdc115ecb52 e4fff8af331c09b529fa3a197f11d61040d83934`, one code commit, and the handoff at `6f425736`. By the same reviewer. Nothing was built or run, and the logs for this code were still empty.

| Point | Result |
| --- | --- |
| B-1 | Resolved. The length of the temporary name is checked directly. In the third row the copy is closed before it gets its name, and the test proves that this way was taken, and that the other two rows don't take it. Fault T13w refuses the long name only there, so it makes that row fail for the right reason |
| L-1 | Resolved. The sentence gives the cause and what to do, and only a move can reach it. Giving it to `Incomplete: Missing` too is right: that folder may have gone partway, so both places need a look. Five rows check the text and that the line below the list is left out |
| L-2 | Resolved for a folder that is gone: it is said to no longer exist, and the line below the list is left out. A lost drive is still "Unreadable". The changed row can fail, and fault H13x is for it. A folder that was replaced before anything was moved keeps the old words, which the handoff lists under "Limits" |
| L-3 | Not done, and listed under "Limits". The lead accepts it |
| `translations/glancelot_en_XA.ts` | The new entry is formed like the others: right context and place, same letters, brackets and escapes, no extra attributes, and the source is the text in the QML to the letter |
| Compile errors, waits | None by eye. No fixed waits |

**Not verified:** the build, all tests and the fault runs on Linux and Windows, and the result dialog on a screen.
