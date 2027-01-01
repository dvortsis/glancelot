# C3 review, third round: the last fixes of both parts (PR 156 and PR 157)

| Part | Reviewed | Verdict |
|---|---|---|
| 1, `claude/c3` (PR 156) | `git diff b91b53a6 08e2a886fe69d6af2d604680ab8743eedcf9a10a`, and `compare_controller.cpp` as a whole | **CHANGES REQUIRED**: three points block |
| 2, `claude/c3-view` (PR 157) | `git diff 4cacd52f 0f28567e`, the merges `4cacd52f` and `08471c3b`, head `b024563f17d406d9ff49f890b056e8175bad60c8` | **APPROVED** for its own fixes. The head contains part 1, so it lands only with part 1's fix merged in |

- **Reviewer:** a fresh-context Opus subagent that implemented none of this packet and wrote none of its reviews.
- **Against:** [C3-REVIEW-R2.md](https://github.com/dvortsis/glancelot/blob/claude/review-c3-r2/docs/verification/C3-REVIEW-R2.md), [C3-VIEW-REVIEW-R2.md](https://github.com/dvortsis/glancelot/blob/claude/review-c3-view-r2/docs/verification/C3-VIEW-REVIEW-R2.md), `docs/contracts/COMPARE-PANES.md` and the handoff on `claude/c3-view`.
- **How:** by reading. Nothing of the app was built or run. One fact about Windows was checked with two small files and a few lines of Python (R3-1).

Line numbers are those of `08e2a886` for part 1 and of `b024563f` for part 2.

## Blocking, part 1

### R3-1. On Windows a pane loses its photo when names move up or change places

`isFile` (`src/app/compare_controller.cpp:47`) asks for the same volume, the same file number and the same creation time. But Windows changes the creation time here. When a file takes a name that another file gave up in the last 15 seconds, it also gets that file's creation time ("file system tunneling"). `scripts/lock-common.ps1:39` mentions the effect for a name that is created again. It happens with a rename too. Two files on NTFS, `c` renamed to `d` and then `b` to `c`:

| File | Number before and after | Creation time before | After |
|---|---|---|---|
| the one that was `b` | `0x70000004cf1c1`, the same | ...957.4098 | ...957.7111, the time of `c` |
| the one that was `c` | `0x80000004cf1c2`, the same | ...957.7111 | ...957.7111 |

So exactly the chains and swaps that this round is about aren't recognised on Windows:

| Compared | Another program renames | Expected | On Windows |
|---|---|---|---|
| `a`, `b`, `c` | `c` to `d`, `b` to `c` | `a`, `c`, `d` | `b` says that the photo is no longer available, although it is there as `c` |
| `a`, `b` | `c` to `d`, `b` to `c`, `a` to `b` | `b`, `c` | `a` says that it is gone, and the second pane shows the other photo, which is called `b` now |
| `a`, `b`, `c` | `b` and `c` change places | `a`, `c`, `b` | the panes keep their names, and each reads the other photo |

Name and picture still belong together in these cases, so no command reaches a wrong file. But the person loses photos from the comparison, and the contract in `compare_controller.hpp:95` ("the pane follows that file to its new name") doesn't hold on the main system.

The packet's own tests show it on the Windows gate. In `namesAndPicturesStayTogether` these rows fail: "numbers move up", "numbers move up, none of them is open", both "two change their names" and "one takes the place of one that is gone" (`tests/compare_panes_tests.cpp:1166`, `:1168`, `:1169`, `:1170`, `:1173`). So does `aRenameThatIsToldLateDoesNotLast` (`:1236`). They pass only if the files happen to have been created in the same tick of the clock. Linux doesn't show any of this.

Fix: same volume, same file number, and either the same creation time as now or, on Windows only, `sameContents` (size and last write). Keep the first half, so that a file that was renamed and changed between two reports is still found and read again under its new name. NTFS never gives the same number to two files. On FAT the number is only the place in the folder, which is why `sameContents` belongs to the second half. On Linux the creation time has to stay, because file numbers are used again there. In the test, give the files creation times that differ clearly (`QFileDevice::FileBirthTime` works on Windows), so that it doesn't depend on the clock.

### R3-2. "numbers move up, one is open" can't pass on any system

`tests/compare_panes_tests.cpp:1167` begins with `b>c`. The test creates `a`, `b`, `c` and `e` for every row (`:1182`), so `c.jpg` exists. `QFile::rename` refuses a name that exists, and the `QVERIFY` around it fails before anything is compared. This is the only row for a chain with the open photo in it.

Fix: `b>d`, `a>b`, and `d`, `b` as the names. On Windows this row also needs the fix of R3-1, because `a` takes the name that `b` has just given up.

### R3-3. A picture that fits no listing stays, and its pane names another photo

`src/app/compare_controller.cpp:287-297`. If the worker has proven what it read, and that is neither in the last listing nor in this one, the pane keeps its picture as long as the two listings are equal.

1. A comparison begins before the folder's first listing is there. On a slow network drive with many files that can take minutes.
2. The worker reads `b`. Then another program puts another photo in the place of `b`.
3. The first listing arrives. There is no earlier one, so `changed` is false (`:294`) and the answer is "keep".
4. In every later report both listings have the new file, so the answer stays "keep".

The pane shows the old photo, and `activePath` names the new one. Delete, Rename, Cut and Export take a photo that nobody sees. That is the kind of error that blocked in the second round (R2-1). It is rare, but it lasts as long as the comparison, and the fix is small and in the same function.

Fix: if the worker's proof fits no listing and the file is there in two equal ones, read the pane again. Once for each picture, so that a drive whose answers never agree doesn't make it read for ever. Where the worker can't prove what it read (FAT), this stays open and belongs in the handoff's limits. Test to add: hold back the first listing, replace the photo after it was read, then let the listing go.

## Not blocking, part 1

1. **Two panes can end up with the same photo** (`:231-244`). After "one takes the place of one that is gone", the pane that lost its photo and the pane that follows have the same name. If the app then renames that file, `renamed` goes by name, so the lost pane is asked for the new name too. Name and picture are right in both. Fix: leave out a lost pane if another pane with that name shows a photo.
2. **A pane that failed isn't always tried again.** If its photo is missing in a listing that was cut short, and back in the next one, `changed` is false in both (`:294`). "Try again" still works.
3. **Two hanging workers stop all reading for panes, also from a healthy drive** (`:421`), and "Try again" gives the same answer until one of them ends. That follows from the limit. It belongs in the handoff's limits.
4. The handoff still calls the grant for `src/app/decode_client.hpp` open. The lead has given it.

## The questions, part 1

| Question | Result |
|---|---|
| 1. Name and picture of a pane | All answers come from the same two listings, and the names change before any pane is read again or given up. No pane takes the name of another by mistake. Chains and swaps are right where the creation time stays (Linux), not on Windows (R3-1). Not right either: a photo that was replaced before the first listing (R3-3) |
| Replaced file, same name | Read again, also with the same size and time, apart from R3-3 |
| FAT | Has file numbers, but the worker can't prove what it read. So a photo is followed once two listings in a row have shown the same file. Before that its pane says that it is gone |
| Hard links, network drives without file numbers | Nothing is followed. What the name means now is read again, or the pane says that the photo is gone. Two files that change places with the same size and the same time, on a drive without numbers, can't be told apart. The handoff's limits cover this |
| A listing that is cut off | Never the reason to call a photo gone. What is in it still counts |
| The open photo | Treated like every other pane. `openPhotoRenamed` only keeps the comparison open. `takeFromViewer` refuses the viewer's picture if it isn't of the file that the listing shows |
| Two reports quickly one after the other | `m_seen` goes on from the last one heard, so nothing is lost or answered twice |
| A report while a pane loads | The file that was there before is followed or read again under its new name. The running worker is stopped, and its late picture is dropped |
| A report during a step | The step makes a new request, which has no file yet and takes it from the next listing |
| The app's own rename against an older listing | Two older listings are passed over, the third one counts. So a wrong name lasts three listings at most |
| What a command gets | `activePath` is empty while a pane loads, has failed or is lost. Between another program's rename and the report it is the old name. With R3-3 it names a photo that isn't the one shown |
| 2. Workers that can't be ended | Never more than two: nothing starts during the 5 s of ending, and nothing at two. What they booked is given back once, because the number is set to 0 and the lease does nothing later. If the process ends just before or after the 5 s, the counts stay right |
| Given back too early? | The process may still hold its memory. That is meant, and limited to two. The shared memory it writes to isn't given back: it stays with the ending process and is never used for another photo |
| 3. Going on | A pane that gave way looks every 500 ms and goes on once the viewer has given up its photo. A half-written photo is read again at each listing in which it has changed. `laterDetail` starts the timer itself, so `takeFromViewer` can't miss it |
| 4. Cost for 20,000 entries | Normally a few lookups by name for each pane. The pass over all entries runs only if a pane's file isn't under its name, and it compares numbers. Texts are made only for a match. While a pane says "no longer available", the pass runs at each report. That is at most 80,000 comparisons of numbers, far below one frame by estimate. Not measured |

Each other new test can fail for the reason it names. There are no fixed sleeps and no deadlines under 10 s for a condition. No compile errors found for MSVC or GCC, the worker fixture with its new include and the Windows lines included.

## Is the class more complicated than needed? (advice only)

Yes, in one place. Most of it is the price of what it has to do, and the decoding half reads well. `folderChanged` is the exception: 75 lines, five loops, and five fields of `Job` that only together say which file a pane has (`path`, `readAs`, `file`, `older`, `lost`).

Take the decision out of it: a function without side effects that gets the two listings and, for each pane, its name and file, and returns keep, follow, read or lose. `folderChanged` then only carries that out. The rules stay the same. But each of them can be tested with made-up listings in milliseconds, those of Windows on Linux too. R3-1 would have shown up there. This can wait for a packet of its own.

## Part 2

No blocking points.

| Point | Result |
|---|---|
| `focusContent()` | Right. `requestActivate()` now runs without the condition, and the test asks for the window that really has the keys |
| Held Esc in the grid | Right. The repeat is taken at the top of `Keys.onPressed`, before the filter, the search and the selection. A single press does what it did |
| Held Esc in the folder tree | Right in both lists. A repeat is accepted and does nothing, so it doesn't reach the window either |
| Esc clears the filmstrip's marks first | Right, and only while the strip is visible. Nobody loses marks without pressing Esc. Someone who wants to leave full screen, a slideshow or an arrangement does lose them and has to press again. They are at most a few clicks, and they kept the bars open, so that is acceptable. In the grid and the tree, Esc does its own step and leaves the marks |
| The reason in the info window | Right. `say` goes by the window that had the keys last, and closing the info window stays refused |
| Merge `4cacd52f` | One conflict in the include lines. Both are needed, and `<optional>` isn't used any more |
| Merge `08471c3b` | No conflict. `place()` and `hopeless` of part 2 fit the new fields of `Job` |
| Tests | Each new one can fail for the reason it names. No QML or compile errors found |

Not blocking: if the folder tree closes while somebody works in the info window during a comparison, the keys now go to the main window, because `focusContent()` always brings it to the front. The same keys work there.

## Unverified

Everything that needs a build or a run, on both systems: the tests, the time they take, the cost of the pass over a large listing, and the focus between two real windows.
