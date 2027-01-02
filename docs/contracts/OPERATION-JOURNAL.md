# OPERATION-JOURNAL contract

Status: **frozen** by PHASE2-CONTRACTS. Header: [`include/glancelot/operation_journal.hpp`](../../include/glancelot/operation_journal.hpp), the authoritative text of the interface. Code references are at `b1d57cd`. Owner: Track B. Implementing packet: B2 (F017, F062). Decisions and their alternatives: [2026-11-05-phase2-contracts.md](../decisions/2026-11-05-phase2-contracts.md).

## Purpose

A durable record of every user-initiated mutation. For each operation it records the **exact targets** (snapshotted identity), the **intent** before each mutation and the **outcome** after. It states **undo capability** per item honestly, and lets a restarted viewer **reconcile** an interrupted operation instead of guessing. Mutation services today report results only in memory (`FileOperationService::finished`, `CopyMoveService::itemFinished`, `MutationService::renamePath`). After a crash nothing is known.

## Consumers

**B2** (journal, operation center replacing TransferHud, the Overwrite prompt, pause, cancel, retry and restart reconciliation, backup recovery; all mutations journaled), **B1** (records the asset-expanded list), **B4** batch rename (restart recovery), **B5** manifests, **B6** drag/drop, **C1** XMP sidecar writes (preimage), **D7** lossless JPEG transforms. LEAD-PLAN section 7: the journal (B2) lands before batch rename, drag/drop and sidecar writes.

## Frozen interface

The header is frozen as committed: the `k*` bounds, `Kind`, `requiresJournal`, `Outcome`, `UndoCapability`, `State`, `OperationId`, `TargetSnapshot`, `ItemIntent`, `ItemOutcome`, `OperationHeader`, `OperationSummary`, `Code`, `Status`, `BackupState`, `BackupFinding`, `OperationJournal` (including `probe` and `items`) and `Operation` (including `preimagePathFor` and `sealPreimage`).

**Extended by B2-SLIM-B1 (December 2026), before any service used it:** `discard`, `keptCopies`, `saveCopy`, `BackupState::RecordDamaged`, `OperationSummary::damaged` and `needsAttention`, `Reconciled::unreachable`, `ReconcileReport::damaged`, `DiscardConsent`, `Operation::removeBackup` and `stillHeld`. C1B added `releaseBackup`. B2-SLIM-B3 added `KeptCopy::open`, `listing` with the optional `Listing` of `stillHeld` and `keptCopies`, `openOnly` for `items`, `OperationSummary::inUse` and `waiting`, the optional `Status` of `list`, the counts and `renumbered` in `StillHeld`, `BackupFinding::otherDrive`, and the numbers of copies for `discard`. `sealPreimage` now also records the checksum of the new content, so it is called for new sidecars too, and every in-place write needs a `partialPath`, and a `backupPath` when it replaces a file.

**Applied by B2 (B2's brief grants these exact diffs).**

`include/glancelot/file_operations.hpp`, so a backend can hand back its trash location and say before confirmation whether a trash exists. Positional `DeleteResult{path, outcome, message}` stays valid:

```diff
-struct DeleteResult { std::filesystem::path path; DeleteOutcome outcome{DeleteOutcome::Failed}; std::string message; };
+struct DeleteResult { std::filesystem::path path; DeleteOutcome outcome{DeleteOutcome::Failed}; std::string message;
+                      std::string trashToken; };  // POSIX: path in the trash; Windows: Recycle Bin item parsing name; empty if none
+enum class TrashAvailability { Unknown, Available, Unavailable };
 struct TrashBackend {
     virtual ~TrashBackend() = default;
     virtual DeleteResult moveToTrash(const MutationTarget& target) = 0;
+    // Worker only. Whether `directory`'s volume has a usable trash. Windows: SHQueryRecycleBinW on the volume root.
+    // POSIX: the home trash on the same device, or a usable .Trash-$uid. Unknown when it can't be told.
+    virtual TrashAvailability probeTrash(const std::filesystem::path& directory) { (void)directory; return TrashAvailability::Unknown; }
 };
```

`src/app/copy_safety.hpp` (Track B owned, not shared), so the backup name is chosen, and journaled, before the replace starts, and so a replace that can't keep a backup needs consent:

```diff
-bool replaceFileAtomically(const QString& replacementPath, const QString& targetPath, QString* error = nullptr,
-                           bool* originalDisplaced = nullptr);
+QString backupPathFor(const QString& targetPath);    // first free ".~gb<8 hex>.tmp" beside the target, or empty
+// allowNoBackup false: a volume where ReplaceFileW doesn't work fails here, with the target unchanged, instead of taking the
+// fallback that keeps no backup (ERROR_NOT_SUPPORTED and its peers).
+bool replaceFileAtomically(const QString& replacementPath, const QString& targetPath, QString* error = nullptr,
+                           bool* originalDisplaced = nullptr, const QString& backupPath = {}, bool allowNoBackup = true);
```

`include/glancelot/copy_move_service.hpp`: `planTransfer` and `confirmTransfer` are in ASSET-GROUP's diff (B1 adds them; B2 adds Overwrite, `replaceFate` and consent). B2 also adds an injected backend, matching `file_operation_service.hpp:28`:

```diff
     explicit CopyMoveService(QObject* parent = nullptr);
+    // Tests inject a backend; the default is the platform trash (never permanent deletion).
+    explicit CopyMoveService(std::unique_ptr<glancelot::TrashBackend> backend, QObject* parent = nullptr);
```

**Test migration (B2's brief grants this).** Under the rules below, `enqueueTransfer` with Overwrite behaves as "no consent", so existing tests can't keep the real trash or the fallback route as they are:

- both `runTransfer` helpers (`tests/copy_move_tests.cpp:456`, `tests/copy_safety_test_support.hpp:69`) construct the service with a fake `TrashBackend` reporting `Available`, so no fixture reaches the real trash;
- the fallback tests, such as `testOverwriteFallbackKeepsAttributes` in `tests/copy_move_tests.cpp`, go through `planTransfer` and `confirmTransfer(..., permanentReplaceConsent = true)` with a fake reporting `Unavailable`.

The tests move and none is weakened: every existing assertion on target bytes, attributes and permissions stays.

## Durable format

- **Location:** `<settings directory>/journal/`, beside `settings.json` and `sessions.json`. The directory comes from an explicit context, like `recovery::Context` (`settings_recovery.hpp:40`), so redirected environment variables are never re-read.
- **One file per operation:** `op-<16 hex id>.gjl`, JSON Lines, append-only. Line 1 is the header record `{"v":1,"type":"header",...}`. Later lines are `intent`, `preimage`, `outcome` and `state` records. Beyond the header's fields, `intent` carries `folderVol`, and except on Windows `mount` and `sourceMount` (where the volumes of the changed folder and of the source were mounted; `sourceMount` only when it differs), `preimage` carries `result` (the checksum of the new content), `outcome` carries `held` and `final`, and `state` carries `reserve` and `waiting`. Each line ends with `"crc":"<first 16 hex of SHA-256 of the line without crc>"`, using `QCryptographicHash::Sha256`.
- **Atomicity:** each append is a single `write` of a full line followed by flush and fsync (`FlushFileBuffers` / `fsync`) at batch boundaries. On POSIX the directory is also fsynced after an `op-*.gjl` is created and after a backup hard link is made, so power loss can't lose the only pointer to a backup. A torn **last** line, one whose end is missing, was never confirmed to a service, so nothing was changed under it: it is ignored, and the file is truncated back to the last good line on the next open. That includes the usual result of a power cut, a file at its new length with zeros where the last write should be: such an end has no line end either. Zeros **before** a line end that is there stay damage. They can be a write whose last page alone arrived, which is harmless, but they can as well be a confirmed intent that lost a page later, and the two look the same. Any other line with a bad checksum, the last one included, marks the operation `Corrupt`: it is shown, never acted on.
- **Index:** `journal/index.json` is a cache only, rewritten with `QSaveFile` (the `settings_file.cpp:61` pattern). It is rebuilt from the `.gjl` files when it is missing or mismatched.
- **What was announced:** `journal/announced.txt`, one line for each kept file, damaged record, unclear result or drive that is away that the person has seen in the start-up report, or doesn't want to see again: the operation's number and a hash. It changes nothing but what is announced: the record stays, and with it all that it protects. Without it, or when it can't be written, they are announced again. Nothing else reads it.
- **Locks:** `journal/journal.lock` (`FileLock`, `src/app/file_lock.hpp`) serializes create, prune and index writes across processes. It is held for a folder listing and small writes only: records are read, and files deleted, without it, so a large journal doesn't hold up `list()` or another window. Each running operation holds `op-<id>.lock` for its lifetime. The OS releases it on crash, so "lock free and state not terminal" reliably means **interrupted**. There is no pid guessing.
- **IDs:** 64-bit, random high 32 bits plus a monotonic counter. They are never reused while a file with that id exists.
- **Bounds:** the `k*` constants. `begin` estimates the file from `itemCount` and `totalPathBytes`, and refuses before any mutation (`LimitExceeded`) when it can't fit. `kMaxJournalBytes` includes preimages. A preimage that does not fit after pruning refuses that item through `sealPreimage`. At 1 GiB, D7 can hold about 100 rotations of 10 MB JPEGs in one operation before it refuses; D7's brief carries the wording. Finished `SidecarWrite` operations are counted apart, up to five times `kMaxRetainedOperations`, and go before all others when the size limit needs room, so that ratings never push copies, moves or deletions out of the history (lead decision, December 25, 2026). Those that run have their place in that number from the beginning, so one that ends removes nothing. `begin` of a `SidecarWrite` records a grant for the earlier content together with the header, a small part of what is free, and the size limit counts it from then on. `sealPreimage` asks for more only when that isn't enough. Between the beginning of a write and the removal of the oldest one there can be one too many for each window, and after a crash until the next `begin`.
- **What may be deleted (lead decision, December 22, 2026).** A preimage or backup is deleted only when the journal can prove that its content exists elsewhere, or that the user no longer needs it because the operation finished or was undone. So pruning takes only operations that are finished, or interrupted and reconciled, in which every item has a known result and no file is held. `dismiss` returns `Conflict` while an Unknown item has a preimage. When nothing may be pruned and the size limit is reached, the new operation is refused with the reason.
- **Discard.** Records that are damaged, cut short, or have an item whose result stays unknown are never pruned, and `dismiss` refuses most of them. A full journal would then refuse sidecar writes for good. `discard` removes such a record and its copies, permanently and only after an explicit confirmation that names what is lost. `keptCopies` lists the copies and `saveCopy` writes one to a new file first. `discard` changes nothing outside the journal, and a refusal changes nothing at all. It takes the number of copies that the question named, and how many of them are open, and answers `Conflict` when one of the two is another by then. A copy that is there but can't be counted answers `Busy`. **It fails closed: whatever is unread, unreadable or unclear refuses,** because once the record is gone nothing names the file any more.
  - `Busy`: a window runs the operation, or the record or one of its copies can't be opened right now. That says nothing about the record: it is not called damaged, and nothing is deleted before everything can be.
  - `Conflict`: a newer version's record, or a file that the record names is still there, at a held name or as a partial whose source isn't proven untouched (such a partial counts as a kept copy). The caller gets the list. The user puts the file back or moves it first; for a damaged record, by hand.
  - `Unwritable`: a folder that the record names can't be read now, also the item's own source or target folder while its result is open. Nothing is removed, whatever the consent (lead decision, December 25, 2026): nobody can know what is there, and the drive may come back. The report says that the place can't be checked right now, and promises nothing about later: a drive can be gone for good, and without the drive's number a deleted folder looks like one that is away. Except on Windows, a drive can have another number once it was mounted again. When it is mounted at the recorded place, it counts as the same drive here and in `stillHeld`, but only for an item's own names (lead decision, December 30, 2026). A held or temporary name counts as away then, and so does a folder that the last look below has to search, because another drive at the same place says nothing about a file that was hidden on the first one. `BackupFinding::otherDrive` says so, and the report says that the drive has to be back as it was. A check doesn't rely on any of this: such an item keeps its unclear result. "This drive is gone for good" is 1.1. It offers "Don't show again", which only marks the entry as seen.
  - `Corrupt`: part of the record can't be read, so it may have named more files than the ones that were found.

  A damaged line never becomes readable. Without a way out, such a record would count towards the size limit for ever and in the end block every rating. So the last answer, and only that one, can be overridden with `DiscardConsent::AcceptUnreadable`, an enum so that no call passes it by accident. It needs a confirmation of its own: "Part of this record can't be read. If a photo was kept under another name, Glancelot can no longer find it." The report offers Save a copy first and says what will be removed. Before it goes ahead, `discard` looks once more: in every folder that the record can still name, for a file under one of Glancelot's own names (`.~gl<8 hex>.tmp`, `.~gb<8 hex>.tmp`, `.tmp_rename_<hex>`) that no other record mentions. If there is one, it refuses with `Conflict` and returns them, at most `kMaxBackupFindings`. If one of these folders is on a drive that is away, the answer is `Unwritable` as above. A folder that was deleted while its drive is there needs no search; when the record doesn't have the drive's number, any folder above it that can be read counts as the drive. A folder that can be reached but not listed can't be searched, and the second answer accepts that; the names that the record still has are looked for in any case. The search stops at a stop request; `discard` then answers `Cancelled` and removes nothing.
  From a damaged line, only a file or link under one of these names counts as kept, or one with the "(replaced)" name in the `replaced` field, and never a folder. A damaged byte can end a path early, and it would then name the photo folder. Anything else on such a line belongs to the part that can't be read.
- **What is still kept.** `stillHeld` answers this for one operation at any time, for the view that lists kept files (lead decision, December 24, 2026): a file on a drive that was already away at the last start, a file held by an operation that failed in this session, and names from a damaged record, none of which `reconcile` or `items` can give again. It searches like `discard`, so what it lists is what `discard` refuses for. It only reads: no file is moved and no byte of the journal changes. `notListed` counts the files that the list has no room for, and `away` names one place that can't be read now, which can also be the item's own source or target folder. A look at many operations takes one `listing` of the journal's folder and hands it to `stillHeld` and `keptCopies`; the last scan of a record is used again while its size and time are the same. That is for looking only. What starts or ends after the listing was taken shows at the next look, and `discard`, `restoreBackup` and `saveCopy` read everything anew. `trashBackup` does so too, except while many files of one record go to the trash in one action. Then it uses what it read for the file before, as long as the record, looked at under the operation's lock, is the same file with the same size, time and last line. The same goes for the listing of the kept copies, of which only the one of the file whose turn it is is looked at again. The entry that it added itself is not read back at once, but under the lock of the next file of the same record, and only when the record ends with exactly this entry. A look at the record in between reads that entry too, and keeps nothing. The entries of the file itself are always read from the disk. A change by another program in the middle of the record that keeps its file, size, time and last line is noticed only by the next action.
- **Listing.** `list(max)` always returns every operation that needs attention; `max` bounds the rest. An operation whose lock is taken is `inUse`: a window runs it, or, with `waiting`, looks at what an earlier check left open. The optional `Status` isn't Ok when the list may leave something out, because `journal.lock` or the folder can't be had now.
- **Reading:** `list` gives summaries; `items` pages an operation's intents and outcomes. Undo, **Retry remaining**, B4's restart recovery and the operation center's detail view all read through `items`. Nothing outside the class parses a `.gjl` file.
- **Privacy:** paths stay local in the user's profile and are never exported. The F058 diagnostics export (E2) redacts them.

- **Names that end in a dot or a space** (Windows): an intent with such a name in a path is refused, because most calls reach the neighbour without the ending. The one exception is the source of a copy, which nothing writes to, moves or removes, before or after a crash.

## Protocol every mutation service follows

1. Plan (existing snapshot step, ASSET-GROUP expansion), including `probe()` and, for an Overwrite, the trash probe below. The plan's summary decides what the confirmation says.
2. `begin(header)`. If it fails after the confirmation, nothing has mutated: return to the prompt once, with the journal notice, and go on only if the kind allows it.
3. For each batch of up to `kMaxIntentBatch` (64) items: `recordIntents`, then mutate exactly those items, then `recordOutcomes`. An in-place write (SidecarWrite, LosslessTransform) goes: write and sync the new content at `partialPath`, `sealPreimage`, then replace. The batch size is fixed; a storage-aware size would need measurements and the lead.
4. Copies and sidecar or transform writes go to `partialPath`, the existing COPY-SAFETY-01 temporary `.~gl<8 hex>.tmp` beside the target (`copy_safety::temporaryPathFor`). A verified copy is then renamed or replaced into place. B2 moves non-Overwrite copies onto this path too, replacing the direct write at `copy_move_service.cpp:928` and the `QFile::remove(destPath)` at `:1014`. **Reconcile deletes only three things, and only after the operation's lock is free:** a partial; a preimage, where the in-place table says so; and an extra hard link to a file that stays in place, with the proof the backup table requires. **An item that goes on under another name** because its own was taken keeps its open record until the new intent is on the disk; only then is it recorded as `Collision`. A complete copy may be the only one left, and a closed record can be pruned.
5. An item that holds an original under another name records that name in `backupPath` **before the step starts**: the Overwrite backup, and the `.tmp_rename_<id>` intermediate of a case-only rename (`mutation_service.cpp:182`). An item with a `backupPath` must not put an original in `partialPath`.
6. **When an item fails, its outcome is recorded before its partial is removed**, and a replace that left the original away is recorded as `OriginalDisplaced`. A partial is evidence that the new content never took the name.
7. **An item removes its own held file before its outcome is recorded.** `recordOutcomes` looks at the held names: a file that is still there is recorded as held, or as `OriginalDisplaced` when its own name is empty and the item isn't Done. **An in-place write removes its held file only with `removeBackup`,** which compares it with the content that `sealPreimage` copied. It answers `Conflict` unless the file at the target's name has the new content that `sealPreimage` recorded: after a replace that failed half way, another program's file may be there, and the held file may be the only copy of the original. Another program may save the file after the seal and before the replace. Then its version is what the replace moved to `backupPath`: it stays there, is recorded as held, and is reported at the next start. A service calls it only after a replace that succeeded, and `mutation_journal::replaceInPlace` does both. On Windows the comparison and the removal use one handle that shares no writes. On POSIX a write in the moment between them can't be excluded, nor, on a file system that stores times in coarse steps (FAT: 2 seconds), one of the same size in the same step as the last change. Finished operations are not searched later, because that would wake every drive they touched. **A new sidecar has no `backupPath`,** and `replaceInPlace` then never replaces anything: a file that another program put at the name since the plan stays, and the write fails.
8. `setState(Completed | Cancelled | Failed)`.
9. **A copy is `Done` only once the drive has it** (COPY-DURABLE, lead decision, December 25, 2026). The order is: write the contents, flush them, give the file its name, flush that (on Windows the file once more, elsewhere its folder), then record the outcome and report the item. The contents always go first. A new folder is flushed into its parent before it is `Done`, except on Windows, which has no call for that. A move also confirms the name of the folder that everything goes into, whether that was reached through a link or not. It asks once, with the first item, and looks before each further one whether an error was reported meanwhile. Not being allowed to open the folder above doesn't count, and Windows has no call for it either. If that folder can't be opened for another reason, such as too many open files, the item fails with `NotConfirmed` and the rest is `Cancelled` with `FolderNotChecked`; nothing is remembered. This holds for copies, moves to another drive, replacing copies and the last copy of a file that is gone, recorded or not.
   - **The drive reports an error:** the item is `Failed`, never `Done`, and the original stays. The new file is removed again while the original is proven to be there (see "A whole copy goes only while its original is there"). After an error for a folder, the rest of a move isn't tried and is `Cancelled` with `FolderNotSaved`; a copy goes on. After a replace the old file is gone, so the new one stays and the item is reported as unconfirmed; an in-place write then also leaves what it held (`replaceInPlace`). It does the same when the folder, or one above it, had an error before, and when nobody could ask, for example because there are too many open files or, on Windows, because another program has the new file. Only a missing permission to open the folder, or on Windows the file, doesn't count: that is so every time. A write without a backup name holds nothing, so there only an error that is reported now counts.
   - **What stays of a sidecar after such an error** (lead decision, December 31, 2026). The mark itself counts as saved in the app, with a note. The service knows only its own unbroken chain of writes, in memory, for each sidecar: the one copy that it kept itself in this run, and the content and the identity of the file that it put in place last. A write that isn't confirmed removes what it moved aside, with `removeBackup` and before its outcome, only if that is exactly the last file of the chain and the chain's copy is still there. In every other case it stays: one more copy, never one too few. A confirmed write (`replaceInPlace` gives no text) releases the chain's copy with `releaseBackup` only if it replaced exactly the last file of the chain. After a new file, another program's or window's version or anything unknown it releases nothing. Either way the chain ends there, and a copy that can't be removed then stays. The service never looks for copies in the journal and takes none over from an earlier run or from another window: they belong to the person, in the window for kept files. The price: after an error that the drive really reports, its folder counts as unsaved until the program starts again, and the chains end then. So one copy for each photo that was changed in that folder in that run stays until the person clears it, also when every later write is fine. There can be thousands, so the window for kept files has to offer clearing them together. One case is accepted in which a state that was saved again goes: another window, or this one by another path of the folder, kept the last file of this chain as its copy, the person deleted the sidecar and put that file back, and then this window writes again without a confirmation. The same is accepted in one window when nobody could ask the drive for a moment and the name of that last file was saved afterwards without a write of this service, as by renaming the photo and taking that back. The chain's own copy stays in both cases, and the sealed copy until its record is pruned.
   - **`releaseBackup`** removes the held file only while the sidecar has the new content, and only if the held file has the content that `sealPreimage` copied. A record without a `Done` item, which has nothing to undo, goes with its last copy, unless it still has the sealed copy of another of its items: then it is left to pruning. A version that another program saved at the last moment never matches, so it stays and is reported.
   - **An error for a folder counts until the program is started again** (lead decision, December 29, 2026), whichever part of the program got it: a copy, a move, New folder, an in-place write, recovery, or putting a file back or saving a kept copy. Nothing is moved into that folder or below it, on the same drive too: these items are `Cancelled` with `FolderNotSaved`, the originals stay, and the drive isn't asked. A copy still works, with the notice that it couldn't be confirmed. The folder is known by its volume and file number, so that a link or a second mount leads to the same one, and by its path as long as the same volume is there: another stick at the same letter or mount point is another folder. The volume is told by its serial number on Windows and by its device number elsewhere. A device number can be given again, so another stick may then wait until the restart; and the same stick can get a new one, which counts like a new start, because the system reads it anew. On Windows an error for a copied or replaced file counts for its folder, because the flush of a file covers its name there. An error because the drive is full counts like any other, also after space was freed; the message says to free some space and to restart. Beyond 1,000 such folders every folder counts as one. Only an error that the drive reports counts, never a folder that couldn't be opened. A new start of the program asks again, and a second running copy of it counts as a new start: it knows nothing of the first one's errors.
   - **"Not checked" is not "saved".** Inside the program the answer for a folder with an earlier error is `NotAsked`. A copy reports it with its notice, and a move doesn't accept it. An Overwrite takes `NotAsked` and "can't tell" for plain success. It isn't offered; B2-UNDO must handle both before it is.
   - **A folder that was moved or copied in part** is reported as `Incomplete`, with the reason when the rest wasn't tried, also when the journal could no longer record. If nothing of it was, the new folder is removed again and only the reason is reported.
   - **The drive can't tell,** as some network drives that have no such command: a copy is `Done`, because no error was reported and nothing better can be known, and one small notice per transfer says so. When the drive reports an error later in the same transfer, the notice gives that reason instead. A move stops there (lead decision, December 25, 2026): the item fails with `CannotConfirm`, the rest is `Cancelled` with the same reason, and the message says that copying works. What was moved with a confirmation before stays moved. The same holds for a new folder's own name.
   - **This one couldn't be checked,** because the new file or its folder couldn't be opened for the question: on Windows a virus scanner may have the file, elsewhere the folder may be writable but not readable. That says nothing about the drive. A copy is `Done`, with the same notice. In a move only this item fails, with `NotConfirmed`; its original stays, the message says that it can be tried again, and the move goes on with the next item. If the whole copy can't be removed either, it stays, and the item fails with `CopyNotChecked`, which says so. A copy with all its bytes that stays for another reason fails with `CopyNotSaved` when the drive reported an error for it, and otherwise with `CopyStays`; neither vouches for the copy, and both say to keep the original. They hold only while the source is known to be what was copied. When it differs by then, the code is `CopyDiffers`, and when the two couldn't be compared, `CopyNotCompared` (see the next point). `CopyLeft` means that not all of it was copied. Recovery counts such an answer as "can't tell", never as "yes".
   - **A whole copy goes only while its original is there** (lead decision, January 1, 2027). This holds for copies and moves, whatever ended them: a cancel, an error of the drive, or anything else. A copy is whole when the source was read to its end, also if it became longer or shorter meanwhile. The original is there when its path leads to the same file, by the rule in `src/core/same_file.hpp`, and that is looked at right before the copy would go, also after a wait for another program.
     - The same file with other content: it was edited in place. The copy is older, so it goes. The item fails with `Changed`, or with what ended the transfer before the edit was noticed.
     - Another file has the name, or nobody can tell. A program that saves by writing a new file and renaming it does the same. The copy stays, with `CopyDiffers`. On a drive whose file numbers or creation times prove nothing (FAT, exFAT, FUSE, network shares), an edit looks like another file, so the copy stays there too.
     - The original is gone, or can't be looked at: the copy stays, with `CopyUnconfirmed`.
     - The original is there, but it couldn't be read a second time to compare the two: the copy stays, with `CopyNotCompared`. A cancel during the comparison isn't that; then the copy goes.
     - With Overwrite the same holds for the copy, and the file that it was to replace stays untouched. Once the old file is replaced, the new one stays in any case.
     - A copy that stays gets its final name, or the next free number, and is an ordinary file. Only when it can't get any name does it keep the temporary one, read-only (see the directory sweep). The message then names it and says to rename it. `NotSaved:` after the code means that the drive reported an error when the copy was saved.
   - **Recovery asks too:** an item that it finds finished is `Done` only when the drive reports no error for its name. Otherwise it stays undecided, and an unfinished copy's second name stays, until the next start.
   - **A new folder that isn't saved** is removed again if this item made it and it is empty. If New folder can't remove it, the message says that it is still there. After an error for that place, a further New folder is created and recorded, and a notice that stays says that it couldn't be confirmed. Several of them share one notice.
   - **A large file is flushed on the way,** so that the progress doesn't run ahead of a slow drive and Cancel doesn't wait for all of it: first after 1 MB, then after what the drive takes in within about a tenth of a second, between 1 and 32 MB. On a drive where every flush has a high cost of its own, a step may take longer, up to about a second, so that copying doesn't become slow. Each file's last flush is measured too, and the next file goes on with the result. A cancelled copy isn't flushed.
   - **Closing waits for the copying thread for five seconds.** If the drive takes longer, the thread is left behind and ends with the program. The item has no outcome then. Its original is still there as long as the drive hasn't confirmed the copy; if it confirms it before the program has ended, a move still removes the original. The next start judges either case by the tables below.
   - **Recovery after an error:** once the drive reported an error for a folder, nothing in it or below it is settled until the program is started again. An original that is kept there under another name gets its own name beside it, and keeps both until then; where the drive has no second names, it isn't put back by itself before that. There are two exceptions, in which it moves in one step and has only its own name afterwards: the original whose own move brings the first error, and "Put back" by the person, both on Windows, where there are no second names, and for a folder, which never has two. A file without a file number counts as one that can't have two names. Before one of two names is removed, both are compared once more, because the drive may have taken long; without proof that they are one file, both stay. A saved copy whose name was taken meanwhile is `Conflict`. A file with both names can't be moved to the trash by its other name. An item whose original has its name again is settled only when that name is confirmed or the drive can't tell.
   - **A rename on one drive isn't flushed.** On a file system with a journal, such as NTFS or ext4, the file has its old name or its new one after a power cut. FAT and exFAT don't promise that.
   - **Folders made outside of a plan** (`mkpath` in `enqueueTransfer`) aren't flushed on their own. Nothing in the app starts such a transfer; flush them before a service does.

**The directory sweep.** `copy_safety::removeStaleTemporaries` spares only the current process's in-flight names (`copy_move_service.cpp:515`), so one window could remove another window's partial once every copy uses `.~gl`. With the journal available, reconcile owns partials and B2 stops calling the sweep at `:922`. **Amended (lead decision, December 24, 2026):** temporaries are removed only when Glancelot is sure that no record points to them. The sweep looks for its own name pattern, older than 24 hours. When it finds something, it asks the journal: one that a record names stays, and all stay while any record has an unreadable part, or while the journal folder is there and can't be opened. Where there is no journal folder at all, only the age counts. The rule doesn't depend on whether this operation is recorded: a full journal takes no new record, and one of its records may be all that names an old partial. B2's brief grants the matching change to the COPY-SAFETY-01 test. A record names a temporary by its file name, which is random, not by its whole path (lead decision, December 25, 2026): its folder may have been renamed since, or be reached through a junction or another drive letter. Two files with one such name are both kept. A session looks through a folder once, after the transfer that wrote into it, on a thread of its own: listing a folder of 10,000 files takes several times as long as copying one photo. A leftover is judged again on the open file right before it is removed: the same file, unchanged, still 24 hours old, and not used by a running copy of any process. A running copy shows itself: on Windows it has the temporary open for writing, and the removal opens it without sharing that; on POSIX the copy holds an exclusive `flock` on it, and the removal must get that lock. In doubt the file stays. **A finished copy that couldn't get its name** (lead decision, December 25, 2026) is made read-only: when neither its name nor a free one works and the original can't be found, and when reconcile leaves a partial because its original isn't proven to be there unchanged: it is gone, replaced or changed, it can't be read right now (its drive is missing, or another volume is in its place), or the record is damaged. A whole copy that fails with `CopyDiffers` or `CopyNotCompared` and has to keep its temporary name is made read-only too. This depends neither on the target nor on whether the record can be written now. Only a file under a temporary name of ours is marked, and not while it has a second name. The sweep leaves every read-only temporary alone. The person can open and rename it as any file. Reconcile still removes a read-only partial where its own rules allow it. Discard removes only the record: once the original is proven to be there again, it no longer refuses, and a read-only partial then stays on the drive until the person deletes it.

**Undo capability rules (set per item, at outcome time):**

| Item | Undo | Never |
| --- | --- | --- |
| Trash, with a trash token | `RestoreFromTrash`. POSIX token: `QFile::fileName()` after `moveToTrash` (`file_operation_service.cpp:173`). Windows token: the Recycle Bin item from `PostDeleteItem` (`:83`). Advertised on a platform only if B2's round-trip test passes there: trash a generated file, restore by token, compare bytes and identity. Otherwise that platform records the token and advertises `None` | When the token is missing at undo time (trash emptied or expired, or the platform gave no token): `Outcome::Missing`, reported, no fallback |
| Rename, same-volume move | `ReverseRename` / `ReverseMove` | When the moved file's identity no longer matches `resultIdentity`: `Changed` |
| Cross-volume move | `ReverseMove` (verified copy back, then the moved copy goes to trash, never to permanent delete) | When the source volume is gone |
| Copy | `TrashCopy` | Never a permanent delete of the copy |
| Copy or move with **Overwrite** | `RestoreFromTrash` when the replaced original reached the trash (below): `overwrittenTrashToken`. Otherwise `None` | The undo first trashes the current target, then restores the old one. It never overwrites |
| Permanent deletion | — | There is no permanent-delete path. If one is ever added, its undo is `None` by contract |
| SidecarWrite, LosslessTransform | `RestorePreimage` while the preimage is retained, for the life of the operation record. A sidecar that did not exist before has no preimage, and its undo is `TrashCopy` | After pruning |

An undo is a new operation with `undoOf` set. It reads the original through `items`, revalidates every item, and reports items that cannot be undone, never forcing them. The operation center advertises undo only when `undoAvailable != None` (FEATURE-OPPORTUNITIES section 13, Mutations: "Undo is advertised only when supported").

## Overwrite: the prompt and the replaced original

COPY-SAFETY-01 already keeps the original until a complete, verified copy replaces it. **No Overwrite prompt exists today:** nothing in `ui/` offers Overwrite, and the only caller, `CopyMoveService::pasteTo`, hardcodes `RenameBoth` (`copy_move_service.cpp:708`). **B2 builds the collision prompt** and is the first packet to offer Overwrite to the user. It applies the ui-design-skills, per AGENTS.md.

**Before the prompt.** The plan step runs `TrashBackend::probeTrash` on a worker, once per destination volume, and the plan's summary carries `replaceFate`:

| Probe | `replaceFate` | The prompt says | Consent |
| --- | --- | --- | --- |
| `Available` | `"trash"` | "Replaced files go to the <trashName>. You can undo this." | The ordinary confirmation |
| `Unavailable` or `Unknown` | `"permanent"` | "This location has no <trashName> that Glancelot can use. Replaced files are permanently deleted and can't be undone." | Explicit: a separate, unchecked confirmation that enables a button named "Permanently replace". `confirmTransfer(id, Overwrite, permanentReplaceConsent = true)`, and the header's `permanentReplaceConsented` records it. Without it, `confirmTransfer` returns false and nothing runs |

Consent counts only when the plan said `"permanent"`. On a `"trash"` plan the flag is ignored, because the user never saw that wording.

On POSIX the plan step also tests a hard link in the destination. A volume that can't make one reports `"permanent"`, even with a usable trash. A re-plan after a stop on that volume, or after a trash move refused on a volume whose probe says `Available`, also reports `"permanent"` for that volume for the rest of the process, so the user can always reach the consent the stop message asks for.

**At execution.** Each operation re-probes once per volume before its first replace, because a trash can change after the prompt.

| Situation | Result |
| --- | --- |
| Probe `Available` | Replace, keeping a backup (below), then move the replaced original to the trash. Undo `RestoreFromTrash` |
| Probe `Available`, and the trash move fails for any reason (`TrashUnavailable`, `InUse`, `Denied`, a full bin), whatever the consent | **Never removed.** The new file stays in place, and the old file stays where it is, under `replacedPath` or `backupPath`. The item is `Done` with undo `None` and a message naming that path. A `BackupFinding` with `TrashFailed` is raised, the operation stops, its remaining items are `Cancelled` with the reason, and its state is `Failed` |
| Probe not `Available`, consent counted | Replace, keeping a backup where the volume can, then remove the backup. Undo `None` |
| Probe not `Available`, no counted consent (the trash vanished after the prompt) | Stop before replacing. The target is unchanged, the item is `Failed` with "This location no longer has a <trashName>. Run this again to choose what happens to replaced files", and the remaining items are `Cancelled` |
| The volume can't keep a backup (`ReplaceFileW` unsupported, so the `replaceWithoutMerge` fallback at `copy_move_service.cpp:453`; POSIX without hard links), consent counted | The replace takes the fallback. Undo `None`. The consent wording already covers this |
| The volume can't keep a backup, no counted consent (`allowNoBackup` false; `link` fails) | Stop before replacing. The target is unchanged, the item is `Failed` with "This location can't keep the replaced file. Run this again and confirm permanent replacement", and the remaining items are `Cancelled` |

**Keeping the backup.**

- Windows: `ReplaceFileW` leaves the original at the `.~gb<8 hex>.tmp` backup name.
- POSIX: `rename(2)` leaves no backup. With a `backupPath`, the target is first renamed to it and the new file then takes the free name without replacing anything (B2-SLIM-B2). For a moment nothing has the name; a crash there is the "away" case of the backup table. A hard link followed by a replacing rename would keep the name filled, but would lose a version that another program saves between the two. Exchanging the two names would leave the original under a temporary name.
- On every system a backup under a name the caller chose is the caller's to remove, for in-place writes with `Operation::removeBackup`.
- Both, on the trash route: B2 renames the backup to `replacedPath` (`<stem> (replaced)<ext>` on the first free name, chosen before the intent is written, so the trash shows something recognisable), using a move that can't replace a name that appeared meanwhile, and moves it to the trash, instead of the `DeleteFileW` at `copy_move_service.cpp:444`. If the rename fails, it trashes the file under its backup name.

## Failure policy

When the journal cannot be opened or written (read-only profile, full disk, contention past the timeout), or an operation would exceed its limits (`LimitExceeded`):

- `requiresJournal(kind)` is true (sidecar writes, lossless transforms, batch rename, and asset-scope rename, which is `Kind::BatchRename`): the operation is refused and the UI says why. These exist only with the journal's protection.
- Otherwise (trash, copy, move, single-file rename, create folder, including Overwrite under COPY-SAFETY-01's protection): the operation works as it does today. The confirmation adds "Glancelot can't record this change, so it can't check it after a crash." (the wording of the B2-slim decision, line 5), with the reason and what helps. Nothing that touches an original runs unrecorded before the user has read this and agreed, so a move with nothing else to decide asks too (lead decision, December 24, 2026). This keeps read-only profiles and portable media working.
- The confirmation learns this from `probe()` at the plan step, and a `begin` failure afterwards returns to the prompt once, with the notice.
- Once an operation has begun, any failed `recordIntents` stops it before that batch mutates. Items already done stay recorded; the rest report `Cancelled` with the reason. It never continues unrecorded.

**Generation fencing.** `OperationSummary::revision` increments on each durable change, and UI models drop older revisions. Snapshot identities fence execution: a target that changed after confirmation is `Changed`, never mutated. Late outcomes from a cancelled worker are still recorded (that is the truth), but they cannot reopen a terminal state.

## Restart reconciliation (`reconcile`)

Runs on a worker after window claim, never blocking the UI, once per process start. It takes each operation that is interrupted (lock free, state not terminal) and not yet reconciled, and each operation with `displaced` or `heldBackups` items. A pass appends its outcomes and a `{"type":"state","reconciled":true}` record, which sets `OperationSummary::reconciled`, so the next start or another process finds nothing left to resolve. A `Restored` report is therefore made once. Operations that still hold a backup are revisited each start, only to report it.

**Out of reach.** An item whose drive, folder or file can't be read stays undecided, its operation isn't marked `reconciled`, and it is looked at again at every start. It is reported once, and again only when what is out of reach changes (`waiting`). This also goes for a held file while its drive is away.

**Damaged and cut records.** The path rules hold for reading as for recording (`intentProblem`). Besides the rules above: every path that is written to is absolute and in its clean form; the target of a copy, a move or a new folder is inside the header's `destination`, when there is one; `overwritten` names the target; a held file is beside its original and has one of Glancelot's own names. On Windows, names are compared as the system does it. For reading as for recording: a record with a line that breaks one is damaged, whatever its checksums say, and no file of it is touched. The copy in the journal is compared by name there, because the settings folder may have been moved. A record is damaged when a line is bad that is not just torn off at its end, and cut short when a kept copy belongs to no item it names. Reconcile acts on neither, not even on their intact items, because a later line may have said something else. It lists them in `damaged` at every start and counts the items they can't answer for as unknown. It reads on past the damage, because every line has its own checksum, and takes from a damaged line the paths that can still be made out. Each file that is at a held name found that way, and each partial that isn't proven worthless, is reported as `RecordDamaged`; one more finding without a path says that part of the record couldn't be read. A record that can't be opened right now is not damaged: it is left for the next start. A damaged record blocks nothing else: other operations go on being recorded beside it. Put back and Move to Trash return `Corrupt`; the user moves the file by hand, then `discard` removes the record.

**Identity.** Throughout this contract, an identity with no file index is no identity: `FileIdentity` is the raw volume and file index (`src/core/file_operations.cpp:106`), some redirectors report no index (`copy_move_service.cpp:388`), and two different files on such a volume would compare equal. It never counts as a match. A row that needs a match then uses size and modified where it says so, and otherwise falls through. The same rule applies to the revalidation at execution and at undo.

**Unknown items**, by kind, with exact stats only, except that the in-place table also reads checksums. The first matching row wins.

*Trash:*

| Evidence | Result |
| --- | --- |
| Source intact with the snapshot identity | Not started |
| Source gone, trash token recorded | Done, with the token's undo |
| Source gone, no token | Done, undo `None` |
| Anything else, such as a source replaced after the crash | Unknown, with evidence |

*Copy, Move, Rename, BatchRename, Overwrite:*

| Evidence | Result |
| --- | --- |
| `overwritten` set, and the target still has its identity | Not started. A same-size target that was never replaced is not "done". A partial is removed |
| Partial present, target not holding the new file, and the source unchanged by identity, size and modified | The partial is removed; not started |
| Partial present, and the source gone, replaced or edited | Unknown, and the partial stays: it may be all that is left of the file |
| Source intact and no target | Not started |
| Target present with the snapshot size, and for a move or rename the source gone | Done. Its result identity is recorded |
| Anything else | Unknown, with evidence in `message` |

*CreateFolder:*

| Evidence | Result |
| --- | --- |
| Folder absent | Not started |
| Folder present | Done, undo `None`; a folder's identity can't prove who made it |

*SidecarWrite, LosslessTransform (`source == target`).* This is decided by content, because the seal records a checksum and a same-size write is ordinary here: a rating going from 3 to 4 keeps its size. Sealed means a `preimage` record exists and the file's checksum matches it. The record also holds the checksum of the new content. **Done needs that content at the name**; anything else there is another program's work, and the preimage may be the last copy of the original. A partial is removed when the result is not started. A write that is known not to have landed (`OriginalDisplaced`, or an original that was just moved back) is never Done: content that differs is Unknown, and the preimage stays.

| Evidence | Result |
| --- | --- |
| Preimage sealed, and the target's checksum equals it | Not started; the preimage is removed |
| Target present and differs, and the partial is still there: something else wrote it before the replace landed | Unknown; the partial and the preimage stay |
| Preimage sealed, and the target has the sealed new content | Done, undo `RestorePreimage` |
| Preimage sealed, and the target has any other content | Unknown; the preimage stays |
| Preimage path recorded but not sealed, and the target matches `source` on size and modified, and on identity where the volume has one | Not started, since the protocol seals before it mutates; the unsealed file is removed |
| No preimage recorded (a new sidecar), target absent | Not started |
| No preimage recorded (a new sidecar), the target has the sealed new content | Done, undo `TrashCopy` |
| No preimage recorded (a new sidecar), the target has any other content, or nothing was sealed | Unknown |
| Preimage missing or bad, or unsealed with a target that differs | Unknown, with evidence |

Reconcile never retries. The operation center shows something like "Interrupted: 37 done, 61 not started, 2 unknown", with **Retry remaining** (a new operation over the not-started items, read through `items`, re-planned and re-confirmed, so a Done transform is never applied twice) and **Dismiss**.

**Split assets.** An asset rename interrupted partway is reported as "<stem> is split: renamed A, not B", with **Retry remaining**. Reversing members after a failure is a new operation with `undoOf`, so a crash during the reversal reconciles the same way.

**Backups left by a crash or error 1177 inside `ReplaceFileW` (COPY-SAFETY-01 review N1, lead decision).** `ReplaceFileW` renames the target to the backup, then moves the replacement into place. A crash between the two, or a 1177 whose move back failed (`originalDisplaced`, `copy_move_service.cpp:990`), leaves the target name empty and the original in `.~gb<8 hex>.tmp`. That name is hidden from the grid, and the random name can only be found through the journal, which is why step 5 above is durable first. A non-crash 1177 records `Outcome::OriginalDisplaced` and is handled here on the next start, and in the operation center at once.

For each item whose `backupPath` or `replacedPath` still exists, the recorded original is `overwritten` when set and `source` otherwise. Its **original name** is that snapshot's path: the Overwrite target, or for a case-only rename the source spelling, not the new case.

| Original name | The file at the backup | Action | Reported as |
| --- | --- | --- | --- |
| Empty | Identity and size match the recorded original (size and modified when the volume reports no identity) | Moved back with `MoveFileExW` and no replace flag, or `link` then `unlink` on POSIX, so it can never overwrite | `Restored`, once: "<name> was put back after an interrupted replace." The item is then not started, or `OriginalDisplaced` resolved |
| Empty | Does not match | Nothing moves | `IdentityMismatch` |
| Empty | Matches, but the move fails | Nothing else changes | `RestoreFailed`, with the reason and the full backup path |
| Occupied | Proven the same file: `copy_safety::compareFileIdentity(backup, target) == Same`, and on POSIX a link count of at least 2 (a crash after the hard link and before the rename). `Unknown` is not proof and falls through to the rows below | The extra name is unlinked; no data moves, and the target still holds the file. The item is not started | Nothing to report |
| Occupied | A different file, and the operation recorded a `TrashFailed` | The target is never touched | `TrashFailed`: "The older copy of <name> couldn't go to the <trashName>. It is still in this folder as <file>." |
| Occupied | A different file | The target is never touched | `TargetOccupied`: "An older copy of <name> is still in this folder as <backup>." |

The operation center lists each non-restored finding with **Show in folder**, **Put back** (`restoreBackup`, only when the original name is free and the file there is the recorded original; otherwise `Code::Conflict`, and nothing is changed; `Code::Unconfirmed` when the file has its name again, but the drive reported an error for that or the other name can't be removed) and **Move to Trash** (`trashBackup`). Neither can delete permanently. `dismiss` returns `Code::Conflict` while a finding's backup still exists, and pruning never drops such an operation, because its record is the only pointer to the original.

**Backups the journal can't know.** A `.~gb` file from before B2 ships, or from an Overwrite run while the journal was unavailable, has no record. Reconcile does not scan disks for them: that would wake sleeping drives and stall on network shares, and the random name does not say which file it belonged to. They stay safe where they are, because nothing sweeps them, and an unrecoverable 1177 already named the file in its message. No part of the app points to them, but the switch for hidden files and folders in Settings makes them visible in the grid (A7A).

### What the start-up check shows

`RestartReport` (`src/app/restart_report.hpp`) owns the journal of the app and calls `reconcile` for it.

- **Recording starts first, the check comes later.** `install()` reads and writes nothing, so it runs before any file service does. `check()` reconciles on a worker after the first picture. In safe mode it runs only when the user asks; operations are recorded there as usual, in the same journal, because the settings folder of safe mode is deleted when it ends. The list of kept files can be looked at without a check.
- **Looking makes no files.** The start-up check and the list don't make the `journal` folder. It is made when a change to files is prepared.
- **What the check settled is announced once:** an interrupted operation whose items all have a result now, and a file that was put back.
- **What stays open is announced at every start until the user has had it in front of them** (`announcementShown`): a file that is still held, a damaged record, a result that stayed unclear. Then it isn't announced again, but it stays in the list. A drive that is away has a mark of its own, so a file that nobody has seen yet is announced as out of reach, and once more when its drive is back; after that, unplugging and plugging in say nothing new. The same holds for an unclear result that was seen. "Don't show again" sets the same marks for one row.
- **What the check found is said without stopping anyone** (lead decision, December 30, 2026). When something is kept or unclear, a notice stays until it is closed. It has one button, "Show", which opens the window, and it takes neither the focus nor a key. The report counts as seen (`announcementShown`) once the window was open in a window that isn't minimized, or when the person closed the notice with its own button, never because the app closed. When nothing is kept or unclear, a short ordinary notice says it once.
- **The window** (`ui/RestartReport.qml`) opens with that button or with the command "Show files kept after an interruption". By itself it opens only once per session, when a change couldn't be recorded because the journal is full (`journalFull`), and waits until no other dialog, menu, slideshow or text entry is in the way.
- **Files come first** in the window: what may be about a lost file, then what was put back, interrupted changes, unclear results, and earlier versions last. What isn't listed is counted.
- **Unclear results without a file** are listed on their own. Their record can go only one by one and when the user says so: a file it names may just have moved with its folder, and then the record holds the only name to look for. Such an operation has a row whatever else it keeps, also when the list is full.
- **Every row says how many copies Discard would remove** with the operation, and how many of them are of files without a clear result, listed or not. When that isn't known now, Discard isn't offered. Both numbers go back with the answer, so nothing is removed that the question didn't name. The service looks again by itself while something is in use, and asks no other drive for that.
- **What can't be read just now is said:** the state is "partly" while another window has a record that an earlier check left open, or `journal.lock` or the folder can't be had. The service looks again by itself, after 5 seconds and then less often, up to once a minute.
- **Closing the app** waits at most a second for a check that hangs on a drive. The worker is left behind with all it uses, and the next start checks again.

## Failure and cancellation

| Case | Result |
| --- | --- |
| Cancel | Honoured between items, so no intent is recorded beyond the current batch. An item already handed to the OS completes and gets its real outcome. A cancelled copy removes its partial and leaves the target untouched |
| Item failure | Per-item outcome; the operation continues, except for the Overwrite stops above. Summary counts are right and undo covers Done items only |
| Replaced original can't reach the trash | Never removed; the operation stops and reports (see "At execution") |
| Process death | The record stays Interrupted. The lock is released by the OS; the next start reconciles |
| Another process still running the operation | Its lock is held, so it is not reconciled |
| Two processes reconcile at once | `journal.lock` lets one win; the other finds the `reconciled` record and nothing left |
| Volume with no file index | Identities never match. A held backup is reported, not removed, and an in-place write is decided by checksum |
| Corrupt operation file, or one that is cut short | Listed as `damaged`, never acted on. `items` returns the good prefix. Files that any readable part names are reported, and so is a part that can't be read |
| Unknown future `v` | Read-only |
| Limits exceeded | `LimitExceeded` before any mutation, then the failure policy above |
| Reconcile cancelled at shutdown | Unprocessed operations stay Interrupted and are reconciled next start |

## Migration without behaviour change

- B2 introduces the journal behind the existing services. `FileOperationService` writes a header at `confirm`, intents and outcomes around `executeDeletion` items (a progress callback hook already exists per item), and records `trashToken` once `TrashBackend` returns it.
- Results, signals and wording stay identical, with these deliberate, listed changes: the unjournaled notice, the new Overwrite prompt, the replaced original going to the trash, and the reports above. The journal adds records, not behaviour.
- `CopyMoveService` and `MutationService` adopt the protocol in B2. `TransferHud` is replaced by the operation center over `list()` in the same packet. `enqueueTransfer` stays for existing callers; called with Overwrite it behaves as "no consent".
- Recovery precedent reused: the explicit directory namespace, `FileLock`, SHA-256 integrity, `QSaveFile` for the index, and "a sealed preimage precedes replacement" (`recovery::apply`, `settings_recovery.hpp:115`) for sidecar and transform writes.

## Acceptance tests B2 must pass

`tests/operation_journal_tests.cpp`; fake backends, generated files, temp profile.

- **Format:** round-trip of each record type; torn last line ignored and truncated; checksum failure in the middle marks the operation Corrupt and leaves it untouched; unknown future `v` is read-only; an operation too large for `kMaxOperationFileBytes` (from `totalPathBytes`) and too many items are refused before mutation.
- **Reading items:** paging across a batch boundary; empty past the end; `Conflict` for an unknown id; a Corrupt file returns its good prefix; undo and **Retry remaining** work from a fresh process using only `items`.
- **Durability ordering:** test hooks kill the worker between intent and mutation, between mutation and outcome, and mid-copy. Reconcile yields not started, done and not started (partial removed) respectively.
- **Restart reconciliation:** a separate process holds the op lock, so the operation is not reconciled (owner alive); the lock is released by process exit, so it is reconciled; two processes reconcile at once and only one wins `journal.lock`; a second start finds `reconciled` and repeats nothing; a source replaced after the crash stays Unknown with evidence; a same-size Overwrite killed before the replace is not started, not done; a killed Trash with no token is Done with undo `None`.
- **Overwrite prompt and fate (fake backend):**
  - `Available` gives `replaceFate` `"trash"` before `confirmTransfer`; `Unavailable` and `Unknown` give `"permanent"`, and the UI test finds the permanent wording in the prompt;
  - `confirmTransfer` with `"permanent"` and no consent returns false, and nothing runs;
  - `confirmTransfer` on a `"trash"` plan with the consent flag set, and the trash vanishing before execution: the flag is ignored, the target is unchanged and the operation stops;
  - on a volume that refused its trash, and POSIX without hard links, a re-plan reports `"permanent"`, so the consent can be given;
  - with consent on `Unavailable`, the target is replaced, the old copy is gone, undo is `None` and the header records the consent;
  - `trashBackup` reaches the fake passed to `open`;
  - `Available` at the plan with the trash move failing, for each of `TrashUnavailable`, `InUse` and `Denied`: the old copy still exists, the item is `Done` with undo `None`, a `TrashFailed` finding names the path, the remaining items are `Cancelled`, and the finding survives a restart;
  - `Available` at the plan and `Unavailable` at execution, no consent: the target is unchanged and the operation stops;
  - `FaultPoint::ReplaceUnsupported`: without consent the target is unchanged and the item fails with the wording; with consent the fallback runs;
  - POSIX with `link` failing: the same two results.
- **Backup recovery (Windows, plus POSIX with hand-made files for the portable logic):** using `copy_safety::setFaultHookForTesting`:
  - `FaultPoint::ReplacePartial` followed by a process kill: the next start restores the original, its bytes and identity match the snapshot, and one `Restored` report appears;
  - `ReplacePartial` plus a failing `RestoreBackup` (a real `OriginalDisplaced`, no crash): the outcome is recorded, and the next start restores it;
  - a kill after the replacement took the target name: the target is untouched and `TargetOccupied` is reported; **Move to Trash** reaches the fake backend, and `restoreBackup` returns `Conflict`;
  - a kill between the rename to `replacedPath` and the trash move: the file is found under that name and reported;
  - a file at the backup path with another identity: `IdentityMismatch`, nothing moves;
  - POSIX, a kill after the hard link and before the rename: the extra name is removed, the target's bytes and identity are unchanged and nothing is reported;
  - an injected identity that reports no file index, with a different file at the target, including after a `TrashFailed`: the backup survives and is reported;
  - the backup vanished before start: no finding and no error;
  - the move back denied: `RestoreFailed` with the path, and the original still at the backup path;
  - `dismiss` is refused and pruning skips the operation while the backup exists, and both proceed once it is resolved;
  - a backup with no journal record is never touched or reported.
- **A copy is on the drive before it is `Done`:** the order of flush, name, outcome and report, with and without a journal; a failure at each flush; a drive without the command; a large file; kills at every step (`aCopyIsOnTheDriveBeforeItCounts` and the tests after it in `operation_journal_service_tests`).
- **Intent ordering:** the backup path is durable before `ReplaceFileW` starts, proven by a kill hook at the replace.
- **Case-only rename:** a kill between the two steps restores the original spelling through the same table, and the file is never deleted as a partial.
- **Preimages (SidecarWrite and LosslessTransform):**
  - kill hooks between the intent and the seal, between the seal and the replace, and between the replace and the outcome give not started, not started with the preimage removed, and Done with `RestorePreimage`;
  - a bad preimage checksum after a replace stays Unknown, and **Retry remaining** does not offer the item;
  - with an injected identity that reports no file index, a same-size write killed after the replace is Done with `RestorePreimage`: the preimage survives and retry doesn't transform twice;
  - the same write killed before the replace is not started, and the preimage is removed;
  - retry never transforms a Done item twice;
  - a new sidecar has no preimage, and its undo moves it to the trash;
  - `sealPreimage` over the journal cap returns `LimitExceeded` and the item doesn't run.
- **Partial failure:** a 10-item move with item 4 denied and item 7 in use. Per-item outcomes are recorded, the summary counts are right, and undo is offered for the Done items only.
- **Undo availability:** five existing sidecars (`RestorePreimage`) and five new ones (`TrashCopy`) offer undo, as the union; one Done item with `None` offers none.
- **Undo:** restore from the trash with a fake token; token gone (expired trash) gives Missing and no fallback; renamed back; copy trashed, never removed; the moved file changed after the move gives Changed and is skipped; an Overwrite whose old copy reached the trash restores it after trashing the new one; an Overwrite with permanent consent advertises no undo.
- **Trash round trip (native):** on each platform, a real trash and restore by token, or a recorded `None` with the reason. `probeTrash` against a real volume returns `Available` on the gate machine's system drive.
- **Asset rename:** a kill partway reports the split; a kill during a reversal does too; with the journal unavailable an asset rename is refused; a failure on the second member reverses the first and reports it; a fault that blocks the reversal reports the exact state; a target collision blocks the whole rename before any mutation.
- **Asset Overwrite:** an asset Copy onto a folder where two members collide asks once, and an injected replace fault on one member keeps that member's target byte-identical while the report names it.
- **Cancellation:** cancel between batches, so no intent is recorded beyond the batch; cancel during a copy, so the partial is removed and the original target is untouched.
- **Sweep:** a temporary younger than 24 hours survives; an older one goes only when every record can be read and none names it, or when there is no journal folder. A read-only one always stays. A folder is looked through once per session, and neither a transfer nor closing waits for it.
- **Bounds and pruning:** the 201st completed operation prunes the oldest; operations with an unknown item and those holding a backup are never pruned; the `kMaxJournalBytes` cap holds, including preimages.
- **Journal unavailable:** a read-only journal directory, a full-disk simulation and a `LimitExceeded`. `probe()` makes the notice appear in the confirmation; trash, copy, move, single-file rename and create folder run with the notice and no undo; sidecar write, lossless transform, batch rename and asset rename are refused with the reason and attempt no mutation. A write failure mid-operation stops before the next batch mutates. A `begin` failure after the confirmation returns to the prompt once.
- **COPY-SAFETY-01 regression:** every `copy_safety` and `copy_move` test passes, changed only by the sweep and the granted test migration, with every assertion on target bytes, attributes and permissions kept. `.~gb` files are still never swept by `removeStaleTemporaries`.

## Not covered

- No automatic retry or resume after restart. Every re-execution is re-planned and re-confirmed.
- No undo for permanent deletion, expired trash, overwrites without a trashed original, or external changes.
- No journaling of view state, settings (recovery already covers those) or caches.
- No cross-machine sync, history UI beyond the operation center, or export of path lists.
- No transactional rollback across items: each item is atomic on its own, and the batch is not. The one exception is asset rename, which reverses its members (see ASSET-GROUP).
- No disk scan for backups without a journal record.
