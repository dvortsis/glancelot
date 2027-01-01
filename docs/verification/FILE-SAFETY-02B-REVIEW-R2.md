# FILE-SAFETY-02 review, part b, second round: PR 170

**Verdict: APPROVED** for the code at `2b0572e8ebdcc320255300dc2f3f95c677c77917`, by reading. It counts only once the build and the test runs on that code are green.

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
