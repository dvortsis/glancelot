# D2 review: capability model and its surfaces (PR 158)

- **Verdict:** APPROVED at `07f691a4` (third round, at the end). First round (`ffee9629`): B-1 and B-2. Second round (`d2f61589`): B-3 and B-4. All four are fixed.
- **Reviewer:** a fresh-context subagent of the lead. I implemented none of this packet.
- **Reviewed:** `git diff a38fd11a52b24b78d94f6531a0075d61f3372e5c ffee9629ef880544c906c5926f6f64a3ef2ffb92` on `claude/d2-capability`. The last code commit is `714846571fd6f1f4437f39799c29a15880769a80`.
- **Method:** by reading. I built and ran none of the code. I ran only Python and Git checks.

## Blocking

### B-1. A new assertion fails for `jpeg-ycck.jpg`

`tests/format_fixture_tests.cpp:540` expects the word about plain ink only for files with "cmyk" in the name. `jpeg-ycck.jpg` is also a picture in four inks without a profile (`scripts/generate-fixture.py:774`, `ink_jpeg(ycck=True)`), but its name doesn't contain "cmyk".

- Qt's reader gives CMYK for it. Before FORMAT-GAPS it was a known gap with `jpeg-cmyk.jpg`, because the conversion refused a CMYK picture without a profile (`docs/handoff/FORMAT-GAPS-HANDOFF.md:11`, which names YCCK).
- So `inkToRgb` sets `plainInk` (`src/worker/picture_reader.hpp:286-295`), the worker answers with `kPlainInk`, and line 541 compares true with false.
- Result: `FormatFixtureTests::decodes(jpeg-ycck.jpg)` is red, and with it the full suite. This follows from the code and the earlier results; I haven't seen it run.

The worker is right, and the test is wrong. Add `ycck` to the condition, or take the four inks from the fixture list. Control C in the handoff then turns four rows red, not three. Run: `ctest -R format_fixtures`.

### B-2. "Folder can be opened: Yes" is said of a folder that can't be opened

`src/app/capability_service.cpp:398-399` says Yes when `lookAtSource` finds the folder. That only asks for its attributes (`GetFileAttributesW`, `stat`; `src/app/capability_probes.cpp:116-123`, `:135-140`), which also works for a folder that the user may not list.

Scenario: open a photo by its path from a folder that allows passing through but not listing. `directory()` is the photo's folder as soon as it is opened (`src/app/viewer_controller.cpp:2189`), whether or not the listing works, and the attributes can be read. So Settings says "Folder can be opened: Yes". The contract rules out claims that the app hasn't established.

The id and the value of `source.reachable` are fine for E4 and A7. Only the label says too much. Change it to what was established, such as "Folder found", with its `en_XA` entry.

## For the lead to decide (not blocking)

- **D-1. With the inspector closed, nothing says that a RAW file is shown through its preview.** `colourNotice` (`src/app/viewer_controller.cpp:722-725`) also drops "RAW embedded preview sRGB" (`src/worker/main.cpp:426`). Only the inspector now says "Shows the preview inside the file." (`ui/MetadataHud.qml:196-197`). The base said it only sometimes: not for a preview with a colour profile, and not for a photo from the cache. But the old contract sentence asked for the tier label in the status, PERF-03 asks that low-resolution previews are identified, and the handoff doesn't name this loss. Accept it on record, or plan a label outside the inspector.

## Not blocking

- **N-1. The drive question can wait long.** `src/app/capability_service.cpp:361` asks for admission without a path, so the scheduler treats the drive as unknown and admits it only when no other background read runs. While thumbnails keep coming, "Not checked yet." stays. It is honest, only late.
- **N-2. An answer about the same folder isn't renewed.** `followFolder` returns when the scope is the same (`:341`). After a card is pulled out or its lock is changed, the old Yes stays until the folder changes. The contract asks only on a folder change, so this is as agreed.
- **N-3. `m_profileRetry` has no end.** It fires every 500 ms while the shared colour worker is busy or all threads hang (`:302`, `:320`). Cheap, but a longer pause after some tries would be better.
- **N-4. `nameAdobeRgb` looks through all rows for each matching EXIF entry** (`src/app/metadata_parser.cpp:154`, called at `:348` and `:353`), and it can also rename a row of an earlier EXIF block. Both are bounded and off the interface thread. Remembering the row would solve both.
- **N-5. In a narrow window an answer may be as wide as the page** (`ui/CapabilityPage.qml:146`), although its cell is narrower by the padding. Look at a long answer at 200 percent in the evidence pictures.
- **N-6. Closing while a drive hangs.** `~DetachedWork` waits up to 200 ms on the interface thread (`src/app/capability_probes.hpp:27-30`), then leaves the thread behind. If the drive answers just while the program ends, that thread goes on to `IoScheduler::instance()` (`src/app/capability_probes.cpp:146`, `:50`), a static object that may be gone by then (`src/app/io_scheduler.cpp:295`). `storageOf` guards its own cache against exactly this, but not the scheduler. The window is tiny and the result is at most a crash at exit. Fix: let the work check that its owner is still there before it asks the scheduler.
- **N-7. In a file with several pages the colour line is about the first page.** `shownColour` comes from the decode of the file, and the pages that follow bring no word about colours. `tiff-cmyk-pages.tif` is such a file: page 1 is in colour, page 2 is CMYK without a profile. On page 2 the inspector still gives the answer for page 1, and the status says nothing about CMYK. Name it as a known limit, or say "first page".

## What I checked without a finding

- **Honesty.** A decoder that is missing, hangs, answers with garbage or is older leads to Unknown with a reason, never to a No.
- **Start and late answers.** The questions wait for the first photo or 3 s. Late answers are dropped by question number and scope. A drive that hangs isn't asked again for each folder, and the threads are limited to four.
- **Diagnostics text.** It holds ids, states and plain values. I found no path, user name or host name in it.
- **Reference window.** The check looks at the window's own visibility, so a slow system doesn't lose its window.
- **Metadata.** Colour space 65535, R03, the order of ICC and EXIF, and an unknown bit depth.
- **Status.** No code or test that I found relies on the old words or on a text that is never empty. Failures, the scaled preview and the copy messages stay.
- **Compile and QML errors.** None found by reading, for MSVC or GCC. The app and the tests that need private Qt headers link `Qt6::GuiPrivate`.
- **Translations.** The strings of the changed files that my script could read have finished `en_XA` entries.
- **Tests.** No fixed sleep without a reason and no deadline under 10 s that would block. The existing settings tests don't depend on the number of sections.
- **Consumers.** D4, E4 and META-01-FULL get what the contract names.
- **Repository checks at the head.** `scripts/ci/pr_guard.py` against the base: 0 errors. `scripts/ci/check_capabilities.py`: 45 variants match.
- **Collisions.** `git merge-tree` against the open pull requests on January 1, 2027 agrees with the handoff's list. No conflict with `main`.

## Unverified

- Everything that needs a build or a run, on Windows and Linux, including B-1 and the four controls.
- How the page and the inspector look: 200 percent, narrow, high contrast, screen reader. I read the QML with the design-review skill, but not with application-interface-design.
- A real read-only drive, a drive that hangs, Wayland, and a real second display.

# Second round

- **Verdict:** CHANGES REQUIRED. Two small fixes, B-3 and B-4.
- **Reviewed:** `git diff ffee9629ef880544c906c5926f6f64a3ef2ffb92 d2f615892b6434ba77548c12db07d2c2f2c097b9`, by reading. I built and ran nothing of it.
- **Earlier points:** B-1, B-2 and N-1, N-3 to N-7 are done. N-2 stays as the contract says. D-1 is decided: "RAW preview" stands before the message. B-4 is about where.

## Blocking

### B-3. Two tests expect an answer from the cache that can't come

`tests/capability_tests.cpp:600` (`aRawFileAlwaysSaysThatItIsAPreview`, new) and `:584` (`onlyAColourProblemIsInTheStatus`) call `viewer.open(path + "/a…")` and then expect `isLastDecodeCacheHit()`. I missed `:584` in the first round.

- An explicit `open()` never uses the cache: `cacheReuseAllowed=fromNavigation` (`src/app/viewer_controller.cpp:2543`), and only the navigation sets that (`:1892`).
- Without it `revisionOnly` is false (`:1683`), and only an answer to a revision question sets `lastDecodeCacheHit` (`:1808`). It was set to false at `:1684`.
- Result: both tests are red, and the lines after the check don't run.

Fix: go back with `viewer.previous()`, twice from the third file, and wait for the name after each step. `CacheTests::cacheHitOnRevisit` does it that way. Run: `ctest -R "^capability$"`.

### B-4. "RAW preview" is also said where no RAW photo is shown, and inside other messages

The part is in `ViewerController::status()` (`src/app/viewer_controller.cpp:2360-2366`), so everyone who reads the status gets it. While a RAW file is open:

- **Grid view:** the bar (`ui/Main.qml:2393`) says "RAW preview" although the grid covers the photo. It reads like a word about the file under the cursor, which may be a JPEG. It also takes the place of the keyboard hint for good. The handoff lists this as a limit.
- **Both view:** the preview follows the cursor. On a folder or an unsupported file it covers the photo (`previewState`, `ui/Main.qml:53-74`), and the bar still says "RAW preview".
- **Settings:** a refused shortcut reads "RAW preview · That shortcut is invalid …" (`ui/SettingsDialog.qml:908`). Errors of export, import and reset do the same (`:996`, `:1011`, `:1034`, `:1036`).
- **Reference window:** the notice reads "RAW preview · Not enough image memory …" (`ui/Main.qml:903`).

Better for a person, and the rule that the lead decided: say it only where the photo is on screen. A file in the grid would need its own mark, which is another task.

Fix: leave `status()` as it was. In `ui/Main.qml`, make the part from `viewer.imageReady && viewer.imageTier === "preview"`. Put it before the message in the photo's status (`statusToast`, which must then also show for this part alone), and in the bar only in the Both view while `previewState` is empty. That repairs all readers at once. A UI test should cover the photo, the grid, and one refused shortcut.

## The places the lead named

1. **Status.** A RAW file without a preview, or one that fails, is not called a RAW preview: `imageReady` is false before the reason is set (`:1037`). So the comparisons with `failureStatus` and `changedStatus` in `ui/Main.qml` still hold, and `plainStatus` needs no change. While a photo loads, the status names the file that is opening. If a RAW file changes on disk and the new version can't be read, the old picture stays without the part; its notice says more. Inside the controller only the plain message is compared. I found no existing test with a RAW file that compares the status. Screen readers hear the text of the pill as before.
2. **The drive's question.** Right. The second starts once, later refusals don't start it again, and it is stopped when the question begins. A question that is still out keeps its turn, and there is never more than one. Without a place nothing is released by mistake. A newer folder can get less than a second of waiting, which does no harm.
3. **Colour profiles.** Right. The first try and five more, after 0.5, 1, 2, 4 and 8 s. An answer or a change of a monitor starts the count again. After the last try the line stays at "Not checked yet.", which is true.
4. **`IoScheduler::instance()`.** Right. The object holds a mutex, two maps and numbers, and no thread, file or process, so nothing is left undone at the end. Its destructor did nothing else. A static reference still points to it, so a leak checker counts it as reachable. The only sanitizer job in the workflows has leak checks off. No test makes a scheduler of its own. It merges without a conflict with `main` and with PR 153 (E1B).
5. **"First page: …".** Right for documents, and not said of animations. It also stands on page 1, where it is true.
6. **Faults H to N.** H can't show anything until B-3 is fixed, because its test is red without the fault too. The same holds for D in the first list. C still has its `format_fixtures` rows. I to N each break the assertion they name, by reading.

`nameAdobeRgb` now uses the remembered row. The row is set before the name can be used, it is reset for each block, and no row is put in front of it before the parser ends.

`scripts/ci/pr_guard.py` against the base: 0 errors.

## Unverified in this round

Everything that needs a build or a run, B-3 included, and how the status looks with a RAW file.

# Third round

- **Verdict:** APPROVED. Nothing blocking.
- **Reviewed:** `git diff d2f615892b6434ba77548c12db07d2c2f2c097b9 07f691a4e9c0ef6ba869a141d84db09a093d46e9`, by reading. I built and ran nothing of it.
- **B-3 is fixed.** The test steps back with `previous()` and waits for each name, so the cache can answer.
- **B-4 is fixed.** `src/app/viewer_controller.cpp` is again what it was at `ffee9629`. "RAW preview" comes from `ui/Main.qml` only.

## What I looked for

- **A stale binding:** none. `rawPreviewShown` reads properties that all have a signal, and both texts read it through `withRawPreview`. A step sets the new name and `imageReady=false` together, and the new tier is in place before the photo counts as ready. So neither a step from RAW to JPEG nor one between two RAW files leaves the old answer.
- **The wrong photo while another loads:** no. `imageReady` is false then, and in the Both view `previewState` is "loading". If the file fails or can't be read again, `imageReady` stays false too, so the error texts are as before.
- **The pill:** it shows for this part alone while the bars are awake, and it goes with them. Before this packet it stood there for every photo. The words of a renderer failure stand alone. Screen readers get no more changes of the text than with the old status.
- **Other windows:** if the photo has a window of its own and the main window shows the grid, nothing says it; the handoff names that. The reference window and the presentation don't say it either when they hold a RAW photo. They never did.
- **Settings, the reference notice, the grid:** they read `viewer.status`, which no longer has the part.
- **The test and the faults:** the steps of `aRawPhotoSaysThatItIsAPreview` fit the code: folders come first in the grid, Home always moves the preview to the cursor, and an invalid shortcut leaves its message in the status. H and O to R each break an assertion of it. No fixed sleep, and every wait has a deadline of more than 10 s.
- **Translations:** both strings are in the context `Main` with `en_XA` entries, and the old one is gone.
- `scripts/ci/pr_guard.py` against the base: 0 errors. No conflict with `main`.

## Not blocking

- **N-8. In the Both view the part takes room from the message.** The label in the bar has as little as 120 pixels below a window width of 880 (`ui/Main.qml`, `gridSummary`), and it is cut at its end. With "RAW preview · " in front, hardly anything of the message or of the selection is left there, above all with large text. Look at it in the pictures. If it is too tight, put the part in a label of its own that gives way after the message.

## Unverified in this round

Everything that needs a build or a run, and how the pill and the bar look with a RAW photo. I didn't check the handoff's advice for merging `statusToast` with PR 134 and 157.
