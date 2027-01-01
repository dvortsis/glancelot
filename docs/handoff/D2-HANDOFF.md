# D2 handoff: what this build, this computer and the photo support (F043, UX-04)

- **Branch:** `claude/d2-capability`, PR [#158](https://github.com/dvortsis/glancelot/pull/158). The tip is the head of the PR.
- **Base:** `a38fd11a52b24b78d94f6531a0075d61f3372e5c`, the head of `lead/integrate-19`. Nothing else is stacked in between.
- **Contract:** `docs/contracts/CAPABILITY.md` and `include/glancelot/capability_model.hpp`. The header is unchanged. In the document the lead granted two sentences: where the sources are listed, and what the status says.
- **Code tip:** `41526804baa594c12ed33153183f2b81d2b1fb31`; the commits after it change only this document. Between `031fc762` and it only `tests/perf_enum_ui_tests.cpp` changed, so the runs at `031fc762` count for everything else. There, `capability`, `capability_ui`, `folder_grid` and all other tests of the first run passed, except for the new test in `perf_enum_ui` (see "Red tests").

## What a person sees

- **Settings > Capabilities** has four parts: photo formats, colours, display, open folder. Each has one sentence, such as "Colours are shown in sRGB.", and lines below it. A line says Yes, Partly, No or Unknown, or the fact itself, such as "60 Hz". A reason follows where there is one.
- **The metadata inspector** says how the photo is shown ("Shown in full detail."), where its colours come from, and "Bits per colour: unknown". "Read-only drive: this photo can't be renamed, moved or deleted." shows only when that is certain.
- **The reference window:** if the display system can't show a second window, the command says so and pins nothing. If the window hasn't appeared after two seconds, the pin is given up and a notice says so.
- **"RAW preview"** stands in the photo's status as long as a RAW file is on screen, with or without a colour profile and from the cache too. A later message, such as "Copied path to clipboard.", comes after it and doesn't take its place. It fades with the other bars. In the Both view the bar says it, unless the cursor is on a folder or on another file. The grid, Settings and the notices don't say it.
- **Otherwise the status** says nothing when a photo shows as expected. The words "Embedded profile converted to sRGB", "Untagged source assumed sRGB" and "Cached", each with "display profile not yet managed", are gone. Only for a photo in CMYK without a usable profile does it say "CMYK without a colour profile; colours may differ."
- **TGA** is "Partly": "Only uncompressed colour files of version 2."
- **In the grid**, a key or a click just after the folder has been listed isn't undone any more. Before, the cursor could jump back to the open photo.
- **The EXIF line "Color Space"** in the inspector says "Not calibrated" for the value 65535, and "Adobe RGB" only when the interoperability index says so.

## How it works

- `CapabilityModel` (`src/app/capability_model.cpp`) holds the facts. It drops an answer that is older or for another folder or screen, and it tells the page only what has changed.
- `CapabilityService` (`src/app/capability_service.*`) is the model with everything that fills it, one builder for each section.
- `glancelot-decoder --capabilities` (`src/worker/capabilities.hpp`) asks the rule that every photo goes through (`formatsByFirstBytes`) with the first bytes of each kind of file, and then whether there is a reader for the result. There is no second list, and it opens no file. The worker opens every format with a `QImageReader`, and the project's own TIFF reader is a Qt plugin named `tiff`, so `QImageReader::supportedImageFormats()` is what it can use. That the formats then really open is what `format_fixtures` tests with the same worker. The app asks once: one second after the first photo, or three seconds after the start. After five seconds it kills the process and says "unknown" with the reason.
- The folder's drive is looked at on a thread of its own. One question at a time, two seconds, and a newer folder takes the place of the one that waits. A drive that hangs isn't asked again until it has answered. An answer after the two seconds doesn't count, but it shows that the drive is awake: it leads to one new question, once for each folder, so that a slow drive isn't asked for ever. The question first waits for a free place among the reads (`IoScheduler`). After a second it goes ahead without one, so that thumbnails can't hold it up.
- Screens' colour profiles are read on a thread too, with the one permit that the presentation window also uses. If it is taken, there are five more tries within 16 seconds. After that, the next change of a monitor asks again.

## For the packets that wait

- **D4** writes its own snapshot: section `Colour`, `scope` = the window's screen id (`DisplayManager::computeDisplayId`), its own rising `revision`, and the item `colour.output.main` as Supported. It replaces this packet's "not matched" for that screen only, and the sentences in Settings and in the inspector change by themselves. This packet writes only the scope `""`, and sets the screen scope when the window moves. `display.<id>.icc` is Supported when a profile was found and read; on Linux it is always Unknown.
- **E4** reads `support("decoder.<format>.still")`: "unsupported" means that this installation has no reader for it, "unknown" that the decoder hasn't answered. `support("source.reachable")` is "unsupported" when the folder is gone and "unknown" when the drive doesn't answer. The names are those of the decoder: `jpeg`, `tiff`. Both are for messages only; the operation itself decides.
- **META-01-FULL** has the block `metadataShownAs` in `ui/MetadataHud.qml`, above the filter pills, which also shows without metadata. When a parser reads the bit depth, it replaces the fixed text there, and `colour.sourceBitDepth` in `CapabilityService::publishColour()`. `MetadataRecord::bitDepth` is now 0 and `colorSpace` empty until something is found.
- From QML: `app.capabilityModel` in `ui/Main.qml`, which is null in a program without the model. `item()` and `section()` are functions, so a binding also reads one of the summaries; that is what makes it look again.
- **E2** uses `exportText()`: ids, states and values that the app wrote itself. Monitors are numbered, because their id can hold a serial number. No labels, no names of profiles, no path.

## Decisions taken

| Decision | Why, and what else was possible |
| --- | --- |
| The sources are in a list of their own, `GLANCELOT_CAPABILITY_SOURCES` | Agreed with the lead; the contract says so now. About 30 test programs compile that list, and most of them have neither Qt Quick's private parts nor `src/render`. |
| `capabilities` in `ViewerContext` is a pointer, null by default | The tests that load `Main.qml` keep working without starting a decoder. The page then says "Not checked yet." |
| `display.referenceWindow` checks `visibility === Window.Hidden`, as the contract says | A covered or minimised window counts as shown. |
| A fact takes the place of the badge | "Refresh rate: 60 Hz" says more than "Yes" and a second line. |
| The badge has no colour of its own | Words carry the state. "No" isn't an error here. |
| The search of the page finds plain text only | The settings search also accepts letters in order, which finds something in these sentences for almost any word. |
| "Bits per colour: unknown" shows for every photo | The contract asks for it ("Hand-offs", Metadata HUD) until META-01-FULL or D6 reads it. |
| WBMP is "Partly": "Folders don't list these files." | The decoder opens it, and folders leave it out. |
| TGA is "Partly", and the summary doesn't name it | The decoder refuses compressed, grey and older files. A plain "Yes" would be wrong for many of them. |
| "colour", not "color" | The app's texts on `main` have both: "colour" in Settings, "color" in the settings of monitors. All of this packet's texts say "colour", and the line stands beside "PNG with 16 bits per colour". |
| Home and End do nothing on the page | On a line that is higher than the page they would have to mean its beginning and its end as well, which is more than a few lines of code. Up, Down and Tab reach everything. |
| Any key but a modifier alone ends the placement of the grid's cursor, also after the listing | That was the rule while the listing ran. It now holds until the placement has run. |
| The protocol version of the decoder stays | The mode is new, and no old message changed. An older decoder answers with an error, which gives "unknown". |
| The worker tells of CMYK in the `color` field that it already sends, with a text that both sides share (`kPlainInk`) | No new field and no new protocol version. It sees the format before the conversion, so it costs nothing. |
| "RAW preview" is put before the message in `ui/Main.qml`, from `imageReady` and `imageTier` | It is about the photo on screen. As a part of `ViewerController::status()` the grid and the notices said it too; as a message of its own it would be gone after the first sort or copy. |
| Only the tier "preview" counts | The decoder refuses it for every file that isn't RAW, and the cache keeps the tier that the decoder named. A JPEG photo that is shown through a smaller step is in the tier "fit". |
| In the Both view it also stands before "Selected: 1 item" | The cursor nearly always selects its file there, so the message alone would rarely show it. |
| `IoScheduler::instance()` is never destroyed | A thread that hangs on a drive can come back while the program ends. A check before the call would leave a gap between the check and the call. `src/app/io_scheduler.cpp` belongs to E1B, whose branch merges without a conflict. |
| For a document the inspector says "First page: …" | The decoder tells only of the colours of the first page. |
| Of the decoder's texts only that one reaches the status | A broken profile can't be told from a missing one (see "Limits"), and a warning for every photo without a profile would be noise. |
| Safe mode with nothing else to say reads "Safe mode" | It had a dot behind it with nothing after it. |
| Each (section, scope) is rebuilt as a whole | As the contract says. The model compares, so nothing is drawn again for the same facts. |

## Where it meets other open changes

Checked with `git merge-tree` against the branches on January 1, 2027. No conflict with PR 153 (E1B), 155, 149, 144, 143 and 156 (C3). PR 149 and 24 also change `src/app/metadata_parser.cpp`, in other places. The others meet in lines that both sides add:

- PR 131 (C1B) and those stacked on it, 134, 148 and 154: `src/worker/main.cpp`. C1B conflicts with the base there too, without this change.
- PR 134 (C2A) and 157 (C3-VIEW): `translations/glancelot_en_XA.ts`, and `visible` of `statusToast` in `ui/Main.qml`. There, take their version and keep `!stepsAside && (...)`, and replace `viewer.status.length > 0` in it by `(viewer.status.length > 0 || app.rawPreviewShown)`.
- PR 147 (E5-REQ) and PR 171 (batch 21, which holds it): `src/app/viewer_context.hpp`, where both sides stay, and the translations. PR 150: `src/app/viewer_context.hpp`.
- **Batch 21 and `revealItem`, without a conflict in Git:** `tellBinding` in its `ui/SettingsDialog.qml` passes the whole row of a command to `revealItem`. Here `revealItem` shows the beginning of an item that is higher than the page, so the message at the row's end could stay out of sight. After the join it has to pass the message itself, and the answer buttons reveal themselves when they get the focus. Check it at 540x360 and 200 percent.
- PR 163 (D3): the include lines in `CMakeLists.txt`, the translations and `ui/Main.qml`.
- PR 141: the include lines in `CMakeLists.txt`.
- PR 12, 24, 27 and 140 conflict too, but they already do with the base. PR 12 also changes `ui/PhotoGrid.qml` and `tests/perf_enum_ui_tests.cpp`. PR 24 and 27 add to the same lists in `cmake/ViewerSources.cmake` and `CMakeLists.txt`.

## Grant check

`git diff --name-only a38fd11a..HEAD` names 37 files and this document. Outside the row and the brief:

- New files of this packet that the row doesn't name: `src/app/capability_probes.*`, `src/app/capability_service.*`, `src/app/window_placement.hpp`, `src/worker/capabilities.hpp`, `ui/CapabilityPage.qml`. The brief asks for the worker mode in a file of its own.
- `src/app/display_manager.cpp`, `src/app/monitor_customization.cpp`: one line each, for the one rule in `src/app/window_placement.hpp` that the contract asks for.
- `ui/Main.qml`: the `reference-pin` handler, the `referenceWindow` block (both named in the contract), one property and one line at `MetadataHud`. Granted for the review: `rawPreviewShown`, `withRawPreview` and their use in `statusToast` and `gridSummary`, which also got its `objectName`.
- `ui/SettingsDialog.qml`: the entry in the list of sections, the page, one line in the search, `revealItem` for an item that is higher than the page, and `scrollThrough` for the arrow keys on one.
- Granted by the lead on January 1, 2027: the default of `bitDepth` in `include/glancelot/metadata_model.hpp`, the two sentences in `docs/contracts/CAPABILITY.md`, the lines in `docs/SUPPORTED-CAPABILITIES.md`, EXIF's colour space in `src/app/metadata_parser.cpp`.
- Granted by the lead for the review: the condition in `settleByUser` in `ui/PhotoGrid.qml`. Its test is in `tests/perf_enum_ui_tests.cpp`, beside those of the same function.
- For the review: the function `instance()` in `src/app/io_scheduler.cpp`.
- For CMYK: one text in `src/worker/decode_protocol.hpp`, an optional output in `src/worker/picture_reader.hpp`, one assertion in `tests/format_fixture_tests.cpp`.
- `tests/cache_tests.cpp` and `tests/late_baseline_tests.cpp`: one assertion each, which expected the old words.

## Fail before

One build holds all faults (`faults.patch`, not in the repository). `D2_FAULT` switches on one at a time, and each runs only its row. Each must fail. The rows `d2_control_*` of the same build run the same functions with no fault switched on, and must pass. Capital letters have `new_` in the name of their row. **Queued; the output follows here.**

| Fault | Change | Row that must fail |
| --- | --- | --- |
| a | an older answer counts | `onlyANewerAnswerCounts` |
| b | the same facts are announced again | `onlyANewerAnswerCounts` |
| c | the answer for another folder counts | `anotherScopeDoesNotCount` |
| d | the screen's own item doesn't replace the general one | `theScreenOfTheWindowAddsItsOwn` |
| e | a list that is too long isn't cut | `aListThatIsTooLongSaysSo` |
| f, g | the export keeps any value; monitors keep their id | `theExportNamesNoPathAndNobody` |
| h | a decoder of another version counts | `aDecoderThatDoesNotAnswerLeavesUnknown` (newer) |
| i | a format can be both there and missing | `onlyAProperAnswerCounts` (in both lists) |
| j | a decoder that hangs has no limit | `aDecoderThatDoesNotAnswerLeavesUnknown` (hangs) |
| k | the decoder is asked before the first photo | `theFirstPhotoComesBeforeTheQuestion` |
| l | a late answer counts for the new folder | `aLateAnswerIsNotAboutTheNewFolder` |
| m, n | a drive has no limit; a silent drive is asked again | `aDriveThatDoesNotAnswerIsUnknown` |
| o | a folder that is gone gives no reason | `aFolderThatIsGoneSaysSo` |
| p | the failed reference window is forgotten when a monitor changes | `theReferenceWindow` |
| q | a colour profile isn't noticed | `theColoursAreThoseOfTheOpenPhoto` |
| r | "Unknown" counts as a colour space | `monitorsSayWhatTheSystemSays` |
| s | the metadata reader says 8 bits | `theMetadataInventsNothing` |
| t | the decoder lists all of Qt's readers | `theDecoderSaysWhatItReallyReads` |
| u | a change of the presentation isn't followed | `thePresentationSaysItsColours` |
| 0 | a text is missing in the catalog; a fixed claim is in the sources | `everyTextIsInThePseudoLocale`, `noFixedClaimIsLeft` |
| v | a new fact builds the lines anew | `aNewFactKeepsTheFocus` |
| w | read-only shows while it is unknown | `readOnlyIsShownOnlyWhenItIsSure` |
| x | every line says Yes | `settingsListAllFourSections` |
| y | the command pins without a second window | `noSecondWindowNoPin` |
| z | nobody looks whether the window appeared | `aWindowThatNeverAppearsIsGivenUp` |
| 1 | a window that is there is given up too | `aWindowThatIsThereStays` |
| 2, 3 | the arrow keys do nothing; the page doesn't follow | `theKeyboardReachesEveryLine` |
| 4 | the search lists the page but shows nothing of it | `theSearchFindsALine` |
| 5 | a reason doesn't wrap | `nothingIsCutOff` (540x360, 200 percent) |
| 6 | the inspector doesn't say where the colours come from | `theInspectorSaysHowThePhotoIsShown` |
| 7 | the decoder's words are in the status again | `late_baseline`, `theInspectorSaysHowThePhotoIsShown` |
| A, B | "not calibrated" is called Adobe RGB; the interoperability index isn't read | `notCalibratedIsNotAdobeRgb` |
| C | the worker doesn't notice CMYK without a profile | `onlyAColourProblemIsInTheStatus`, `format_fixtures` (4 rows) |
| D | the status says "Cached" again | `onlyAColourProblemIsInTheStatus` |
| E, F | a late answer leads to no new question; to a new one each time | `aDriveThatWakesUpIsAskedOnceMore`, `aDriveThatIsAlwaysLateIsNotAskedForEver` |
| H | nothing says that a RAW file is shown through its preview | `aRawPhotoSaysThatItIsAPreview` |
| O, P | the grid says it too; the Both view says it while the cursor is on a folder | the same |
| S, T | a line that is higher than the page shows its end; the arrow keys leave it before its end was seen | `theKeyboardReachesEveryLine` |
| U | a line that was left stays a tab stop | the same |
| W | the heading and the summary stay out of sight at the first line | the same |
| V | a key counts only while the listing runs (the line as it was) | `aKeyAfterTheListingDecidesThePlacement` in `perf_enum_ui` |
| Q, R | the notice of a refused shortcut says it; the bar of the Both view doesn't | the same |
| I | the question to the drive waits for a free place without end | `thumbnailsDoNotKeepTheDriveWaiting` |
| J | the search for colour profiles has no end | `theSearchForProfilesEnds` |
| K | the scheduler is destroyed at the end of the program | `theSchedulerOutlivesEveryThread` |
| L | "Adobe RGB" also changes the line of another EXIF block | `anotherExifBlockKeepsItsOwnLine` |
| M | a long answer is wider than a narrow page | `nothingIsCutOff` (540x360, 200 percent) |
| N | the colours of a document aren't said of its first page | `theColoursAreThoseOfTheFirstPage` |
| G (Linux only) | the new question is used up while another late answer is still out | `theNewQuestionWaitsForAllLateAnswers` |

## Runs

| Run | Log | Result |
| --- | --- | --- |
| `capability`, `capability_ui`, `folder_grid`, `perf_enum_ui`, the `b1_followup` tests, `tab_file_name_ui` | `d2-031fc762-ui.log` | 11 of 12 passed. `perf_enum_ui`: 194 passed, 1 failed, 2 skipped |
| `perf_enum_ui` after the correction, fault V, and the row that must pass, all in the build with the faults | `d2-41526804-key.log` | queued |
| Both new programs and the existing tests around them, now with the other tests of the grid | `d2-031fc762.log` | queued; its rows for `aKeyAfterTheListingDecidesThePlacement` don't count, see the run above |
| The faults above, and the rows that must pass | `d2-031fc762-faults.log` | queued; its rows for `aKeyAfterTheListingDecidesThePlacement` don't count, see the run above |
| Pictures of the page and the inspector | `d2-031fc762-shots.log` | queued |
| Build of the programs at `1f1cd6a0` | `d2-1f1cd6a0-compile.log` | built in 667 s |
| `capability_ui` at `1f1cd6a0` | `d2-1f1cd6a0-ui.log` | 24 passed, 1 failed |
| The failed test, printing the grid's state | `d2-1f1cd6a0-diag.log` | showed the cause below |

## Red tests

Both were red at `c50240e1` (log `e4-c50240e1.log`) and come from this packet, not from E4. `theKeyboardReachesEveryLine` is green since `1f1cd6a0`, and its warnings are gone. `aRawPhotoSaysThatItIsAPreview` was red there once more at the same step, so the cause that stood here first was wrong: the listing had ended. A run that printed the state showed the true one.

| Test | Cause | What to do differently |
| --- | --- | --- |
| `theKeyboardReachesEveryLine` | A fault of the app. At 200 percent in the smallest window, "Colours matched to the monitor" is higher than the page. `revealItem` scrolled to its end, so its beginning was hidden. The page now shows the beginning, and the arrow keys scroll through such a line before they go on. | When something is scrolled into view, decide what happens if it is higher than the view, and test that with the longest text, the largest size and the smallest window. |
| the same, warnings in the log | A fault of the app. A line was made the current one before it had the focus. Qt doesn't let an item stop being a tab stop while it has the focus, so every line that was left stayed one. | Move the focus first, and let the focus set what is current. Read the warnings of a new UI test, also when it passes. |
| `aRawPhotoSaysThatItIsAPreview` | A fault of the app, and of the test's wait. Going from the grid to the Both view hides the grid for a moment, empties it and lists the folder again. When the listing ends, the grid queues the placement of its cursor on the open photo. Home came before that ran: the cursor went to the folder, and then the placement put it back on the photo. `settleByUser` gave the placement up only while the listing ran. It now does so until the placement has run. | A red test at the same step after a fix means that the cause was wrong, so print the state before the next guess. |
| the same, for who changes the grid | What waits for the end of a listing runs a moment after it. A check of `loading` leaves that moment open. | Ask whether the waiting step is still to come, not whether the listing runs. Test with a key in between. |
| `aKeyAfterTheListingDecidesThePlacement` (new, red at `031fc762`) | A fault of the test, in its preparation. The definitive order queues a placement too. The test opened the next photo before that ran, so it found the photo's row, and nothing was left to wait. Read from the code; the run at the new tip confirms it or not. | Run what an earlier signal has queued before changing what it will find. Let a check of several things print each of them. |

## Failure and cancellation cases covered

A decoder that hangs, is missing, ends with an error, says nonsense, says too much, or has another version. A drive that doesn't answer, answers late once or each time, or is gone. A folder changed while its question is open. A list that is too long. A reference window that the system refuses or doesn't show.

## Review

`docs/verification/D2-REVIEW.md` on `claude/review-d2` read `ffee9629`. B-1, B-2, D-1, N-1 and N-3 to N-7 are done. N-2 stays as the contract says: the folder is looked at again only when it changes. The second round, at `d2f61589`, found B-3 (two tests expected an answer from the cache after `open()`, which never uses it) and B-4 ("RAW preview" in the grid and in notices). Both are done in `55c80995`. The fourth round (`D2-REVIEW-R4.md`, `d24d049e` on `claude/review-d2-r4`) asked for the fix in the grid (B-1), TGA (B-2), the heading at the first line (N-1) and two more checks in the keyboard test (N-4). All are done in `031fc762`; `41526804` corrects the new test. Its notes N-2 (Home and End), N-3 and N-5 are left as they are.

## Limits

- If the photo is in a window of its own while the grid fills the main window, nothing says "RAW preview" there. The inspector does.
- On later pages of a document, the status and the inspector still speak of the first page's colours.
- A photo in red, green and blue with a broken profile counts as one without a profile: Qt gives the same answer for both. So nothing is said about it.
- A JPEG photo that says Adobe RGB only in its EXIF data, without a profile, is still shown as sRGB, as before this packet, and looks a little dull. The inspector shows both facts.
- `IoScheduler` holds its lock while it asks a drive what kind it is. The look at a folder calls it only after the drive has answered, but a drive that goes away just then can make others wait. Callers before this packet have the same risk. The lead passes it on to E1B.
- When a folder that couldn't be read comes back, the grid returns to the place where the user was. A key in the moment before that is kept, but the view can still scroll to the old place. This was so before this packet.

## Unverified

- Everything until the runs are through. The Windows lines (`lookAtSource`, colour profiles, the graphics names) haven't been compiled at all.
- A read-only drive: the test needs `GLANCELOT_READONLY_FILE` and says UNVERIFIED without it.
- Wayland, a real second monitor, a graphics card, and whether a monitor's profile, refresh rate or HDR is right. `colour.physical` stays Unknown.
- A screen reader with a person. The tests read the names that it gets.
- How it looks. Nobody has seen the page yet, so the rendered part of the design check waits for the pictures. Two things to look at there: whether the many "Yes" badges are too busy, and the two columns at 200 percent.
- AgentMemory wasn't reachable in this session.

## Design check

`application-interface-design` and the skills for spacing, typography, geometry and responsive layout were read before the page was written; `layout-grids`, `iconography-ui` and `design-review` in full afterwards, against the code of the page. `motion-ui` wasn't read: the page has no motion.

- Badges and plain facts share one right edge, and the reason stands below both, so the lines of text stay in step. One column is right for lines that are read one by one, and the dialog limits their width.
- All icons are of the app's one family and only decorate; the words carry the meaning.
- Changed: the lock beside "Read-only drive" grows with the text size. It had a fixed size.

## Open questions for the lead

None.
