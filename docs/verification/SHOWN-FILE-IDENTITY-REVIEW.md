# SHOWN-FILE-IDENTITY review

- **Reviewed:** `9c725345af76defe84ab88130562aa0b6b94fd81` (PR 162) against `7bf51f3e1c87f1949477334fb7d0fccbc740f58a` (PR 155, not in scope)
- **Method:** by reading only. Nothing was built or run
- **Verdict:** CHANGES REQUIRED

What was asked for: a command names the file that was shown, and if the name belongs to another one by now, it's refused.

## Blocking

**R1. Creation time where the number can't tell** (`src/core/same_file.hpp`, `matchSeen`, lines 82-97). FAT and exFAT under Linux report a change time, so they take the first branch and not the FAT rule in the `else if`. With `Numbers::Unsure`, that branch goes on to size and modified time without looking at the creation time. Under Linux, both file systems keep the creation time with the file, also through a rename (Linux 6.12: `fat_getattr`, `vfat_rename`, `exfat_getattr`).

- Needed: on FAT and exFAT where the creation time doesn't travel, two known creation times that differ mean another file, as the `else if` says already. What holds for shares, and for an equal number on NTFS, stays.
- Test rows for it, beside "another number, equal contents" and "the number of a file that is gone".

**R2. `keepNumber` and a number that another entry had** (`src/app/fs_revision.hpp:83-88` and `196-207`, `src/app/fs_monitor.hpp`, `keepImageNumber`). It takes an equal change time as a sign that nothing happened to the file. On FAT under Linux the change time is always the modified time (`fat_truncate_time`), and a rename doesn't move it.

- Needed: the earlier number isn't kept if the new one belonged to another entry of the earlier look. This goes for the photo's own look too.
- A test with two entries whose numbers are exchanged while everything else is equal.
- "Every write and every rename moves it" in `same_file.hpp` needs this exception.

**R3. The record and the thumbnail of a row** (`src/app/directory_entry_model.cpp:586`). `apply()` takes a new record with every listing, but thumbnails are only renewed with the epoch. `setSort` and `setActive` list the folder again within one epoch, so the two can come from different looks.

- Needed: a record is never newer than the thumbnail it stands for. `release()` gives the record away, so a comparison with the earlier listing has to survive that.
- A test that lists the folder again in another order, and one that hides and shows the grid.

**R4. A followed name needs a proof** (`src/app/fs_revision.hpp:79-83`, `renamedItem`). With another creation time, it accepts an equal number, size and modified time. Its comment says that some shares give a number out again, and `same_file.hpp` calls size and time "a hint, no proof". The photo on screen, the selection and the cursor all follow this answer.

- Needed: this branch only where the volume's numbers last (`numbersOf`). Its callers run on workers, so they can ask.
- A test row with numbers that don't last.

## Not blocking

- **N1. A test that depends on speed.** `numbersThatChangeByThemselves` doesn't set `baselineDeadlineMs`. If the watcher's first look takes longer than 100 ms, the photo is decoded once more by design, perhaps after `before = reads`. The row "made up" then fails. Set a long deadline in the hooks. Please fix this in the same round.
- **N2. Many refused files.** In `buildPlan`, each refused file goes through all requested paths and converts each one (`file_operation_service.cpp`, the `erase_if` in the loop), without a look at a cancel. A set of the refused paths does it in one pass.
- **N3. Planning the rest.** `buildTransferPlan` builds `rest` from `expansion.included`. What the limit of 100,000 items left out is then missing from the second plan's list. Start from `requested`, as `buildPlan` does.
- **N4. Words.** "It's another photo by now" also appears for a sidecar, a video or any other file of the grid. "Another file" is always right.
- **N5. The way out.** If the new version of the open photo can't be read, the earlier picture and its record stay, so a second try from the photo view is refused as well. "Check it, then try again" doesn't help there. The grid does.
- **N6. Marked files on Windows.** `matchSeen` compares `link` before the number, and `link` is any reparse point. If a sync program marks a file that was shown without the mark, the same file counts as another one. Microsoft's pages disagree on whether an app like this one sees such marks, so this needs a try on Windows. Letting an equal, lasting number with an equal creation time decide first would settle it.

## Checked, no finding

- Delete, copy, move, rename and export compare the record with the same snapshot that is checked again before the change. The new last checks come after the journal entry and before the rename or the first read, and a refusal closes that entry. Undo and recovery are unchanged.
- Cut and copy keep the record of the key press. Another choice of files in an open question uses the same record.
- The photo on screen: picture and record are always set together, also from the cache, and both stay when the photo is read again.
- Planning again ends, because the requested files get fewer each time. Each file is named once. A refused companion stays and is named, and the others go on, as the asset contract says.
- The record is shared, not copied, and it stays valid when the listing is replaced. Paths are looked up on the workers.
- Protocol 4: both sides check the number. An incomplete answer counts as unknown. No other open branch uses 4 now.
- NTFS: an edit, and a creation time handed on within 15 seconds, are judged as the handoff's table says. A file saved by replacing is refused until the folder is looked at again. That is the right choice, because nothing tells the two cases apart.
- No compile error found for GCC or MSVC. The tests change files only inside folders that they made, and they have no fixed sleeps.

## Unverified

- Everything that needs a build or a run, and the fault rows of the handoff
- Real FAT, exFAT and network drives, ReFS, and the time for 20,000 files
