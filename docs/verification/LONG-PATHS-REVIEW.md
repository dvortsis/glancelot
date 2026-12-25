# LONG-PATHS part 1: review, round 1

- **Verdict: CHANGES REQUIRED**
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
