# C1B: review of the merge of `main` (PR 131)

**APPROVED.** Nothing blocks.

| | |
| --- | --- |
| Merge | `994deab6c38499d6f0c80617da0e3cf2661ab393`, of `d4bb6c58` (branch) and `5bcb9bdf` (`main`); merge base `456c1878` |
| Changes after it | `8beb065674cc2f6f33672eaecc913cc75a4f02c1` (code and test), `fb6ebf7e3b3aa32637d22f8617987eb93c18dbb9` (handoff only) |
| Reviewer | had no part in C1B and had not seen PR 131 before |
| How | by reading only. Nothing was built or run |
| Scope | the merge and what came after it. The packet itself was reviewed earlier, up to `d4bb6c58` |

## 1. Resolved by hand

- `CMakeLists.txt`: the list of QML files has `ui/RatingBadge.qml` and `ui/RestartReport.qml`. No `include(cmake/...)` is there twice. Three lines of one side or the other are not there word for word, because the other side extended them; every file they name is in the extended lines.
- `src/app/command_registry.cpp`: `kept-files`, then `about`, each once. No line of either side is missing.
- `docs/WORK-QUEUE.yaml`: still valid, with the same 219 tasks as `main`. Only the row COPY-DURABLE differs from `main`: it has the base's text, and no key twice.

For the files that both sides changed and that merged by themselves, every line that a side had added was looked up in the result (`ui/Main.qml`, `ui/DeleteFlow.qml`, `ui/TransferFlow.qml`, `viewer_controller.cpp`, `mutation_service.cpp`, `copy_move_service.cpp`, `metadata_keys.cpp`, `src/worker/main.cpp`, `tests/path_writes_tests.cpp`). None is missing. The translation catalog has every message that either side added, and none that either side had removed.

## 2. Sidecars at very long paths

Every step finds them:

| Step | How |
| --- | --- |
| The worker lists the folder and checks the names | `systemPath()` in `sidecar_server.hpp`; the question whether the folder tells upper and lower case apart goes through `readTarget()` (`asset_group.cpp:38-66`) |
| Read, by the service and for the grid's ratings | `openSharedRead()`, which uses `systemPath()`; `isRemote()` too |
| Snapshot, "still the same", held file, result | `readTarget()`, new in `8beb0656` |
| Temporary copy, existence, attributes | `QFile` and `QFileInfo`, to which Qt gives the long form |
| Create and replace | `placeNewFile()` and `replaceFileAtomically()`, through `winPath()` in `copy_move_service.cpp` |
| Seal, removal of the file that was moved aside, recovery after a crash | the look at an item and every removal use the journal's own `nativePath()`, which always makes the long form (`operation_journal_reconcile.cpp`); `snapshotTarget()` leaves that form as it is, so it finds them there. The sealed copy and the checksum (`hashFile()`) read through `QFile` |

The long form is made only for the call itself. `readTarget()` returns the path as it was given, so neither the journal nor a message gets the prefix. The remaining calls of `snapshotTarget()` belong to rename, delete and the export, which refuse such paths on purpose.

`tests/path_writes_tests.cpp`: its rule was applied to the sources of `8beb0656` with a separate script. All 141 places that write are accounted for, and all 49 counts match.

## 3. Merged by itself, and the meaning

- **One journal.** Copy, move, rename, delete and the sidecar writes use the same rules. `main` lets a *copy* come from a folder whose name ends in a dot or a space; the journal accepts that source for a copy only (`operation_journal_format.cpp:180-181`). `photoPath()` refuses such a photo for ratings before anything is recorded. The two agree.
- **"The file first, then its folder"** changes only what a copy notes about its source. The sidecar write compares size, time and identity against the sealed snapshot and doesn't use that order.
- **Ratings.** The badge shows the grid's `RatingRole`, which comes from `MetadataKeyCache` and the overlay. There is no second way to read a rating. `invalidate()` and the grid use `directory_scan::keyFor`, the sort reader `fs_watch::key`; both make the same key. `main` also made the sort reader finish an order that was read already. That doesn't touch the stamp: what the sort reader reads from a photo is stored without an overlay's rating, so the overlay is still asked; what it stores again from the cache carries the stamp.
- **The worker.** `--sidecar-server` and `main`'s new file stamp are both there and independent.

## 4. The handoff

Its list of resolutions and adaptations is right. Three things that merged by themselves are not named. All three are fine, so this is for completeness only:

- `metadata_keys.cpp`: the stamps of this branch next to `main`'s long paths and its change to the sort reader.
- `mutation_service.cpp:463-470`: the snapshot for the journal now comes from `readTarget()`.
- `src/worker/main.cpp`: see above.

## Notes, not blocking

1. `recordAhead` in `copy_move_service.cpp` (lines 1960 and 1964) asks about odd names twice, as the handoff says. Harmless; to be tidied in PR 126.
2. Ratings are written at any length, while move and delete stop at 260 characters, for each file by itself. A sidecar's path can be up to four characters longer than its photo's. For a photo at 256 to 259 characters the confirmation can therefore list the sidecar as too long while the photo goes. It is named there with its reason and stays where it is. Something for C2 or later: treat the two together.

## Not verified

The build and every test, on Linux and on Windows. On Windows the row "a long path" of `namesOfAllKinds` in `sidecar_write_tests` is the one that shows point 2.
