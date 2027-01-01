# D2 review: capability model and its surfaces (PR 158)

- **Verdict:** CHANGES REQUIRED. Two small fixes, B-1 and B-2.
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
