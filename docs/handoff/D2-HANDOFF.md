# D2 handoff: what this build, this computer and the photo support (F043, UX-04)

- **Branch:** `claude/d2-capability`, PR [#158](https://github.com/dvortsis/glancelot/pull/158). The tip is the head of the PR.
- **Base:** `a38fd11a52b24b78d94f6531a0075d61f3372e5c`, the head of `lead/integrate-19`. Nothing else is stacked in between.
- **Contract:** `docs/contracts/CAPABILITY.md` and `include/glancelot/capability_model.hpp`, both unchanged.
- **Nothing of it has been compiled or run yet.** Three runs wait on the Linux machine, all at `2946c4a177df470901781b3f37d35e6fdc6cd335`. Their output follows here.

## What a person sees

- **Settings > Capabilities** has four parts: photo formats, colours, display, open folder. Each has one sentence, such as "Colours are shown in sRGB.", and lines below it. A line says Yes, Partly, No or Unknown, or the fact itself, such as "60 Hz". A reason follows where there is one.
- **The metadata inspector** says how the photo is shown ("Shown in full detail."), where its colours come from, and "Bits per colour: unknown". "Read-only drive: this photo can't be renamed, moved or deleted." shows only when that is certain.
- **The reference window:** if the display system can't show a second window, the command says so and pins nothing. If the window hasn't appeared after two seconds, the pin is given up and a notice says so.
- **The status bar** no longer says "display profile not yet managed".

## How it works

- `CapabilityModel` (`src/app/capability_model.cpp`) holds the facts. It drops an answer that is older or for another folder or screen, and it tells the page only what has changed.
- `CapabilityService` (`src/app/capability_service.*`) is the model with everything that fills it, one builder for each section.
- `glancelot-decoder --capabilities` (`src/worker/capabilities.hpp`) asks the rule that every photo goes through (`formatsByFirstBytes`) with the first bytes of each kind of file, and then whether there is a reader for the result. There is no second list, and it opens no file. The worker opens every format with a `QImageReader`, and the project's own TIFF reader is a Qt plugin named `tiff`, so `QImageReader::supportedImageFormats()` is what it can use. That the formats then really open is what `format_fixtures` tests with the same worker. The app asks once: one second after the first photo, or three seconds after the start. After five seconds it kills the process and says "unknown" with the reason.
- The folder's drive is looked at on a thread of its own. One question at a time, two seconds, and a newer folder takes the place of the one that waits. A drive that hangs isn't asked again until it has answered.
- Screens' colour profiles are read on a thread too, with the one permit that the presentation window also uses.

## For the packets that wait

- **D4** writes its own snapshot: section `Colour`, `scope` = the window's screen id (`DisplayManager::computeDisplayId`), its own rising `revision`, and the item `colour.output.main` as Supported. It replaces this packet's "not matched" for that screen only, and the sentences in Settings and in the inspector change by themselves. This packet writes only the scope `""`, and sets the screen scope when the window moves. `display.<id>.icc` is Supported when a profile was found and read; on Linux it is always Unknown.
- **E4** reads `support("decoder.<format>.still")`: "unsupported" means that this installation has no reader for it, "unknown" that the decoder hasn't answered. `support("source.reachable")` is "unsupported" when the folder is gone and "unknown" when the drive doesn't answer. The names are those of the decoder: `jpeg`, `tiff`. Both are for messages only; the operation itself decides.
- **META-01-FULL** has the block `metadataShownAs` in `ui/MetadataHud.qml`, above the filter pills, which also shows without metadata. When a parser reads the bit depth, it replaces the fixed text there, and `colour.sourceBitDepth` in `CapabilityService::publishColour()`. `MetadataRecord::bitDepth` is now 0 and `colorSpace` empty until something is found.
- From QML: `app.capabilityModel` in `ui/Main.qml`, which is null in a program without the model. `item()` and `section()` are functions, so a binding also reads one of the summaries; that is what makes it look again.
- **E2** uses `exportText()`: ids, states and values that the app wrote itself. Monitors are numbered, because their id can hold a serial number. No labels, no names of profiles, no path.

## Decisions taken

| Decision | Why, and what else was possible |
| --- | --- |
| **Differs from the contract, see question 4:** the sources are in a list of their own, `GLANCELOT_CAPABILITY_SOURCES` | The contract says "in the viewer sources", but about 30 test programs compile that list, and most of them have neither Qt Quick's private parts nor `src/render`. |
| `capabilities` in `ViewerContext` is a pointer, null by default | The tests that load `Main.qml` keep working without starting a decoder. The page then says "Not checked yet." |
| `display.referenceWindow` checks `visibility === Window.Hidden`, as the contract says | A covered or minimised window counts as shown. |
| A fact takes the place of the badge | "Refresh rate: 60 Hz" says more than "Yes" and a second line. |
| The badge has no colour of its own | Words carry the state. "No" isn't an error here. |
| The search of the page finds plain text only | The settings search also accepts letters in order, which finds something in these sentences for almost any word. |
| "Bits per colour: unknown" shows for every photo | The contract asks for it ("Hand-offs", Metadata HUD) until META-01-FULL or D6 reads it. |
| WBMP is "Partly": "Folders don't list these files." | The decoder opens it, and folders leave it out. |
| The protocol version of the decoder stays | The mode is new, and no old message changed. An older decoder answers with an error, which gives "unknown". |
| Each (section, scope) is rebuilt as a whole | As the contract says. The model compares, so nothing is drawn again for the same facts. |

## Where it meets other open changes

Checked with `git merge-tree` against the branches on January 1, 2027. No conflict with PR 153 (E1B), 155, 149, 144, 143 and 156 (C3). The others meet in lines that both sides add:

- PR 131 (C1B) and those stacked on it, 134, 148 and 154: `src/worker/main.cpp`. C1B conflicts with the base there too, without this change.
- PR 134 (C2A) and 157 (C3-VIEW): `translations/glancelot_en_XA.ts`.
- PR 147 (E5-REQ): `src/app/viewer_context.hpp` and the translations. PR 150: `src/app/viewer_context.hpp`.
- PR 141: the include lines in `CMakeLists.txt`.
- PR 12, 24, 27 and 140 conflict too, but they already do with the base. PR 24 and 27 add to the same lists in `cmake/ViewerSources.cmake` and `CMakeLists.txt`.

## Grant check

`git diff --name-only a38fd11a..HEAD` names 27 files and this document. Outside the row and the brief:

- New files of this packet that the row doesn't name: `src/app/capability_probes.*`, `src/app/capability_service.*`, `src/app/window_placement.hpp`, `src/worker/capabilities.hpp`, `ui/CapabilityPage.qml`. The brief asks for the worker mode in a file of its own.
- `src/app/display_manager.cpp`, `src/app/monitor_customization.cpp`: one line each, for the one rule in `src/app/window_placement.hpp` that the contract asks for.
- `ui/Main.qml`: the `reference-pin` handler, the `referenceWindow` block (both named in the contract), one property and one line at `MetadataHud`.
- `ui/SettingsDialog.qml`: the entry in the list of sections, the page, and one line in the search.

## Fail before

One build holds all faults (`faults.patch`, not in the repository). `D2_FAULT` switches on one at a time, and each runs only its row. Each must fail. **Queued; the output follows here.**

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
| 7 | the old words are in the status again | `late_baseline` |

## Runs

| Run | Log | Result |
| --- | --- | --- |
| Both new programs and 19 existing tests | `d2-2946c4a1.log` | queued |
| Pictures of the page and the inspector | `d2-2946c4a1-shots.log` | queued |
| The faults above | `d2-2946c4a1-faults.log` | queued |

## Failure and cancellation cases covered

A decoder that hangs, is missing, ends with an error, says nonsense, says too much, or has another version. A drive that doesn't answer, answers late, or is gone. A folder changed while its question is open. A list that is too long. A reference window that the system refuses or doesn't show.

## Known gaps, for the next change of the code

- A drive that answers after the two seconds, such as a disk that was asleep, stays "didn't answer in time" until another folder is opened. A late answer should lead to one new question, once for each folder, so that a slow drive isn't asked for ever.
- The faults build has no row that must pass. Without one, a row that the patch itself breaks looks like a fault that was found. Until then, compare with the same rows of the main run.

## Unverified

- Everything until the runs are through. The Windows lines (`lookAtSource`, colour profiles, the graphics names) haven't been compiled at all.
- A read-only drive: the test needs `GLANCELOT_READONLY_FILE` and says UNVERIFIED without it.
- Wayland, a real second monitor, a graphics card, and whether a monitor's profile, refresh rate or HDR is right. `colour.physical` stays Unknown.
- A screen reader with a person. The tests read the names that it gets.
- How it looks. Nobody has seen the page yet, so the check that `design-review` asks for waits for the pictures. `layout-grids`, `iconography-ui` and `design-review` were read only in part and after the page was written. `motion-ui` wasn't read: the page has no motion.
- AgentMemory wasn't reachable in this session.

## Open questions for the lead

1. The status bar still shows the decoder's own words, such as "Embedded profile converted to sRGB". The contract asks for that. The inspector says it now, and it is no news to a person. Should it go?
2. EXIF's colour space 65535 means "not calibrated". `src/app/metadata_parser.cpp` calls it "Adobe RGB". That is outside this packet; META-01-FULL or D6 could take it.
3. `MetadataRecord::bitDepth` still starts at 8 in `include/glancelot/metadata_model.hpp`. The parser sets 0, so nothing shows it. The header wasn't granted.
4. The contract puts the model "in the viewer sources". Here it has its own list (see "Decisions taken"). Is that all right?
5. A CMYK photo without a profile is also described as "It has no colour profile, so sRGB is assumed". The decoder's answer doesn't tell the two apart.
6. `IoScheduler` holds its lock while it asks a drive what kind it is. The look at a folder calls it only after the drive has answered, but a drive that goes away just then can still make others wait for the lock. Callers before this packet have the same risk. E1B owns that file.
7. `docs/SUPPORTED-CAPABILITIES.md` wasn't changed. Should it name the page?
