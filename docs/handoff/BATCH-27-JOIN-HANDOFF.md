# Batch 27: the join

Branch `lead/integrate-27`, PR 201 (draft), on `lead/integrate-26` at `ae5d83d2`. Merged in this order, each with `--no-ff`:

| What | Tip | Merge |
|---|---|---|
| `lead/integrate-25` | its tip then | `8824c9a4` |
| Keys and clipboard (PR 191) | `c32113b3` | `a3d696a9` |
| Kept marks (PR 192) | `5c46270d` | `019628a2` |
| Ratings files (PR 195) | `28c9572d` | `41e1e333` |
| Clear words, presets, Adobe RGB, incomplete photos (PR 196) | `2aab2a45` | `0b96b18c` |
| `lead/integrate-25` once more | `e8fba10f` | `22ca324f`, no conflict |

The packets have their own reviews. This lists what was written for the join, for the reviewer. Where only include lines, lists or tables of both sides stand one after the other, nothing is listed.

**The first runs were red.** Their causes and fixes are in "Red runs and their causes". The join itself was read against the joined code before anything was compiled.

## Keys with batch 26

| Place | What both sides wanted | Now |
|---|---|---|
| `src/worker/main.cpp`, start of `main()` | Both begin here | The line of keys first, then `showOnlineOnlyFiles()` |
| `ui/HeldStep.qml`, `arrived()`; `src/app/recovery_ux.hpp`, `downloads`; `viewer_controller.cpp`, its facts and `contentIsOnline()` | A held key waits until each photo is shown; a photo that is only online is downloaded after a rest of 0.6 seconds | Found without a conflict: a held key would have stopped at the first such photo and downloaded it. Now it goes by, in the photo view and in a comparison, and only where the person stops is downloaded. `viewer.recovery.downloads` says that the wait or the download is on |
| `ui/PhotoGrid.qml`, tile, tooltip, label, list row | ", cut" and a paler tile; "online only" and a new request for the picture | Both, in this order: name, marks, "online only", "cut" |
| `ui/Main.qml`, `commandBlockedReason()` | Commands on a photo that nobody sees are held back; `kept-marks` has its own reason | Held back first, then `kept-marks` |
| `src/app/viewer_controller.cpp`, `open()` | Whose wish it is, and the name in "Opening …" | Both |
| `tests/layout_presets_ui_tests.cpp`, `tests/translation_coverage_ui_tests.cpp` | Both build the window's context themselves | They also set `fileClipboard` |

## Kept marks with batch 26

| Place | What both sides wanted | Now |
|---|---|---|
| `ui/SavingMarks.qml`, `patience` | Keep the marks when the question opens; the question comes at once when nobody can see the window | `keepUnsaved()` is in the handler of the timer, which `mayCloseUnseen()` calls. `tooSoon()` is still asked first in `onClosing` |

## Ratings files with batch 26

| Place | What both sides wanted | Now |
|---|---|---|
| `src/app/mutation_service.cpp`, `whyNoCopy()` | A rename makes a copy of an `.xmp` file that another photo needs, too; nothing is downloaded unasked | Found without a conflict. Where that file is only online, the rename is refused with a sentence, in the question and once more right before the first step. Every other rename reads nothing |
| `src/app/file_operation_service.cpp`, `execute()` | The ratings go last and may stay; each file is checked for being online | Both. An `.xmp` file that is only online isn't put in the Recycle Bin, and the result says so, as for a photo |
| `ui/DeleteFlow.qml`, `startPlan()` | One file goes without a question; a look into a folder can take a while | The progress is there for several files and for a folder |
| `src/core/read_target.hpp`, `src/app/compare_controller.hpp` | Constants and comments of both | Both |

## Clear words with the rest

| Place | What both sides wanted | Now |
|---|---|---|
| `src/worker/decode_protocol.hpp`, `docs/contracts/DECODE-TIER.md` | Both made a version 7, each with a field of its own | 8, with both fields |
| `src/worker/main.cpp`, `decodePhoto()` | "Its header is damaged" for a known format; the answer for unknown content | The signature decides, as in the packet; unknown content is answered as batch 26 does |
| `ui/Main.qml`, text over a photo that loads | "Downloading…", and the name as it can be read | While it downloads, the status; else "Loading" with the name |
| `ui/TransferFlow.qml`, question, result and reasons | New sentences of keys and of ratings files | Every name goes through `displayNames.of()`, "From …" too |
| `ui/DeleteFlow.qml`, `ui/AssetCompanions.qml`, `ui/RestartReport.qml`, `ui/LeftOutPhoto.qml`, `ui/CompareView.qml`, `ui/KeptMarks.qml` | The same | The same. Comparisons and commands keep the real name |
| `src/app/mutation_service.cpp`, `src/app/culling_controller.cpp`, `src/app/file_operation_service.cpp` | The same for sentences made in C++ | `displayName()`, for one name at a time |
| `ui/Filmstrip.qml` | `chosen` by the key of the path (batch 25), the name as it can be read | Both |

## The packets with each other

| Place | What both sides wanted | Now |
|---|---|---|
| `ui/TransferFlow.qml`, `confirmDialog` | An old cut asks first; a name that is there, or "Same photo", asks as well | One question in one window. The button for going on has the keyboard only when nothing is left to answer |
| Notices of a start | The restart report, kept marks, presets that were put aside, a restored window | No change: all go through the queue in `ui/DeleteFlow.qml`. What happened to files comes first, then what can wait, in the order of arrival |
| `CMakeLists.txt`, `tests/path_writes_tests.cpp` | Include lines; reasons for places that write | All of them. New reasons: the temporary copy of a rename, the file with the presets, the fourth way to the Recycle Bin |
| `translations/glancelot_en_XA.ts` | | No entry is double and none is lost, compared with all five branches. One is new |

## New tests

- `tests/batch27_join_tests.cpp` (`cmake/Batch27JoinTests.cmake`): one window of the shipped `Main.qml`, six functions, nine cases. A held key and photos that are only online, also in a comparison; an old cut with a name that is there, and with "Same photo", each in one question with names that can be read; a rename whose ratings are only online, known in the question or found later; a kept mark and a rename that takes the `.xmp` file along; the order of the notices of a start; marks when nobody sees the window close.
- `theyStayWhenTheSettingsCantBeWritten` in `tests/unreadable_presets_tests.cpp`: the case R1 of `HONEST-REVIEW-R2.md`.

## Decisions taken

- **A rename that would have to download ratings is refused.** The alternative was to download them as a part of the rename. That can take as long as the sync program likes, while the dialog waits, and the rule of the cloud files is that only what was asked for is downloaded. The sentence says what to do.
- **Copying and moving take an `.xmp` file that is only online along as any other file**, so a copy or a move to another drive downloads it. The person asked for the content there.
- **A held key goes by a photo that is only online as soon as it is known to be that.** The alternative, a short stop at each, makes a folder in the cloud slow to pass and shows nothing more.
- **The ui-design-skills weren't read again for the join itself.** It adds no control and no layout, only joined sentences. `b7fac684` does change a layout, and component-geometry and layout-spacing were read for it. It was written after the join, so the review has to cover it.

## Known and left

- The offer to save kept marks names a photo as it was called when the offer came. After a rename the mark goes to the right photo, and the window of the command "Marks that weren't saved" has the new name; the notice still says the old one.
- A photo goes to the Recycle Bin even when its `.xmp` file is only online and stays. The result says so, and the ratings are where the photo comes back to when it is restored. This was read and has no test: the check is where the real Recycle Bin is used.
- The commit `16b435d5` has the line `Task: SIDECAR-LEFTOVERS`. It belongs to `SIDECARS`. Changing it would need a forced push.

## Red runs and their causes

The whole Linux suite of `5952c9a4` had nine red programs of 178. Each was traced in its log and in the code.

| Red | Cause | Now |
|---|---|---|
| `recovery_process` | **The app.** At each start with `--no-resume` or `--safe-mode` the program asked for a value of an option that has none, and Qt wrote a warning into the log | `f15acf77`, with a check in `own_plugins`. Both green in the run of `5d9762aa` |
| `recovery_ux` | **The test.** It looked at the status bar before its message was laid out | `5d9762aa`. Green in the same run |
| `sidecar_move`, `theJournalTellsACopyFromAMove`: two records instead of one | **The test.** A move of four files announces four items. For `b.xmp` it turns out on the way that it has to be copied, so it gets a new item, the fifth. The journal never puts more items into a record than it announced, and opens a further one | The test reads both records: each is complete, `b.xmp` is a copy in the second, and its first item is closed without a change |
| `sidecar_default_ui`, the move of 300 photos | **The test.** It read one page of the record, 64 items of 600 | It reads all pages |
| `mark_filter_ui`, `aSidecarThatGoesTakesItsRejectionAlong` | **The test.** It counted the `.xmp` file as a row of the grid. Since `SIDECARS` it has none | Three rows. The rest means what it did: the folder's watcher still sees the file go, and the tile and the filter follow |
| `incomplete_photo_ui`, `aComparisonNamesIt` | **The test.** It started the comparison behind the window's back, so the window never changed to it | Both tests of a comparison start it as the command does, and both check that the window shows it |
| `display_names_ui`, `everyPlaceShowsItTheSameWay` | **The test.** It put the folder panel into the layout and never opened it | It opens the panel, and looks at its list and its path |
| `cloud_files_ui`, `aButtonStopsTheDownload`, the Both view | **The app.** There the bar with the marks shows only while the pointer is over the photo. The box of the download moved up by 44 pixels above it as soon as the pointer came. So the first click met the bar's place and not the button, six times of six in the run `b27`, `diag3`. Where the pointer was over the photo already, as at a second click, it worked | `b7fac684`. The box keeps clear of the bar's place from the start. It has room for three digits of megabytes, because it also moved the button by 32 pixels when the first numbers came. In the photo view the controls stay as long as the box shows. The test clicks without a pointer there before, and checks each of the three. `f5ef0163`, after the review: the controls also stay when the photo is in a window of its own, and they come when the download begins |
| `culling_question_ui`, `theQuestionInALargeFolder` | Known: the `.xmp` files of a large folder are read too slowly | Not touched here. `claude/marks-portions` (PR 204) is the fix in work |

**Windows.** The run of `5952c9a4`, started over SSH, has ended with 11 red programs of 164.

| Red on Windows | Cause | Now |
|---|---|---|
| `sidecar_move`, `sidecar_default_ui`, `mark_filter_ui`, `incomplete_photo_ui`, `display_names_ui` | As in the table above | `3d44b86c` |
| `recovery_process`, `reference_pin_native` | The known cause `a-window-test-without-a-screen`: started over SSH, a window is never shown | Out of the plan for the next run over SSH. The full gate on the desktop has to cover them |
| `batch27_join`, `aHeldKeyPassesPhotosThatAreOnlyOnline` (compared photos); `keys_ui`, `itGoesOnInAComparison` | **The tests.** After a step a pane names its photo as the folder's list does, on Windows with backslashes. The tests compared that text with their own, which has slashes. The photo was the right one, and the app compares such paths by key | `77d66e89`: by key, in both programs |
| `cloud_files_ui`, `aButtonStopsTheDownload` (own window beside the grid) | **The test.** It looked once, before the button had its place in the box. The next layout gives it one. The app was right | `b3a299e9` waited for it, and since `4cfcb2cd` the test waits until the button rests. On the desktop, still of `5952c9a4`, the rows "both" and "photo view" were red at the same line |
| `cloud_files`, `theViewerLooksAheadOnlyAtPhotosThatAreHere` | **The test.** It waited for the next photo of the same folder to be read ahead. The viewer reads ahead only the first photo of the next folder, and only when steps go on into it, which the test had switched off. It ran on Windows only and had never run | `e5f8bfdb`: the next folder, with its photo online first and then here. It runs on both systems |
| `cloud_files`, the six functions with a real sync root, and the time limit of 300 seconds | **Windows, and the tests.** Without a desktop Windows refused the downloads and the reads, and the waits added up to the time limit. On the desktop five of the six passed, and the test of Stop failed for a cause of its own | `036c9822`. See "The tests for online files on Windows" |

All tests that came or changed with batches 25 to 27 were searched for paths that are compared as text. The others passed in this run. In `cloud_files` the part after the time limit has never run on Windows; read there, no such comparison was found.

**What a person would have noticed.** In the Both view, "Stop" jumped up when the pointer came onto the photo. Who was quick, or came from just below, clicked beside it: the download went on, and the click landed on the bar with the marks, where it could have rated the photo. Esc worked. The same could happen after 2.4 seconds without the pointer in the photo view, also with the photo in a window of its own. This is new with the cloud files and was never in `main`. Of the others, only the option without a value is a fault of the app, and it left no more than a line in the log. A move with a second record in the journal looks the same as one with one.

**Two records, after an end in the middle.** Each item says by itself what was done with it, and the new item is written down before the old one is closed. So there is no moment in which a copy has no open item, and each record is checked by itself at the next start. `b.xmp` stays in its folder either way, because another photo needs it.

**Decisions taken**

- **The further record stays.** The alternative was to announce one item more for each file that could be copied instead. The number of announced items is also what the progress and the notice after an interruption count with, so it would be wrong in every move in which nothing changes.
- **The box of a download keeps the bar's place free in the Both view, also while the bar is hidden.** The alternatives were to keep the bar away during a download, which takes the marks from a mouse, or to let it cover the photo elsewhere. The box now stands a bar's height higher above the lower edge.
- **The photo view's controls come with a download and don't hide during it**, except in focus mode and in a slideshow. Otherwise the first movement of the pointer would bring them back and move the button. There is no picture that they could cover.
- **The box is as wide as "888 of 888 MB" needs.** With smaller numbers there is a little room before the button. Very large files still move it once.
- **The folder panel is closed again in the test**, so that the other tests have the window that they had.
- **`theQuestionInALargeFolder` keeps its limit.** It is right about a fault that is being fixed.

**Runs**

| Run | Result, or what it has to show |
|---|---|
| `b27`, `reds`, of `4cfcb2cd` | 14 of 15 green: all repaired programs and their neighbours, `batch26_join` and `batch27_join`. Red was `cloud_files_ui` at the button, before its fix |
| `b27`, `stop`, of `b7fac684` | 8 of 9 green: what shows the same box, bar or notices. Red was `cloud_files_ui`, at two new lines of its test: one looked for the text in the wrong window, one expected the bar with the pointer on the button and not on the photo. `4796cb76` corrects both |
| `b27`, `stop`, of `e5f8bfdb` | 7 of 8 green: `cloud_files`, `culling_ui`, `lasting_notice_ui`, `batch26_join`, `batch27_join`, `input_layout_ui`, `keys_ui`. Red was `cloud_files_ui` in one row, "own window, main window in the photo view", and it was the test: it allowed no message in the main window. That window has no photo then and says by itself what it waits for, while the box is in the other window. `a3c18340` corrects it |
| `b27`, `toast`, of `a3c18340` | 15 passed, 1 failed in `cloud_files_ui`. The same row got to its last check: the controls of the main window didn't hide again after the download |
| `b27`, `diaghud`, of `a3c18340` | Printed why: the top bar of the main window counted as under the pointer, and nothing else kept the controls. The pointer of the offscreen platform starts at 10,10, which is on that bar, and only a move in the same window ends it. So it was the test. It also meant that the check "the controls went during the download" couldn't fail in the row "photo view". Both rows now move the pointer off the bars before the download, and check that it is off them (`ce1c9524`) |
| `b27`, `toast`, of `ce1c9524` | Queued: `cloud_files`, `cloud_files_ui`, `render_reuse`. All green |
| `b27`, `faults`, of `ce1c9524` | Queued, seventeen faults: the eight of the join, and nine for the tables above. Red: all nine cases of `batch27_join`; `theyStayWhenTheSettingsCantBeWritten` and the three rows of `aStartPutsThemAside` in `unreadable_presets`; `path_writes`; `theJournalTellsACopyFromAMove`; `aSidecarThatGoesTakesItsRejectionAlong`; `aComparisonNamesIt`; `everyPlaceShowsItTheSameWay`; `theViewerLooksAheadOnlyAtPhotosThatAreHere`; in `nothingLiesOverTheDownload` the look "right to left"; and three rows of `aButtonStopsTheDownload`: "both" (the button left its place), "photo view" (the download didn't bring the controls), and "own window, main window in the photo view" (the controls went, with the condition of `b7fac684`) |
| `b27`, `room`, of `ce1c9524` | Replaced by the fault `width` in "The Stop button on Windows" |
| `b27`, `hud`, of `ce1c9524` | Replaced by the fault `hud` in the same section |

In the earlier run with faults, the rows of `batch27_join` after the third failed only because a question had been left open. That was corrected, so this run is the first to show them by themselves.

**Known and left, for the lead.** Both come only after an end in the middle of such a move, lose nothing, and are as old as further records are.

1. A further record announces room for at least 64 items. When the program ends before it is closed, the notice at the next start can count items as "not started" that there never were.
2. The notice can name the `.xmp` file that was copied instead of moved among the files that stayed behind. It did stay, by design.

**For `docs/RED-RUNS.yaml`.** The entry `rows-that-are-no-photos` already fits the red of `mark_filter_ui`. Its fix "or count the sidecar" is out of date: change it to "The tests wait for the photo. A sidecar is no row any more", and `fixed_in` to `3d44b86c`. New:

```yaml
  - id: a-further-record-in-the-journal
    match: "SidecarMoveTests::theJournalTellsACopyFromAMove: Compared values"
    example: "test SidecarMoveTests::theJournalTellsACopyFromAMove: Compared values are not the same"
    cause: "A move that turns into a copy on the way needs one item more than was announced, and the journal opens a further record for it. The test expected one record."
    lesson: "One action can have several records in the journal. Collect the items of all of them."
    fix: "The test reads both records."
    fixed_in: "3d44b86c"

  - id: only-the-first-page
    match: "SidecarDefaultUiTests::whatGoesAlong: .*Compared"
    example: "test SidecarDefaultUiTests::whatGoesAlong: (move, 300 photos, another file needs the last one) Compared lists have different sizes."
    cause: "The journal gives its items in pages of at most 64. The test read one page of 600 items."
    lesson: "What comes in pages is read until a page is empty."
    fix: "The test reads all pages."
    fixed_in: "3d44b86c"

  - id: comparison-without-its-window
    match: "IncompletePhotoUiTests::aComparison(NamesIt|ReadsItItself): "
    example: "test IncompletePhotoUiTests::aComparisonNamesIt: 'row(0)[\"state\"] == \"ready\" && row(1)[\"state\"] == \"ready\" && flag(*h, \"comparing\")' returned FALSE. ()"
    cause: "The test called the controller's start(). The window changes to the comparison only in CompareFlow.begin(), as the command does it."
    lesson: "A test of the window starts a thing where the command starts it, not in the class behind it."
    fix: "The test begins the comparison through compareFlow."
    fixed_in: "3d44b86c"

  - id: panel-in-the-layout-but-closed
    match: "DisplayNamesUiTests::everyPlaceShowsItTheSameWay: 'says\\(\"folderTree\""
    example: "test DisplayNamesUiTests::everyPlaceShowsItTheSameWay: 'says(\"folderTree\", kFolderShown)' returned FALSE. ()"
    cause: "The folder panel shows when the layout has it and the person has opened it. The test did only the first."
    lesson: "Before a test reads a panel, it opens it and checks that it is visible."
    fix: "The test opens the panel and pins it."
    fixed_in: "3d44b86c"

  - id: button-that-moves-when-the-pointer-comes
    match: "CloudFilesUiTests::aButtonStopsTheDownload: \\(both\\) '(!h\\.viewer\\.loading|box->contains)"
    example: "test CloudFilesUiTests::aButtonStopsTheDownload: (both) '!h.viewer.loading() && h.viewer.status().contains(\"stopped the download\")' returned FALSE. (p2.png: Downloading this photo: 3 of 8 MB. Press Esc to stop., cursor on p2.png)"
    cause: "A fault of the app. The bar with the marks comes with the pointer, and the box of the download moved up above it, away from under the click."
    lesson: "What appears under the pointer must not move what the pointer is going to press. Keep its place free from the start, and let a test click without moving the pointer there first. When a click is lost, print where the button was before and after it."
    fix: "The box keeps clear of the bar's place, also while the bar is hidden."
    fixed_in: "f5ef0163"

  - id: button-not-yet-in-its-box
    match: "CloudFilesUiTests::aButtonStopsTheDownload: \\((own window[^)]*|photo view)\\) 'box->contains"
    example: "test CloudFilesUiTests::aButtonStopsTheDownload: (own window beside the grid) 'box->contains(box->mapFromItem(button, QPointF(1, 1))) && box->contains(box->mapFromItem(button, QPointF(button->width() - 1, button->height() - 1)))' returned FALSE. ()"
    cause: "The button was visible and had its size, but the layout hadn't yet put it into the box. The test looked once."
    lesson: "Visible and sized doesn't mean placed. Wait until an item has been in the same place for some frames before you compare its place."
    fix: "The test waits until the button rests."
    fixed_in: "4cfcb2cd"

  - id: pointer-that-starts-on-the-top-bar
    match: "CloudFilesUiTests::aButtonStopsTheDownload: \\(own window, main window in the photo view\\) '\\(QMetaObject::invokeMethod\\(hide"
    example: "test CloudFilesUiTests::aButtonStopsTheDownload: (own window, main window in the photo view) '(QMetaObject::invokeMethod(hide, \"triggered\"), !flag(h, \"hudVisible\"))' returned FALSE. ()"
    cause: "The pointer of Qt's offscreen platform starts at 10,10. There is the top bar of the main window, and under the pointer it keeps the controls. The test moved the pointer only in the other window."
    lesson: "The pointer of the offscreen platform starts at 10,10, so whatever lies there is hovered until a test moves it in that window. Move it away first, and check that, before a test of what hides or stays. Otherwise a check that something stays can't fail."
    fix: "The test moves the pointer off the bars of the main window before the download."
    fixed_in: "ce1c9524"

  - id: a-pane-names-its-photo-as-the-list-does
    match: "Batch27JoinTests::aHeldKeyPassesPhotosThatAreOnlyOnline: \\(compared photos\\) .*\\([A-Z]:|KeysUiTests::itGoesOnInAComparison: 'stands"
    example: "test Batch27JoinTests::aHeldKeyPassesPhotosThatAreOnlyOnline: (compared photos) '(down(key, true), place() == files.path(5))' returned FALSE. (C:\\Temp\\p6.png | C:/Temp/p2.png: | downloads: | notice: )"
    cause: "After a step a pane names its photo with the separators of the system. On Windows the tests compared that with slashes, as text."
    lesson: "Compare paths by fs_watch::key() in every test, also where the text is the same on Linux. This is the third time."
    fix: "Both tests compare by key."
    fixed_in: "77d66e89"

  - id: looking-ahead-in-the-same-folder
    match: "CloudFilesTests::theViewerLooksAheadOnlyAtPhotosThatAreHere: 'place\\.of"
    example: "test CloudFilesTests::theViewerLooksAheadOnlyAtPhotosThatAreHere: 'place.of(\"prefetch\").contains(\"p3.png\")' returned FALSE. ()"
    cause: "The viewer reads ahead only the first photo of the next folder. The test expected the next one of the same folder. It was for Windows only and had never run."
    lesson: "A test for one system only is unproven until it has run there. Where a hook can play the system's part, let it run on both."
    fix: "The test has a next folder, and runs on both systems."
    fixed_in: "e5f8bfdb"

  - id: waited-for-a-callback-that-nobody-promises
    match: "CloudFilesTests::aSyncedDownloadCanBeStopped: .*cancel stop"
    example: "test CloudFilesTests::aSyncedDownloadCanBeStopped: 'synced->until([&] { return synced->said.contains(\"cancel stop.png\"); })' returned FALSE. ()"
    cause: "The test wanted Windows to tell the sync program that the reading process had been ended. Microsoft's pages don't promise that."
    lesson: "Test what the app promises. Before a test waits for a message of the system, look up whether the system promises it in this case, and only report it if not."
    fix: "The test checks that the process is gone, that nothing was opened and that the next photo opens. It reports whether the callback came."
    fixed_in: "036c9822"

  - id: online-files-without-a-desktop
    match: "CloudFilesTests::\\w+: .*(download wasn't allowed|Cannot open source file|fetch stop)"
    example: "test CloudFilesTests::openingASyncedPhotoDownloadsIt: 'viewer->imageReady() && !viewer->loading()' returned FALSE. (open.png: This photo is only online, and the download wasn't allowed.)"
    cause: "Over SSH Windows lets a test register a sync folder and then refuses every download from it. Each test waited for its whole time."
    lesson: "A test that needs something of the system tries it once, in a small way, and skips with a word to look for when the system refuses. Any other error stays red."
    fix: "The test program reads one small file first. Without a desktop a refusal is a skip that begins with SYNC-ROOT-REFUSED. On a desktop it is red."
    fixed_in: "036c9822"
```

## The tests for online files on Windows

`036c9822`, on `4a725da3`. Changed: `tests/cloud_files_tests.cpp` and `docs/runbooks/ONEDRIVE.md`. No line of the app: no fault of it was found.

**Does Windows tell the sync program when a download is stopped?** Not by any promise that Microsoft's pages make.

- [CF_CALLBACK_TYPE](https://learn.microsoft.com/en-us/windows/win32/api/cfapi/ne-cfapi-cf_callback_type) says of the cancel callback that it comes when data isn't needed any more, "usually because the originating request has been cancelled". It doesn't mention a process that ends.
- [CF_CALLBACK_CANCEL_FLAGS](https://learn.microsoft.com/en-us/windows/win32/api/cfapi/ne-cfapi-cf_callback_cancel_flags) names two reasons: the limit of 60 seconds, and a person who stops the download in the notice that Windows shows.
- [CF_HYDRATION_POLICY_PRIMARY](https://learn.microsoft.com/en-us/windows/win32/api/cfapi/ne-cfapi-cf_hydration_policy_primary): only with the policy "progressive" does Windows stop asking for the rest when the last handle is closed. The test's sync program uses "full", where the page says nothing about that.

On the test machine's desktop the callback didn't come within 30 seconds. That is one observation with one sync program, which also keeps the thread of the first callback while it holds a file. What OneDrive is told isn't known.

**Does the app really end its read?** Yes. "Stop" goes through `OnlineFetch::cancel()` to `retireIoProcess()`, which calls `QProcess::kill()`, on Windows `TerminateProcess`. Qt reports the end only when the process handle says so. In the desktop run that line of the test passed while the sync program still held the file.

| Test | Now |
|---|---|
| `aSyncedDownloadCanBeStopped` | The reading process waits before Stop and is gone after it, asked through a handle of the test's own. Nothing is opened. Another photo, a local one, opens while the sync program still holds the first. The line `CANCEL-FETCH:` in the log says whether the callback came; it decides nothing |
| All functions with `NEED_SYNC_ROOT` | The test reads one small file from its sync folder first. If Windows refuses it with one of the four codes that the worker calls "refused", the word is **`SYNC-ROOT-REFUSED`**. If the folder can't be made or registered, or the test's sync program says nothing, it is **`SYNC-ROOT-MISSING`**. Without a desktop both skip the function. Any other error, other content, or a file that can't be cleared away is red |
| `theViewerLooksAheadOnlyAtPhotosThatAreHere` | Waits 300 ms before it says that nothing was read ahead, and accepts a look that started over. A second photo beside the first shows that the viewer doesn't read that one ahead |

**On a desktop both are red, since `359465bc`.** They were skipped there too, so a gate could have passed without having downloaded anything. Whether there is a desktop is asked by `hasDesktop()` in `tests/desktop_session.hpp`, which `render_reuse` uses too. In a gate's log on the desktop, `SYNC-ROOT-` must not appear.

**Decisions taken**

- **The callback is reported, not wanted.** The alternative was to take the line out. The report costs nothing and shows it if Windows behaves differently later.
- **The next photo in the test is a local one.** The sync program of the test holds every file while it holds one. Another online photo during a held download isn't tested.
- **The runbook has a note and no new step.** A photo that loses its cloud after Stop isn't a failure.

**Runs**

| Run | Has to show |
|---|---|
| Linux, `cloud-tests`, `online`, of `036c9822` | Green: `cloud_files`, in 13 seconds |
| Linux, `cloud-tests`, `online-faults`, of `036c9822` | As intended. Green: `cf_fault_none`. Red: `cf_fault_same` (the viewer looks at the next photo of the same folder, whatever "at the end" says) and `cf_fault_read` (it doesn't ask whether the photo is here), both at the first comparison of the list. The log gives only the sizes of the lists, not the names |
| Windows, `cloud-tests`, `plain`, of `ce1c9524`, over SSH | In the lead's line, with `render_reuse` for the shared header. Green within a minute or two, with a skip that begins with `SYNC-ROOT-REFUSED` at every function that needs the sync folder |
| The same build on the desktop | Green, without `SYNC-ROOT-`, and with the lines `CANCEL-FETCH:` and `ALLOCATED` |

**Unverified.** The new lines for Stop and for the first read are for Windows only, so the Linux run doesn't even compile them. No fault was run against them: that Stop without the end of the process turns the test red is from reading.

## The Stop button on Windows

`f1747a37`, on `64738daf`. Changed: `ui/Main.qml` (the box of the download) and `tests/cloud_files_ui_tests.cpp`. **Nothing of it has been compiled or run yet**, because all runs are paused.

On Windows three rows of `aButtonStopsTheDownload` were red, and all were green on Linux. A diagnosis on Linux measured the box, the bars and the pointer, with and without the program's fonts, at 100, 125 and 150 % scale. The same diagnosis hasn't run on Windows.

| What | Cause | How sure | Now |
|---|---|---|---|
| "both" and "own window beside the grid": the text was narrower than the longest sentence | **The test.** It didn't load the program's fonts. The Windows log says that there is no font folder, and without any font Qt draws each letter as a wide box. The sentence then wraps, which it may | From the log and from reading. Linux had fonts, so it didn't show this | The test loads the fonts as the program does. It no longer measures the text, but checks what a person needs: the new test below |
| "own window, main window in the photo view": the pointer was over a bar | **The test.** The pointer of the offscreen platform is at 10,10, on the top bar. The window with the photo came up while the test moved the pointer, and the move was lost | Seen on Linux: the top bar stayed hovered for 15 seconds, and a second move ended it. That Windows fails the same way is concluded from it | The test moves the pointer until it stays off the bars, and once more right before it looks |
| The button moves when the numbers grow | **The app.** With large text the sentence can need one more line for larger numbers. The box grew and the button went up by 6 to 14 pixels, with no movement of the pointer | Measured on Linux, for example at 150 % text in a window of 1180 by 780 with the program's fonts | The box has the height for "888 of 888 MB" from the start, as it had the width |

At 125 and 150 % scale the measured width of the sentence was the same as at 100 %. The width now comes from a text that is laid out like the real one, and no longer from `TextMetrics`.

`growingNumbersLeaveTheButton` (new, two rows: in the main window and in a window of its own) lets the numbers grow at three text sizes and many widths of the window. Box and button must keep their place and the sentence must be whole. It also checks that it has seen a sentence with one line and one that got another line.

**Decision taken.** With large text there can be room for a line that is still empty, and the sentence stands in the middle of it. The alternative was to let the box grow upward and keep the button at its lower edge, which would leave it off the middle of the box.

**Found, and left.** The text in a pane that has a window of its own isn't in the program's font: that window doesn't pass the font on, so the system's own is used there. It can be read, but it looks different.

**Runs to come**

| Run | Has to show |
|---|---|
| Linux, `cloud-tests`, `stop`, of `f1747a37` | Green: `cloud_files`, `cloud_files_ui`, `batch26_join`, `batch27_join`, `translation_coverage_ui` |
| Linux, `cloud-tests`, `stopfaults`, of `f1747a37` | Green: `stop_none`, `stop_none_125`, `stop_none_150`, `stop_none_nofonts`. Red: `stop_height` and `stop_width` in `growingNumbersLeaveTheButton`; `stop_hud` in the two rows of `aButtonStopsTheDownload` with the photo view |
| Linux, `cloud-tests`, `oldnofonts`, of `64738daf` | A trial: the old test without any font. If the cause above is right, its rows "both" and "own window beside the grid" are red as on Windows |
| Windows, `cloud-tests`, `plain` and `faults`, of `f1747a37` | The same, without `stop_none_nofonts` |

For `docs/RED-RUNS.yaml`, once the runs have confirmed it:

```yaml
  - id: test-window-without-fonts
    match: "CloudFilesUiTests::aButtonStopsTheDownload: .*'text->width\\(\\) \\+ 1 >="
    cause: "The test program didn't load the program's fonts. Offscreen on Windows there are no others, so each letter was a wide box and the sentence wrapped."
    lesson: "A test that loads the window loads the program's fonts first. It checks that nothing moves or is cut off, and doesn't compare a text with a width that it measured itself."
    fix: "The test loads the fonts and looks at the button at many widths."
    fixed_in: "f1747a37"

  - id: pointer-move-lost-to-a-new-window
    match: "CloudFilesUiTests::aButtonStopsTheDownload: \\(own window, main window in the photo view\\) '!overBars"
    cause: "The test moved the pointer once, while another window came up. The bar under the old place stayed hovered."
    lesson: "After a window has come up, move the pointer until the place has changed. Move between two points, because a move to the same one is none."
    fix: "The test repeats the move until the pointer is off the bars, and again right before it looks."
    fixed_in: "f1747a37"
```
