# OPEN-FASTER review: PR 185

| Packet | Commits | Verdict |
| --- | --- | --- |
| NO-NEEDLESS-RESTART | `bfe7487c` | **APPROVED** |
| OPEN-BEFORE-THUMBNAILS | `ae1ffbd6` | **APPROVED** |
| GRID-KEEPS-LIST | `ff9c0773` | **APPROVED**, if its fault run is red |
| DECODER-AHEAD | `b57dfeb9`, `9c62264e` | **CHANGES REQUIRED**: one point, B1 |

**No build exists yet.** Nothing here has been compiled or run, so no verdict counts before the joined head `09424bdf` has been built and its tests have run.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of this.
- **Reviewed:** `git diff bfbc80384285be11da441cc126ea12e97a600d55 198f9f458d4f1c847bbafc9839ff48216de3bbbd`, by reading only. In `09424bdf` the decoder, the decode client and the thumbnail service are the same files. `viewer_controller.cpp`, `app/main.cpp` and `PhotoGrid.qml` have changes of other packets there, and I saw none that touches these four.
- **Compile errors:** I looked for them, also in the Windows code and the tests, and found none.

## DECODER-AHEAD

### B1 (blocking, Windows): the waiting decoder can keep the opened photo locked

`Navigator::open` opens the photo with `std::ifstream readable` (`src/core/navigation.cpp:537`) and keeps it open until the whole folder has been listed. On Windows, the C++ library opens files so that child processes inherit them (`bInheritHandle` in `ucrt/lowio/open.cpp`), and without the right to delete. `QProcess` starts every process with handle inheritance on and without a list of handles (`qprocess_win.cpp` of Qt 6.8.3).

1. Somebody opens a photo from the file manager, in a folder whose listing takes long: a slow drive, a very large folder, or an order that needs each photo's details.
2. The photo is decoded before the listing ends, because the decode doesn't wait for it.
3. 100 ms later the waiting decoder starts, while `readable` is still open, and inherits that handle.
4. The listing ends and the viewer closes its own handle. The waiting decoder still has one.
5. Deleting, renaming or moving that photo in Glancelot now fails as "in use". That lasts until the next photo takes the decoder, the window is left, or five minutes have passed.

An ordinary decoder can inherit the handle too, but it ends with its photo. The waiting one lives for minutes.

**Fix:** close the stream before the listing, for example by giving the check a block of its own. That alone settles B1: I searched the viewer's code, and this is the only place that holds a photo open in a way that a child inherits. All other files are opened with `CreateFileW` without inheritance, or through Qt. `navigation.cpp` is outside the packet's grant, so it needs the lead's word.

The temporary file of a list export has the same weakness (`src/core/selection_export.cpp:330`). If a waiting decoder starts while a list is written, the export can't give the file its name at the end, and fails. That is rarer, so I don't make it a condition. One change would cover both, without touching either file: give the waiting process only its own three handles, with `setCreateProcessArgumentsModifier` and a handle list. It is more code than closing the stream. Either way is fine for B1.

A Windows test can hold the listing, wait for the waiting decoder, end the listing, and then rename the photo.

### Security review of the waiting process

| Question | Result |
| --- | --- |
| Rights, environment, working folder, library paths | The same as for every decoder: same program, same start. There is no sandbox today, and this changes nothing about it |
| A second file | Impossible. `decodeAhead()` reads one request, runs `decodePhoto()` once and returns |
| What it accepts | One line of at most 128 KiB, only a scaled decode, only an absolute path. It can't be told to start another mode |
| Limits while it decodes | The same code as before: 256 MiB for a picture, 15 seconds from the moment it gets the photo, the same checks of memory and the same booking |
| Limits while it waits | It is counted as 32 MiB, and ends after five minutes or when memory is short. If it hangs while it loads its codecs, the same rules end it |
| How many | One, by a lock file that the system frees when its holder ends. The lock stays until a decoder that was told to end has really gone |
| The viewer closes or crashes | On closing it is ended. After a crash its input ends, and it returns. Qt doesn't let other children inherit the viewer's end of that pipe |
| Sleep | It waits for input and has no timer of its own, so nothing happens |
| Another version | It answers with the protocol's version, like every decoder. An older one refuses the argument and ends; after three of those no more are started |
| The program is replaced while it waits | The old process goes on with the codecs that it has loaded, and belongs to the viewer that is still running. On Windows an installer now meets a second running program for longer |
| Inherited files | See B1. The lock file itself isn't inherited |

**Small PCs and battery.** With little free memory the ledger refuses it, so none waits. It uses no processor time while it waits. But each return to the window starts one (N2). What it really takes hasn't been measured.

### Is it worth its code?

It may help more than the handoff says. `scheduleLookahead()` reads ahead only into the next **folder** (`navCopy.folder(direction)`, `viewer_controller.cpp:1293`), and only near the end of this one. So an ordinary step to a photo that wasn't seen before isn't read ahead either, and has the gain. A step back to a photo in the cache has none: that still starts a process of its own, which checks the file.

### The measuring plan has to change before it decides (M1)

The case is the right one: photos that weren't read ahead, at a person's pace. The number isn't what a person feels:

- **It leaves out the start of the process.** `decode` begins when the process has started; the start itself is in `decode-queue` (`viewer_controller.cpp:2121`). On Windows, `start()` returns only when the process exists. So the plan hides a part of the gain, and the packet could miss the 20 ms wrongly.
- **It mixes two things.** A 24-megapixel photo has a `decode` for its first picture and often one for its full detail. Whether the second is recorded depends on how fast the first was, so the two builds have different sets of numbers.
- **It doesn't show the cost:** the start of a process on the interface thread 100 ms after each photo, just when somebody may zoom.

Better: from the spans in the report, for each photo, the time from the start of its first `decode-queue` to the end of its first `decode`. Add the longest pause of the interface thread in the second after the picture. Before measuring, check that a `glancelot-decoder --ahead` is there, since without one both builds do the same. Ordinary steps with Next do as well as the filmstrip.

### Not blocking

- **N1. A dead waiting decoder costs the scaled step.** If the waiting process has ended and the viewer hasn't noticed yet, the photo goes on to a full decode (`viewer_controller.cpp:2175` and `2190`). Above 67 megapixels a full decode isn't allowed, so such a photo would be reported as too large although nothing is wrong with it. The moment is short, so this is rare. If a decoder that had waited ends before its first answer, start the same scaled step again with a fresh one. Also, `take()` sets `lost=0`, so one that always dies on its request is never counted. Reset it when a picture has arrived.
- **N2. Changing windows.** `setActive(true)` calls `prepare()` at once. Between two Glancelot windows, the other one mostly still has the lock, because its decoder is just ending, and nothing tries again before the next photo. The test doesn't show that, because it calls `prepare()` in a loop. It also starts a process at the moment somebody comes back. `prepareSoon()` there would help with both.
- **N3. No test** for the end after five minutes, for memory that is taken back while one waits, or for the stop after three losses.

## NO-NEEDLESS-RESTART

A running decode is now kept if the watcher's first look comes before the first picture and the file has a provable identity. I found no way to an old or wrong picture:

- The identity has the volume, file number, creation, change and modification times and the size. It is compared before anything is shown: for a decoded picture, for one from the cache, and after a failed first step that went on in full.
- A decode without a provable identity counts as different, and the photo is read again.
- `cancel()` clears the remembered look, so it can't reach another photo. It is used once, so nothing loops.
- A change after the first look is found by the watcher, as before.
- Size, zoom, rotation and the scale of a second monitor don't depend on this. The first step keeps the size of the view at its start, as any decode does, and full detail follows.

What a person may notice: a file that did change is now read again only when the first decode has ended. That is the price, and it is right.

The tests hold the decoder and the first look with files and gates. Each row can fail for its reason, and the faults aim at the right lines. I read the other tests that hold back or change the first look (`decode_tier`, `fs_watch`, `failed_open_ui`, `compare_panes`, `shown_file_identity`, `step_without_listing`, `culling_ui`, `recovery_ux_ui`). None expects a restart while the first decode still runs: they let the look come after the first picture, or while no decode is active.

## OPEN-BEFORE-THUMBNAILS

**Does the photo come first?** Nearly always. Two limits, neither blocking:

- Thumbnails that have begun are finished, at most two.
- Between opening and the start of the decode there can be up to 100 ms in which the viewer waits for the first look at the file. No photo is announced in that time, so a thumbnail can still start.

**Can thumbnails starve?** No. After two seconds without a pause they come one at a time. Large ones that are decoded alone still need a real pause, as before.

- **N4. For the lead to know:** "a photo is being opened" also covers full detail, pinned photos and comparison. So new tiles can wait up to two seconds although the photo is already there. The contract says so, the handoff's table doesn't. I think it's the right choice.
- **N5. Acceptance is open.** "67 megapixels beside 60 thumbnails, at most a quarter longer" hasn't been measured. `decode` is the wrong number here too: if the photo has to wait for room, a new decode starts and the wait is in no number. Measure as in M1.
- The memory that the decoder announces is checked, counted once and given back when the thumbnail is done or its process has ended.

## GRID-KEEPS-LIST

Changes of the folder, filters, sorting and hidden files work as before: the model stays active from Grid to Both, as it does when somebody stays in Grid. In Preview it lets go of its rows one turn of the event loop later.

Whether the grid is hidden for a moment at all depends on the order in which QML updates `combinedMode`, `gridMode` and the layout. Reading doesn't settle it. I agree with the author: if `of_fault_grid` stays green, take the commit out. The test counts listings, resets and tiles and checks all three changes of view, so it can decide that.

## For the lead

- The run of the joined head needs `diagnostics` (the decoder stays small) and `fs_watch` besides the new tests, because `src/worker` changed.
- PR 166 raises the protocol's version too. Take a number above both.
- Unverified: everything that needs a build, both machines, all times, the memory of the waiting decoder, and B1 on a real Windows machine. B1 follows from the code and from the sources of Qt and the Windows C library.
