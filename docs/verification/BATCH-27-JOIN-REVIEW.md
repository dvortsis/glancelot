# Review: the join of batch 27

**Verdict: APPROVED** for the code at `545f5959`, by reading. It counts once that head has been compiled and the rows under "Runs that have to confirm this" are as listed there. When this was written there was no result of a build or a test at this head.

| | |
|---|---|
| Reviewed | `lead/integrate-27` at `545f5959778a1f0e730e7ce7c7091550af72494d` (PR 201) |
| Base | `lead/integrate-26` at `ae5d83d2` |
| Scope | What the join wrote: the five merges with conflicts (`8824c9a4`, `a3d696a9`, `019628a2`, `41e1e333`, `0b96b18c`), read with `git show --remerge-diff`, the second merge of `lead/integrate-25` (`22ca324f`, no conflict), and the join's own commits `ca77f599` to `545f5959` |
| Not in scope | The packets themselves (held keys and the clipboard, marks at a forced exit, sidecars, clear words). Each has its own review |

## Findings

Nothing blocking.

### What was checked

- **Nothing is lost from a side.** Each resolution keeps what both sides do. What is written by hand is in the handoff, apart from unions of lists and comments, and the two small choices in note 1. All texts that the catalog no longer has have also left the source. It has no double entry.
- **Renames, moves and deletes with an .xmp file that is only online.** A rename that needs a copy of it is refused in the question and again right before the first step, and names the file. Nothing has moved by then. In a delete the photo goes to the Recycle Bin, the .xmp file stays, and the results window names it with the reason. It keeps its name and its folder, so the photo finds it again after it is restored.
- **Kept marks and a rename.** The kept marks follow the new name through the same call as the open photo. A closing that nobody can see keeps the marks before it asks.
- **An old cut and a name that is there.** There is one question. It names the folder that the files come from and the one they go to, and it can't be confirmed before the collision is answered.
- **Decoder protocol 8.** Both new fields are written and read, a decoder that was started ahead uses the same code, and client and worker compare the one constant. No test has a number of its own. The worker asks whether a photo is only online before each read of it, the new ones included.
- **A held key over photos that are only online.** A photo that waits for its download counts as arrived, in one photo and in a comparison. The next step ends its wait before the download begins. The photo where the key is let go is downloaded after the rest.
- **Names.** Each new sentence with a file's name, in C++ and in QML, shows the display name. Commands and comparisons use the real one.
- **The list of places that write files.** Replayed with a script that applies the test's own rules: 183 places, each with a question or a reason, and all counts agree. On the base the same script agrees with the run that passed there.
- **The join's tests.** No compile error was found by reading, in code for Windows either. There is no fixed sleep and no deadline under 10 seconds. Each of the eight faults that were prepared is aimed at the row that it is meant for.

### Notes, none blocking

1. Two choices aren't in the handoff's list: in `DeleteFlow.qml` the notice about ratings that stay has the kind "warning" and the words of the sidecars packet, and `docs/SUPPORTED-CAPABILITIES.md` is a union. Both are right.
2. A move on the same drive leaves an .xmp file where another photo needs it, and gives the photo that goes a copy. If that file is only online, the copy downloads it. A rename refuses in the same case. Nothing is lost, and copies download by design, but the handoff speaks only of copies and of moves to another drive. To decide: say so there, or refuse as the rename does.
3. When the folder couldn't be read, a rename makes a copy to be safe. The refusal then still says that the ratings also belong to another file, which isn't known.
4. The text for a file that is only online says to open it first. For an .xmp file that is odd advice.
5. `compare_controller.cpp` includes `decode_protocol.hpp` twice. It does no harm.

### `isCurrentImage()`

It is true only when a picture is ready. Batch 27 added uses only in tests: `batch27_join_tests.cpp` (`shows()`), `display_names_ui_tests.cpp`, `incomplete_photo_ui_tests.cpp` and `keys_ui_tests.cpp`. All of them mean "this photo is shown", for photos that are on the computer, so none is wrong. The wrong ones are from batch 26 and are being fixed there.

## Runs that have to confirm this

**Green at `545f5959`**, on Linux and on Windows: the build of everything, all nine cases of `batch27_join`, `unreadable_presets`, `path_writes`, and every other program of the run that isn't named in the next paragraph.

**Known from batch 26, neither for nor against this join.** This head holds batch 26 without its latest test fixes, so these can be red here:

- `cloud_files`: the rows that wait for an offered photo, and `passingPhotosDownloadsNothing`. The program can also run out of time.
- `cloud_files_ui`: the rows that wait for a photo in the Both view or after it. This one can run out of time, too.
- `batch26_join`: `tryingAgainDownloads`, `aNewNameIsNoWish`, `nobodyMarksAPhotoThatIsHeldBack`
- `culling_question_ui`: `theQuestionInALargeFolder` (seen on Linux)
- `render_reuse` and `render_reuse_app` on Windows, in a run without a desktop

All of these have to be green on the head that brings batch 26's fixes in, because the rows that were never reached prove nothing yet.

**Red in the run with the faults:**

- `batch27_join`, all nine: `aHeldKeyPassesPhotosThatAreOnlyOnline` (one photo; compared photos), `anOldCutAndANameThatIsThereAreOneQuestion` (the same name; the same photo), `aRenameDownloadsNoRatings` (the question says it; it is found right before), `aKeptMarkFollowsARename`, `theNoticesOfAStartHaveOneOrder`, `marksAreKeptWhenNobodySeesTheWindowClose`
- `unreadable_presets`: `theyStayWhenTheSettingsCantBeWritten`
- `path_writes`: `everyPlaceAsksOrHasAReason`

Everything else in these three programs is green there.

## Unverified

- Nothing was compiled or run for this review.
- Real files of a sync program, a real graphics card that stops, and a real keyboard's repeats. The tests play all three.
- The verdict is for `545f5959` only. The head that brings batch 26's fixes in needs its own run, and a conflict in code there needs a reviewer.
