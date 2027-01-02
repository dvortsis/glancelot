# OPEN-FASTER review, round 2: PR 185

| Part | Commits | Verdict |
| --- | --- | --- |
| (a) The fixes | `9b739d5e` (the opened photo's file), `abb4bef9` (a waiting decoder that has died) | **APPROVED**, if the rows under "Runs that (a) needs" come out as named |
| (b) The measuring code | `c92418d8`, `06aa6541` | **APPROVED** for the decision about DECODER-AHEAD, if the conditions under "Before the table decides" are met |

**No build exists yet.** The logs of `06aa6541` were still empty when this was written, so neither verdict counts before they are there.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of this and didn't write the first review.
- **Reviewed:** `git diff 198f9f458d4f1c847bbafc9839ff48216de3bbbd 06aa65414af4a0d9e8d720924d8ce702ffa87fcf`, by reading only.
- **Compile errors:** I looked for them, also in the Windows code, the tests and the order of includes in `app/main.cpp`, and found none.

## If DECODER-AHEAD goes out

- **These go together:** `b57dfeb9`, `9c62264e`, `abb4bef9`, and also `c92418d8` and `06aa6541`. The handoff says that the measuring tool stays in any case. It can't: `show_it_waits()` (`tools/perf/first_picture.py:200`) stops with "expected 1; nothing was measured" when no build has a waiting decoder. Either take it out, or make that step optional first.
- **`9b739d5e` stays.** It is right without a waiting decoder too.
- **What stays is whole.** I took the three DECODER-AHEAD commits back in a scratch worktree. Only the handoff conflicts. No use of the waiting decoder is left in `src`, `app`, `include`, `tests` or `cmake`.
- The protocol's version goes back to 5, the number of the base, although OPEN-BEFORE-THUMBNAILS adds the message `takes`. That does no harm, because the thumbnail side checks no version.
- The 67-megapixel number for OPEN-BEFORE-THUMBNAILS comes only from the build with the change. If the change goes, that number belongs to a build that doesn't ship.

## (a) The fixes

### The opened photo's file (B1 of the first review)

`Navigator::open` now opens and closes the file within one statement (`src/core/navigation.cpp:539`), before the check for a cancel and before the listing. So it is closed on every way out: an error, a cancel, a newer photo, a folder that has gone.

- **Nothing relied on it being open.** The check that the file is the one that was shown uses the decoder's revision, not this handle. A photo that is deleted during the listing now ends as "not found" or as a failed decode, as it always did on Linux.
- **Nothing else holds the photo.** The other reads of the photo, the animation reader included, allow other programs to rename and delete it. The one exception is a RAW file's preview, which is opened the ordinary way for the moment in which it is read. That is older than this change.
- **What is left (not blocking):** a decoder that starts in the very moment between opening and closing still inherits the handle. The moment is far shorter than the listing was.

### A waiting decoder that has died (N1 of the first review)

| Question | Result |
| --- | --- |
| How often is it replaced? | Once. Only the state `Silent` allows it, and the fresh one runs as `Replaced` (`decode_client.cpp:70`) |
| A photo that crashes the decoder before its first answer | The waiting one dies, a fresh scaled one dies, one full decode dies, then the message. So one process more than before the change. Only if the folder's late first look is still open is the photo read once more, as before. No loss is counted, because the fresh one didn't answer either |
| An old answer for a newer photo | Not possible. `start()` and `cancel()` end the session, both handlers compare the process and the generation first, and the old process is disconnected |
| A second process left behind | No. The old one goes through `retireIoProcess`, as every stopped decoder does |
| Memory and place | The fresh one books its place and memory like any decoder. The 32 MiB of the waiting one were given back when it was taken |
| Time | The fresh one has its own 15 seconds. So a photo can take up to 30 seconds until the message, if the waiting one dies late |
| When are losses counted? | When the fresh one answers. Three in a row end it, and a picture from a waiting decoder sets the count back |

Not blocking:

- **R1. No test for "both die".** `aDeadOneIsReplaced` kills only the waiting one. The case where the photo itself is the cause, with exactly one replacement and no loss counted, follows only from reading. A scripted decoder that always ends without an answer would show it.
- **R2. "It dies after its first answer" has no test any more.** The row "it dies" in `theNextPhotoUsesIt` kills the decoder at once, so since this change it tests the replacement. The contract still describes the other case.
- **R3. One that hangs isn't replaced.** The photo ends after 15 seconds with the message about the slow drive, and no loss is counted. It was like that before this round.

### Runs that (a) needs

| Run | Rows | Expected |
| --- | --- | --- |
| `open-faster-06aa6541-plain` (Linux) | the build of `glancelot` and `glancelot-decoder`; `navigation`, `decoder_ahead`, `decode_client`, `decode_tier`, `late_baseline`, `needless_restart`, `thumbnail_order`, `thumbnails`, `fs_watch`, `diagnostics`, `perf_trace`, `path_writes` | green |
| `open-faster-06aa6541-faults` (Linux) | `of_fault_dead` | red at the first comparison in `aDeadOneIsReplaced`, with "process error" |
| the same | `of_fault_strict` | red at the fifth photo, with "none waits" |
| the same | `of_fault_endless` | red at the last line, `!ahead.waiting()` |
| the same | `decoder_ahead` without a fault | green |
| `win-open-faster`, `plain` | the same rows as on Linux | green |
| `win-open-faster`, `before` | `navigation` | red with "the opened photo couldn't be renamed during the listing" |

The three faults run the same test, so "red" alone doesn't show that each one was found. On Linux the new test in `navigation` can't fail. Only the Windows pair shows anything about the file handle.

The other `of_fault_*` rows belong to the first review, above all `of_fault_grid`.

## (b) The measuring code

| Question | Result |
| --- | --- |
| From the request to the picture on screen? | Not quite. From the moment the photo asks for a decoder to the moment its pixels reach the interface. Finding the next photo, the upload and the drawing aren't in it. They are the same code in both builds, so the difference between the builds stands, but the number isn't the whole wait |
| The right decode? | Yes, as long as no photo is opened twice. Opening gives a photo a new generation, and the script takes the newest one. Full detail has the same generation, comes later and isn't taken. See R8 |
| In turns? | Yes, but always "without" first |
| Something thrown away? | No row is dropped silently. A cached photo, a missing decode, lost trace entries, a wrong number of photos, a window that isn't in front or an exit code stop the whole run. The first photo of each process is left out, and the README says so |
| Cold or warm? | Everything is warm: the files are read once before, and both builds have run before they are measured. The printed table doesn't say so |
| Spread | Median and 95th percentile of 20 photos in each row. All single values are in `first-picture.json` |
| A failed run taken for a fast one? | Not within one call. Across calls it is possible, see condition 1 |
| In the released program? | The code is in it, as the older driver was. Without `GLANCELOT_PERF_REPLAY` it reads one environment variable at the start. The timer exists only while measuring |
| Files outside of its folder? | No. It deletes only named folders inside a work folder that carries its marker, and refuses a folder with other content |
| `take_back()`, also when it is interrupted | It changes only the copy of the source in the work folder, and the next build makes that copy anew. The repository's own files are never written |

### Before the table decides

1. **A new, empty work folder for this commit**, and the line "both builds of 06aa6541..." in the build's log. `--measure-only` doesn't check what was built. It takes the programs that lie there and names them after the current commit. In a used folder Ninja can also keep old object files, because the sources are copied with their old times, and a `first-picture.json` of an earlier run stays after a failed one.
2. **Nearly 0 in "start" for the build with the change**, in all its rows of `first-picture.json`. The script looks for a waiting decoder only once, before it measures. If one was refused later, for example for want of memory, the photo started a decoder as usual. The gain then looks too small, and the change could go out wrongly.
3. **Which numbers count is settled before the table is read.** The script prints the smallest and the mean gain, and the largest and the mean growth. I recommend the smallest gain and the largest growth of the four rows.
4. **The cost is read from two columns.** "Pause" is only the longest pause in that second. The start of the next decoder, 100 milliseconds after the picture, doesn't show if another pause, such as the one for full detail, is longer. Its size is about what "start" says for the build without the change. If that is large while the growth is small, the cost is hidden, not gone.

### Not blocking

- **R4.** The time until full detail isn't reported, although the next decoder starts just then. The trace has it.
- **R5.** If a run with the 67-megapixel photo fails, the script stops before it writes the table and the JSON, and the rounds before it are lost for the table. The folder `runs` keeps the raw reports, so keep it.
- **R6.** `show_it_waits()` has no time limit of its own, and an error while it looks for processes leaves that viewer running. Look for a left-over `glancelot` on the test machine after a failed run.
- **R7.** The Windows plan doesn't pass `GLANCELOT_SOURCE_CACHE`. Without that variable in the environment, both builds download the two TIFF sources again, or stop if they can't.
- **R8.** If the viewer opens the same photo again by itself, because it believes that the file has changed, the script would time the second decode, without a word. Nothing changes the generated photos, so I don't expect it. One line in `measured()` would rule it out: stop if the chosen decode ends after the photo's `shown_ns`, which the driver already records.

## Unverified

Everything that needs a build: both machines, all times, the memory of the waiting decoder, and the file handle on a real Windows machine.
