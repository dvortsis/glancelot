# C1B review: ratings, picks and labels in XMP sidecars

**Verdict: CHANGES REQUIRED** (December 29, 2026)

| | |
| --- | --- |
| Pull request | 131, branch `claude/c1b` |
| Reviewed | `git diff 4ff9bfca 9c1f896e`, first review, by a fresh reviewer |
| How it was separated | `4ff9bfca` was merged in with `5d9028ac` and is an ancestor of `9c1f896e`, so this diff is exactly what the branch adds: 19 files |
| Read besides the diff | the replace step and `presenceOf` in `copy_move_service.cpp`, sealing, outcomes and reconcile of the journal, `xmp_engine`, grouping, and the contracts |

5 findings were sent to the lead and aren't described here. Some of them block.

## Blocking

### 1. A read that overlaps a write can bring the old marks back

`src/app/sidecar_service.cpp:325-387`, `:763-770`; `src/app/metadata_keys.cpp:748-754`. The first case was shown by a test on Linux; the second is from reading.

Reads and writes run on two threads, and nothing compares them.

- **`marksRead()`:** `read()` of a long list reads photo A with 3 stars and goes on with the others. The user presses 5. The write lands and `finished()` says 5. Then `marksRead()` arrives and says 3 for A. Comparing ids doesn't help C2: a read that was asked for after the write can still run before its replace.
- **The grid's cache:** `loadMetaKeys` asks the overlay, and stores the answer without looking again. When the write's `invalidate()` falls between the two, the old rating is stored under the photo's size and time. Those don't change with a rating, so it stays until something else invalidates the row. This starts with the overlay that C2 installs. The time for it is short.

AGENTS.md: a stale result can't replace a newer one. Simplest fix: note the counter `replaced` before a sidecar is read, and read again (or say `known = false`) when a write of this app has replaced that sidecar before the answer is delivered. For the cache, `invalidate()` leaves a stamp, and `store()` drops what was read before it.

## Not blocking

### 2. The marks in a result can come from the wrong sidecar (medium)

`sidecar_service.cpp:466-476`. `settle()` takes the target with the lowest number in the whole operation, not the photo's own first one. Write `{IMG.jpg, IMG.CR2}` with `IMG.xmp` (blue) and `IMG.CR2.xmp` (red) in the folder: `IMG.xmp` is target 0, so the result for the RAW says blue, and `read()` says red. Fix: compare the position in the photo's own list.

### 3. A result doesn't say which marks the sidecar has (medium)

`sidecar_service.hpp:37-43`, `sidecar_server.hpp:182`. `PhotoMarks` has `hasStars`, `hasFlag` and `hasLabel`; `PhotoResult` and the answer to `rewrite` don't. A JPEG with 4 stars inside gets a red label: the new sidecar has no rating, and the result says `stars = 0`. C2 can't tell this from "0 stars" and would show none. Fix: send and pass on the same three values.

### 4. A held file that is only busy is reported as another program's edit (medium, mostly Windows)

`mutation_journal.cpp:88` drops the answer of `removeBackup`, and `sidecar_service.cpp:624` takes every held file that isn't proven gone as an edit. `removeBackup` answers `Busy` when, for example, a virus scanner or sync program has the old file open without sharing deletion. Then the user is told that another program saved the sidecar, a `.~gb*.tmp` file stays beside the photo, and the journal keeps a record that is never pruned. Fix: pass the status on, try again for `patienceMs` on `Busy`, and say `WrittenOverEdit` only when the content differs. `ReplaceFileW` has no such patience either, so an existing sidecar that is open for a moment fails where a new one waits.

### 5. Tests (low)

- **Depends on speed:** `aHangingWorkerIsNotAskedForEveryPhoto` expects three "start" lines, and gives each process 3 s from its start to the hang. On a slow Windows machine a process can be ended before it writes its line. Count the attempts another way, or give more time.
- **Can't fail in the prepared runs:** patch b sets `reused = false`, so its change in `stillTrue()` is never reached and `aNewSidecarIsSeenAtOnce` passes. The handoff says that every test has a change that breaks it. It needs a run of its own.
- **Missing:** a write or sync of the temporary copy that fails (`synced()` has no fault point); closing when the time is up in the middle of an operation; a photo with two sidecars of which one fails; a read that overlaps a write; names with other scripts and long paths; a linked sidecar on Windows (compiled out there).

### 6. Handoff (low)

It still says "not ready for review", that the newer commits were never compiled, and shows the red run of `0a3b7904`.

## What was looked at and holds

- **The photo is never written.** Only the two sidecar names of a photo are touched, whatever the worker answers, and a name that ends in `.xmp` isn't taken as a photo.
- **What Glancelot doesn't understand stays.** The engine replaces the bytes of single values and compares the result with the original. BOM, comments, order and line ends stay. UTF-16, DOCTYPE, entities, foreign processing instructions, broken or cut XML, and more than 8 MB are refused, with the file unchanged.
- **Order:** intent, synced copy, sealed original, comparison of the content, replace, outcome. A failure is recorded before the copy goes. A lost outcome leaves the record open.
- **A full disk, a read-only folder or a lost drive** leaves the old sidecar, or leaves it under a recorded name.
- **Names:** RAW and JPEG that share a sidecar write it once; the folder decides whether case matters; `photo.jpg.xmp` comes before `photo.xmp`; a sidecar that may be another photo's is left alone.
- **Joining** within 150 ms keeps the order, also with another photo in between. The rules match the engine in all tested pairs.
- **Hostile XMP** is parsed only in the decoder process, with limits on size, depth, names and work, and a deadline of 15 s.
- **GUI thread:** no file access while running. Queues hold at most 4,096. At quit it can wait about 9 s in all. A thread that hangs in the system is left behind, with what it needs.
- **Journal limit:** the split of the history does what the contract says. The list of kept files isn't cut by it.
- **MSVC:** nothing found by reading that shouldn't compile.

## Known limits, for the record

- On Linux the replace isn't one step: the sidecar's name is free while the folder is synced. A crash there leaves it under a `.~gb*.tmp` name until the next start, which puts it back. This is in the contract. On Windows, `ReplaceFileW` keeps attributes, permissions and streams.
- On Linux only the rwx permissions carry over, not owner, ACLs or extended attributes. A hard link to a sidecar is broken on both systems.

## Runs

- Linux, `9c1f896e`: 10 of 10 programs passed (`sidecar_write`, `xmp_engine`, `operation_journal`, `operation_journal_service`, `operation_journal_ui`, `restart_report`, `restart_report_ui`, `meta_roles`, `meta_roles_ui`, `fs_watch`).
- Linux, `9c1f896e` with five tests of the reviewer added (not in the repository): all five fail, as findings 1 to 4 and one of those sent to the lead say. For finding 4 the new file was made unreadable for a moment, in place of a program that has it open on Windows.
- The same run had `stillTrue()` always say yes: `aNewSidecarIsSeenAtOnce` fails then, as it should. The other 79 tests pass.
- The three fail-before runs of the author were still waiting when this was written.

## Unverified

Everything on Windows; the fail-before runs; real sidecars from Lightroom, Capture One, darktable and digiKam; network drives and full disks; the time for one key press with 1,000 records or in a very large folder.
