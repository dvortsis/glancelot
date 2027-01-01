# LONG-PATHS part 1: review

- **Verdict: APPROVED** on `4b0cb2a5` in [round 2](#round-2). Round 1, which follows first, asked for changes.
- **PR:** [dvortsis/glancelot#110](https://github.com/dvortsis/glancelot/pull/110)
- **Reviewed:** `f3cfa41bea83636b264604a1813002d7654c436e..181965cc8a852dcaff11333aeebea0279c6cd2e2` (code tip `f666d46d`)
- **Built and run:** `d1dfd268`, on Windows 11, Qt 6.8.3, MSVC 2022. The later part, `d1dfd268..181965cc`, was read but not built or run.
- **Reviewer:** a fresh session that wrote none of this code

The rule is right, and copy, move, rename, new folder, the export of a list, the journal and the clipboard ask it before they change or hand over anything. Two places in this PR's scope don't hold it yet.

In the examples, "trip." and "trip" are two folders, and "the neighbour" is the one without the ending.

## Blocking

### 1. The export of the settings doesn't ask the rule

`exportSettings()` in `src/app/settings_file.cpp` gives the chosen path straight to `QSaveFile`. The handoff's table of commands doesn't list it.

Reproduced: `trip/x.json` holds "other", and the settings are exported to `trip./x.json`.

```
exportSettings ok true "" neighbour now "{\n    \"schema\": 1\n}\n" named one exists false
```

It reports success, the neighbour's file is replaced, and the named file doesn't exist.

**Fix:** refuse with `name_guard::refusal` before the file is opened, with a test for both endings that compares the neighbour before and after.

### 2. The check of the shell's item can accept an item that the shell resolves to the neighbour

`platform_trash::isTarget` takes the path that the shell found and reads its identity through `systemPath()`, which is exact. The shell doesn't use that form. A short (8.3) name has no ending to refuse, so it passes the text checks, and the shell expands it to the long name.

Reproduced with a folder and with a file called "holiday trip " (a space at the end), given by its short name. `planDeletion` accepts it. Then:

```
shortLeaf(space folder) found ends "\\holiday trip " isTarget true an ordinary call on what the shell found reaches THE NEIGHBOUR
shortLeaf(space folder) shell move 0 0 aborted false odd still there true neighbour still there false
shortLeaf(space file) found ends "\\holiday trip " isTarget true an ordinary call on what the shell found reaches THE NEIGHBOUR
shortLeaf(space file) shell move 0 0 aborted false odd still there true neighbour still there false
```

"shell move" is an `IFileOperation::MoveItem` of that same item to another folder inside the test's own folder: the shell took the neighbour. No delete was run. With a dot at the end `isTarget` says no, so that case is already refused.

**Fix:** `isTarget` returns false when `detail::ambiguousName(found)`, with a test that uses a short name, and skips on a drive that makes none.

## Decided by the lead

### 3. Very long paths: reading has changed

The handoff says that very long paths behave as before. The decoder now uses `openSharedRead`, which falls back to `QFile`, and that reads them. A photo with a path of 295 characters:

```
batch 14 decoder: {"error":"Cannot read this file.","id":1,"phase":"error"}
this PR:          {"bytes":2400,"height":20,"id":1,"phase":"thumb","width":30}
```

The full decode changes in the same way. A delete of that photo is still refused at the plan (0 targets).

**Decision:** accepted, as an improvement. The handoff is to be corrected, and a test is to hold that nothing else changed for such paths.

### 4. Opening a path that isn't in its simplest form shows the neighbour

`ViewerController::open()` and `openFolder()` pass the path through `QFileInfo::absoluteFilePath()`. For a path that isn't clean, Qt asks Windows, which drops the ending before any check sees it:

```
"/trip./a.png"        -> "/trip./a.png"
"/./trip./a.png"      -> "/trip/a.png"
"/y/../trip./a.png"   -> "/trip/a.png"
"//trip./a.png"       -> "/trip/a.png"
"C:trip./a.png"       -> "/trip/a.png"
```

A path from the root without a drive letter does the same. This was measured on `QFileInfo`; the two callers were read, not run. The path shown afterwards is the neighbour's too, so the picture and its path agree.

**Decision:** in this round if it can be done in one place, with our own cleaning of the path; otherwise in part 2.

## Not blocking

5. **File systems without file numbers:** `isTarget` and `executeDeletion` compare numbers only. Where a drive reports 0 for every file, two files of one kind count as the same, so the check allows the delete. The text check still refuses names with an ending. Worth a sentence in the handoff, or a refusal for the number 0. Not run on such a drive.
6. **The time between the check and the delete:** `isTarget` runs right before the shell is asked, but an item can still be exchanged in between. The handoff should say that this gap is small, not closed.

## What was checked and holds

- **Name forms:** every name of one to four characters out of `a`, `.`, space, `:`, `~`, a no-break space and a tab was compared with `GetFullPathNameW`, as a folder and as the last name. Wherever Windows changes the path, the rule refuses it. Unicode spaces aren't refused, and a rename inside a folder that ends in a no-break space works.
- **A folder that contains such names:** moved on one drive, all four files arrived with their own content. Moved to another drive letter, the ordinary ones moved, the others were refused, reported and stayed. Deleted into a pretend bin that renames the folder, the two files with an ending were there with their own content. How the real shell goes through such a folder wasn't run.
- **A drive letter whose target is such a folder:** reading, the shell's item and a rename all reach the right folder, and the neighbour is unchanged.
- **The folder watch's snapshot** lists the named folder's own files.
- **Nothing here makes a permanent delete possible:** the refusal in the shell's sink is unchanged, and very long paths get no target.
- **`d1dfd268..181965cc` (read only):** Copy file refuses the whole list before the clipboard is touched, also for the open photo when no list is given. The two status texts and the start folder of the export dialog are right.
- **Tests:** no fixed sleeps, each works in its own folder and removes it, and the drive letter is removed again. The messages are clear.

## Output

```
$ distinct_names_tests   (d1dfd268)
Totals: 51 passed, 0 failed, 1 skipped, 0 blacklisted, 4346ms

$ the reviewer's own probe, built against d1dfd268 (not committed)
Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 1961ms
```

The probe mostly prints what happens, so its passes don't contradict the findings above.

Listing 20,000 files, middle of 15 runs, in milliseconds. Other builds ran at the same time, and the spread is larger than any difference, so this shows no clear slowdown and proves none is absent:

| | listDirectory | openDirectory | open | fs_watch snapshot |
| --- | --- | --- | --- | --- |
| before | 103, 85, 68 | 2113, 1689, 1412 | 1620, 1505, 2774 | 804, 843, 1534 |
| after | 57, 149, 68 | 1391, 1590, 2508 | 1574, 1678, 2559 | 934, 935, 1647 |

The snapshot was slower after the change in all three pairs, by 7 to 16 percent. Round 2 repeats it on a quieter machine.

## Left for round 2

- The reviewer's mutations: none has run yet.
- The timing above, repeated.
- Building and running `handed_paths_tests` and the fixes.

## Unverified

- Linux: read only. The helper returns every path unchanged there.
- A network share, and a drive without file numbers.
- A junction whose target has such a name: the attempt made a junction to the neighbour instead, so it proved nothing.
- A real delete through the shell.

## Round 2

- **Verdict: APPROVED**, nothing blocking
- **Reviewed:** `181965cc8a852dcaff11333aeebea0279c6cd2e2..4b0cb2a5da302056197a6cacf1bfd6e58ad26141`
- **Built and run:** `4b0cb2a5`, on Windows 11, Qt 6.8.3, MSVC 2022, by the same reviewer
- `05683dbf..4b0cb2a5` changes only `tests/handed_paths_tests.cpp` and the handoff.

### The findings of round 1

| Finding | Now |
| --- | --- |
| 1. Settings export | Refuses such a path with the usual text and writes nothing. Import and the settings backup ask too, for writing a backup and for reading one. Run, both endings |
| 2. The shell's item | `isTarget` refuses an item whose found name has such an ending. The reviewer's four short-name cases all give false. Run |
| 3. Very long paths | The handoff says what changed, and a test holds it. Read, and the test ran |
| 4. Paths not in their simplest form | One function, `name_guard::absolutePath`, cleans the path for `open()` and `openFolder()`. Run |
| 5 and 6. File numbers of 0, and the time between check and delete | The handoff describes both. Read |

The functions that change the user's files ask about both paths, the source and the target. For an ordinary path no system call was added per file (read).

### Test programs

```
distinct_names_tests   Totals: 64 passed, 0 failed, 1 skipped, 0 blacklisted, 4540ms
path_writes_tests      Totals: 23 passed, 0 failed, 0 skipped, 0 blacklisted, 1181ms
handed_paths_tests     Totals: 14 passed, 0 failed, 0 skipped, 0 blacklisted, 1617ms
the reviewer's probe   Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 1859ms   (not committed)
```

The skipped row is for other systems.

### Mutations

One part switched off at a time, then built and run: `handed_paths_tests` for the settings, `open()`, `openFolder()` and Copy file, `distinct_names_tests` for the rest.

| Switched off | Failing tests |
| --- | --- |
| Found name in `isTarget` | `shortNameOfSuchAFolder` |
| Identity in `isTarget` | `shellItemIsTheTarget` |
| Settings export, import | `settingsExport`, `settingsImport`, both endings |
| Settings backup, writing and reading | `settingsBackup`, both endings, for each |
| Own cleaning in `open()`, in `openFolder()` | `openingKeepsTheName`, for each |
| Copy file | `refused`, both endings |
| `planDeletion`, `executeDeletion` | `trash`, both endings, for each |
| Transfer, the plan | `transfer`, 16 rows |
| Transfer, each item | `transfer` and `folderInsideATransfer`, 17 failures |
| Journal intents | `sidecarWriteAndUndo`, both endings |
| Listing form | `reading` |
| The rule for a space, for a dot | 16 and 31 failures |
| Long paths get the form too | `verbatimForm` |
| `moveBack` | none |
| Form in the folder scan (`directory_scan.hpp`) | none |
| Form in the companion lookup (`asset_group.cpp`) | none |
| Form in `fs_watch`'s probe, and for a snapshot entry's own ending | none, for each |
| Early return in `openSharedRead` | none |

None of the six without a failing test blocks:

- `moveBack`: the handoff says that no record of this version can reach the check.
- The other five are about reading. Every command that changes files is still refused by its own check, and those checks are tested. The reviewer's probe confirms that a snapshot of such a folder has that folder's own files.

### The scan for calls that don't ask

A new call was added to the sources, one at a time, and `path_writes_tests` ran:

| Added | Result |
| --- | --- |
| Nothing | passes |
| `QFile::remove` in a new function | reported |
| `QSaveFile` in a file that already has listed lines | reported |
| `MoveFileExW` over two lines | reported |
| `std::make_unique<QSaveFile>`, then opened | reported |
| `QImageWriter` | not reported |
| `IFileOperation::MoveItem` | not reported |
| `_wremove` | not reported |
| An indented function after one that asks | not reported |

The reasons in the list were read and are right. The scan is a good reminder, not a proof.

### Not blocking, for a follow-up

1. Add `QImageWriter`, `_wremove` and the shell's move, copy and rename calls to the scan, and let it see where an indented function ends.
2. Add rows for the folder scan, the companion lookup and the `fs_watch` snapshot of such a folder.

### Not run

- The timing of round 1 wasn't repeated: other builds held the machine. The handoff's own table shows no slowdown, also with other builds running.
- `fs_watch_tests` and the older suites: the handoff has the author's results. The full gate covers them.
- Linux, a network share, a drive without file numbers, and a real delete through the shell.
