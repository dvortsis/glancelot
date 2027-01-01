# CLOUD-FILES review: PR 166

**Verdict: CHANGES REQUIRED.** Two points block, both in the Windows tests. The product code has no blocking finding. Two small points (notes 1 and 3) should be fixed in the same round.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of this packet.
- **Reviewed:** `git diff 7bf51f3e1c87f1949477334fb7d0fccbc740f58a 335a3837cdcaf40d280109cd5e4c3fec378b1812` on `claude/cloud-files`. The code tip is `543ab4ab5d499729eed9bf10ddb23ef0e8b22a60`. The merge base with `claude/file-safety-02` is `7bf51f3`, which is also its tip.
- **Method:** reading only. Nothing was compiled or run, by me or by the author. I compared names, macros and types with the headers of Qt 6.8.3 and of the Windows SDK 10.0.26100, and the rules with Microsoft's documentation.

## Blocking

### 1. `aFolderIsCheckedInSightOfThePerson` can't pass

`tests/cloud_files_ui_tests.cpp`, in the Windows part:

```cpp
QTRY_VERIFY_WITH_TIMEOUT(came.tryAcquire(), kWait);
```

`QTRY_VERIFY_WITH_TIMEOUT` ends with `QVERIFY(expr)`, so it evaluates the condition once more after it was true (`qtestcase.h`, Qt 6.8.3). The first `tryAcquire()` takes the only count: the hook releases it once, for the folder `deep`. The second one returns false and the test fails. This is the known cause `wait-that-takes-what-it-waits-for` in `docs/RED-RUNS.yaml`.

**Fix:** wait for `came.available() > 0`, then call `came.acquire()` on the next line. The other `tryAcquire` calls of the packet are outside such a macro.

### 2. What a broken-off run leaves registered isn't cleaned by the next one

`syncHome()` in `tests/cloud_files_shell_delete.hpp` is a folder in `QDir::tempPath()`, and `--clean` looks only there. `scripts/ci/ctest_report.py`, which `scripts/build.ps1 -Test` and the hosted job use, gives each run a new folder as `TEMP` (`glt-<random>`) and deletes it afterwards. So the next run looks in another place and never finds the earlier one.

The provider unregisters the folder when its input ends, which covers a test program that dies. It doesn't cover a provider that is ended itself, by a timeout that ends the whole process tree, a stopped job or a power cut. Then the registration can stay on the test machine. The comment at `SyncedFolder` and the handoff both say that the next run clears it.

**Fix:** keep the marked folder, or a note of the registered roots, in a place that is the same for each run, and clean from there. The checks that protect it (the name and the marker file) can stay. Correct the two texts.

## Not blocking

1. **A message that isn't true (please fix in this round).** `fetchFile()` in `src/worker/main.cpp` answers `space` for `ERROR_CLOUD_FILE_INSUFFICIENT_RESOURCES`. `winerror.h` says "failed to perform the operation due to low system resources", so that is not the drive. The person is told to free up space, which doesn't help. `other` fits. `ERROR_DISK_FULL` and `ERROR_HANDLE_DISK_FULL` are right.
2. **One bit with two meanings.** `FILE_ATTRIBUTE_RECALL_ON_OPEN` and `FILE_ATTRIBUTE_EA` are both `0x00040000`. Microsoft documents the first one only for directory listings. `removeIfContent()` in `operation_journal_reconcile.cpp` asks `contentIsRemote()` about attributes from `GetFileInformationByHandle`, and `isLink()` about those from `GetFileAttributesW`. There the bit can't mean "recall on open", and might mean "has extended attributes". The first would then keep a held file for good. `isOnlineOnly()` asks the right source. In `isLink()`, the entry that it has just read for a marked file has the answer. Whether Windows reports the bit there at all is unverified.
3. **Delete goes on when the question can't be answered (please fix in this round).** `isOnlineOnly()` returns false when the folder's entry can't be read. For a read that is harmless, but before the Recycle Bin "can't tell" should refuse, as the look into a folder does (`NotChecked`).
4. **Files that keep their mark after a download** (archives). The photo opens, but its details stay empty (`readMetadata`), and its other pictures are refused with "It may have changed, or its drive may be disconnected" (`animationServer`). Neither knows that the content was fetched. The handoff should name this as a limit, if it stays.
5. **`fetchPath` in `Main.qml` is cleared only by `fetch-ends`.** After a stop or a failure it stays. When the same photo is opened again, the cover and "downloading" show before there is a download, and Esc is taken without an effect. Clearing it on `open-failed` is enough.
6. **Stopping needs a keyboard.** "Press Esc to stop" and "Press F5" have no button. PR 159 adds "Try again" for a photo that didn't open; I saw none for stopping there.
7. **A stopped or failed download can lose its reason.** If part of the content came, the file's change time moved. The watcher then opens the photo again, and "there is no connection" becomes "Press F5 to download it".
8. **Cancelling a copy** of such a file is noticed only between two reads, so it can wait for the sync program. Closing the app waits five seconds at most. This is the copy service's existing behaviour and only needs a line in the handoff.
9. **Tags without the name-surrogate bit that still lead elsewhere:** DFS (`0x8000000A`) and NFS links (`0x80000014`). Both are ordinary by the rule now. Both should be rare on a computer with photos: a DFS folder of this kind is on the server that hosts it, and an NFS link comes from an NFS client or server. How Windows opens them is unverified. Naming both in `tagLeadsElsewhere()` would close the gap. That function comes from PR 155, so the change belongs there or in a follow-up.
10. In `directory_entry_model.cpp`, the new constant stands between an older comment and the constant that it explains.

## What I checked

| Question | Result |
| --- | --- |
| Reparse tags | `tagLeadsElsewhere()` is Microsoft's `IsReparseTagNameSurrogate`. Symbolic links, junctions, mounted folders and links of the Linux subsystem have the bit. Cloud, WOF, deduplication, HSM and app aliases don't. A tag that can't be read counts as a link in `isLink()` and for a handle. An unknown tag without the bit is an ordinary item: if Windows can't list such a folder, it isn't deleted |
| Seeing the marks | Microsoft's pages disagree on the default. Both programs ask for the marks first thing, with the documented value 2. Without the call (before Windows 10 1803) the app goes on as before |
| Which marks | Offline and the two recall marks. Pinned and unpinned are wishes and aren't used |
| Calls that could download | Opening for attributes, `QFileInfo`, the watcher and the identity checks read no content. There are no shell thumbnails, file icons or memory maps of photos |
| Every reader | Tiles, filmstrip, look-ahead, decode, animation: refused in the worker. Details, sort keys and the journal's hashes: refused in the app. `Navigator::open` no longer opens such a file. Clipboard and drag hand over paths or the picture on screen. Printing and wallpaper don't exist. Left over is the moment between the check and the read, for one file |
| One rule for links | Listings, steps, tree, copy, delete, journal and identity use `link_policy.hpp`. Ancestors are still checked with `isLink()`. Real links aren't entered |
| Who wished for it | Each way into `open()`: a person's open, F5, step, cursor, tab, restore, folder, after a delete, reload by the watcher. `nextWish` is used up by the next `open()` on each path, also when that returns early |
| Download | One at a time. Each move to another photo ends it. Ending the process doesn't block the window or the app's exit. No late answer after `cancel()`. The held key starts none. No time limit of ours: a dead network is the system's own timeout or Esc |
| Folder before the Recycle Bin | After the identity check and right before the shell, on the worker thread. Stops at the first hit, hears Stop at each entry, refuses what it can't list, enters no link, keeps one open listing per level. What changes between this look and the shell's own work isn't seen; that gap can't be closed from here |
| The delete dialog | Stays open for one folder, closes when the result is there, Stop has the focus and can't be pressed twice |
| Slideshow | A photo that doesn't come is left after the slide's time plus 3 s and counts as a failure. Five in a row end it. One that shows sets the count back |
| Compile errors, GCC and MSVC | None found in the product code, the provider or the tests. `app/main.cpp` gets `windows.h` for the first time, with `NOMINMAX`; I found no name in it that collides. `cfapi.h` needs `NTSTATUS`, which the full `windows.h` brings through `bcrypt.h`; the provider doesn't define `WIN32_LEAN_AND_MEAN` |
| Grant | All files are granted, and the two additions by the lead are named in the handoff |

**Extra file access for ordinary local folders, counted from the code:**

| Where | More than before |
| --- | --- |
| Each row of the grid, each item of a listing | none |
| Look at the neighbour in a step | none |
| Each decode, each thumbnail that isn't cached, each read of details | one look at the folder's entry, never on the window's thread |
| Each photo that is looked ahead | two: in the app's worker thread and in the decoder |
| Opening by hand | one |
| A sort key | none; another call took the place of the old one |
| Each hash of a file by the journal | one, in the background |
| A folder before the Recycle Bin | none; the look existed, and its entries have the marks |

In a synchronised folder, `isLink()` needs one look more for each item, because every file there has a mark, also one that is on this computer. Memory: one `bool` in a request, nothing for each row.

## Tests

The tests of the rule, the worker and the viewer can fail for the reason that they name. Each look-ahead and reader row reads the same file without the mark as its control. No fixed sleeps or short deadlines. The real Recycle Bin is asked only with `GLANCELOT_TRASH_SMOKE`, and only for a path inside the marked folder. `ctest_report.py` lists the skipped functions with their reasons, so a refused sync root can be seen, but it doesn't fail the run.

## The joins in the handoff

Checked with `git merge-tree` against the tips of January 1, 2027. The rules for 153, 156, 158 and 159 are right. Missing:

- **134:** "next unreviewed" calls `viewer.open()`, which counts as opening by hand: each quick press starts a download at once, and the next press ends it. `preview(path, true)` gives it the same rest of 0.6 s as a step. Its `isRemote()` should become `isOnlineOnly()`.
- **144:** the row says nothing about what to do. `link()` in `navigation.cpp` keeps 144's third argument (`hidden`) and this packet's comment. `isLink()` joins without a conflict and then has both parts.
- **157:** also conflicts in `ui/Main.qml`, in `escapeContent()`. Both lines stay, `stopDownload()` first. Its new `viewer.open(row.path)` in `CompareFlow.qml` opens the photo that a person chose, so it is right as it is.
- **162:** also conflicts in `ui/PhotoGrid.qml`, at the tile's `onStatusChanged`. Both parts are needed: `previewFailed` with `!online`, and `pictureShown`.

## Unverified

- Everything that needs a compiler or a run: both programs, all tests, the fault rows.
- Whether a registration outlives its deleted folder (blocking point 2).
- Whether Windows lets the test register its folder, hands the content over as the provider expects, and reports the cancelled request.
- The real OneDrive (`docs/runbooks/ONEDRIVE.md`), including whether Windows shows a notice of its own for a download by the decoder.
- Looks, contrast and right to left on a screen.
