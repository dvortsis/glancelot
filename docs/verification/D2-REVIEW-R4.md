# D2 review, fourth round: the keyboard on the supported formats page (PR 158)

- **Verdict:** CHANGES REQUIRED. Two points, B-1 and B-2. The two product changes of this round do what they should; the notes name small gaps.
- **Reviewer:** a fresh subagent of the lead. I wrote none of D2 and hadn't reviewed it before.
- **Reviewed:** `git diff 07f691a4 1f1cd6a0`, with the page and the code around it as a whole. The head is `769af827`; it adds only the handoff. Rounds one to three are in `D2-REVIEW.md` on `claude/review-d2`.
- **Method:** by reading. I built and ran nothing. I read two logs at `1f1cd6a0`: the UI run (24 passed, 1 failed) and the diagnosis run of the failed test.

## Blocking

### B-1. `aRawPhotoSaysThatItIsAPreview` is still red, because its wait ends one step too early

`tests/capability_ui_tests.cpp:347` and `:354-356`: after Home in the Both view, `previewState` stays "" for 15 seconds instead of "folder". It is the same failure as in the first run.

The cause in the handoff points the right way, but it isn't complete. The test waits for the listing, the cursor's row and the keyboard focus. The author's diagnosis run (`d2-1f1cd6a0-diag.log`) shows that `placeCursor` of `photoGrid` is still true at that moment: the grid hasn't finished placing its own cursor. Home goes to the folder, and the preview says "folder". Then the placement runs and puts the cursor back on the photo. A second Home, pressed later, works, and the rest of the test passes in that run.

Fix: `settled` in this test also waits until `placeCursor` is false, as `settled` in `tests/b1_followup_opened_ui_tests.cpp` does. Put the complete cause under "Red tests" in the handoff.

### B-2. "TGA: Yes" is also said of TGA files that the program refuses

`src/app/capability_service.cpp:159-163`: every listed format with a reader gets a plain Yes, and the summary says "Opens … TGA …". The program reads only uncompressed TGA files in colour, with the footer of version 2. It refuses compressed, grey and colour-mapped ones (`tgaHasAlpha` in `src/worker/picture_reader.hpp`, `FormatTests::testTgaRefused`, `docs/SUPPORTED-CAPABILITIES.md`).

A person reads Yes, opens a compressed TGA file, and is told that it can't be read. The page exists to prevent exactly that, and WBMP already gets "Partly" for less.

Fix: make `decoder.tga.still` Partial with a reason such as "Only uncompressed colour files of version 2.", with its `en_XA` entry and one line in the test of the decoder's answer. TGA then leaves the sentence "Opens …", which is right.

TIFF also has kinds that are refused, such as JPEG inside a TIFF file. I don't block on that, because the usual kinds of TIFF all open. Of TGA, only one kind does. A reason at TIFF would still be good.

## When D2 joins batches 21 and 22

Checked with `git merge-tree` against `e0dbce14` and `8370a04f`.

### J-1. The question about a taken shortcut can lose its buttons

This doesn't block D2 on its own base. It must be fixed in the joined head before that head is gated.

`ui/SettingsDialog.qml` merges without a conflict, but the two sides want different things from `revealItem`. Since batch 21, `tellBinding` passes it the whole row of a command, and what is new stands at the **end** of that row: the message, or the question with "Keep it as it is" and "Take it over". With D2, a row that is higher than the page shows its **beginning**.

By my estimate the command list is about 135 pixels high at 540x360 and 200 percent, and a row with the question about 175. The person then sees the command and the question, but not the buttons, although one of them has the focus. A long refusal can be cut off in the same way.

Smallest fix: `tellBinding` reveals the message itself, not the row, and an `Answer` button reveals itself when it gets the focus. Add a check at 540x360 and 200 percent; the tests of batch 21 for this use a large window only.

### The rest

- **Decoder protocol 4:** no contradiction. The probe, the worker and D2's tests all use `kDecodeProtocolVersion`, so they follow. The handoff's line "The protocol version of the decoder stays" is then only about D2's own part.
- **`ui/Main.qml`, `visible` of `statusToast`** (conflict with batch 22 only): keep `!stepsAside && (…)` of the batch, and replace `viewer.status.length > 0` in it by `(viewer.status.length > 0 || app.rawPreviewShown)`.
- **`src/app/viewer_context.hpp`:** keep the lines of both sides.
- **`translations/glancelot_en_XA.ts`:** generate it again.
- **The search in Settings:** the new rows of the batches and D2's line are in different places of `sectionMatches`. No contradiction.

## What I judged

1. **Keyboard.**
   - **One tab stop:** right. The focus moves first and then makes the line current, so the line that was left can stop being a stop. The warnings of the first run are gone from the log.
   - **Tab and Shift+Tab** go from group to group and come back to the line left last.
   - **Up and Down** move by one line. A line higher than the page shows its beginning, and Down scrolls through it by 70 percent of the page, so no text is skipped on the way down. On the way up it can be (N-5). They stop at the ends of a group.
   - **Mouse:** a click gives a line no focus, so nothing jumps.
   - **Home, End and the Page keys** do nothing (N-2).
2. **`revealItem` for others.** The same as before for everything that fits. Only an item higher than the page less 8 pixels behaves differently: a refusal under a layout preset, a command row, a failure on the About page. Its beginning is better there, on D2's own base. For the batches see J-1.
3. **Screen reader.** Each line is one static text with its name, answer and reason, and its parts are ignored, so nothing is read twice. The order is heading, sentence, lines. A tall line is read as a whole, whatever part is in sight. Not heard with a real one.
4. **True words.** I compared twelve lines with the code and the documented limits.
   - Right: Camera RAW, animated PNG, animated GIF and WebP, TIFF with several pages, PNG and TIFF with 16 bits, HDR, colours matched to the monitor, colour profiles in photos, WBMP, read-only drive, "Folder found".
   - Wrong: TGA (B-2).
5. **Tests.** No fixed wait and no short deadline. In `theKeyboardReachesEveryLine` the beginning, the end and the single tab stop are three separate checks, and the faults S, T and U each break one of them, by reading.
6. **Design skills.** I read `application-interface-design` and `design-review`. Operation and words are judged above from the source. How the page looks stays unverified, because there are no pictures yet.

## Not blocking

- **N-1. With the keys alone, the first heading doesn't come back.** Once a person has gone down, Up to the first line of "Photo formats" puts that line at the top. The heading and the sentence "Opens …" stay above it, out of sight. Fix: when the first line of a group gets the focus, reveal the group first and then the line.
- **N-2. Home, End, Page Up and Page Down do nothing.** The other pages of Settings don't have them either. In a group with this many lines, Home and End for its first and last line would help.
- **N-3. Coming back to the window scrolls a tall line to its beginning.** The line gets the focus again, and `revealItem` runs. A person who was in the middle of it has to scroll again. It only happens with lines higher than the page.
- **N-4. The test doesn't say that it met a tall line.** If a later change makes all lines fit, the checks for tall lines pass without checking anything. Add one check at 200 percent that at least one line was higher than the page. Shift+Tab isn't pressed anywhere in it.
- **N-5. Going up, the end of a tall line is passed over.** Up into such a line shows its beginning, and the next Up leaves it. Its lower part was never in sight; Down still shows it. Fix: when Up enters a tall line, show its end. The test works this out in `step(Qt::Key_Up)`, but nobody looks at the answer.

## Unverified

- The main run, the faults and the pictures at `1f1cd6a0`: their logs are still empty. The verdict can't become APPROVED before they are green.
- Everything on Windows, where the lines of this packet haven't been compiled.
- The heights in J-1 are worked out from the theme's sizes, not measured.
- N-3 follows from how Qt gives the focus back to a window. I haven't seen it.
