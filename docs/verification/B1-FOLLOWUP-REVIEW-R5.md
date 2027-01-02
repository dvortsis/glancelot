# B1-FOLLOWUP review, round 5: APPROVED after the three tests were added

## Second confirmation, the Linux test fix: APPROVED

**Head:** `4c9789139b0781ad8fdf01eb15d3dc48f9f1ca63`. Scope: `git diff 93d140e6 4c978913`, one test and the handoff, no product code. Same reviewer.

The test `theChangedMessageTakesTheKeysFromADetachedGrid` came from this review and assumed a window size at which the message doesn't fit on Windows. On Linux it still fits there. The test now shrinks the window until the message no longer fits.

| Question | Result |
| --- | --- |
| Does it pass on Windows? | Yes, 10 of 10 runs, 6 to 7 s each |
| Does it still prove the rule? | Yes. Without `changedNotice` in the `keysHost` list it failed 2 of 2 runs, at the check that the grid gives up the keys |
| Can it pass with the message hidden? | No, by reading. The loop ends well only if the message is visible, and a hidden message can't take the keys that the next steps wait for |
| Can the window get absurdly small? | No. It stops at 480x160, where the message is still 56 pixels high with 38 for the text |

The size at which it stops here, measured with a print added to the test:

```text
normal, 3 of 3   window 480x320   message 216   text 288 of 198
started at 160   window 480x160   message  56   text 288 of  38   passes too
```

So Windows still tests the same size as before. If the text fits at every size, the test fails and prints the sizes.

**Not blocking:** these windows are smaller than the app allows (540x360). That was so before the fix.

**Not verified:** Linux. I read the lead's Docker result (3 of 3, then the whole program) but didn't repeat it, and the hosted CI run on this head was cancelled.

## First confirmation, the three tests: APPROVED

**Head:** `93d140e644738f51a69af2e64887ad830c54b4e3`. The first verdict, on `f0fa213a2918d0251bfe762aff73603a719d7afc`, was CHANGES REQUIRED for three missing tests. That review follows below, unchanged. Same reviewer; checked by reading, no new build.

| Checked | Result |
| --- | --- |
| The three tests, `f68512be..93d140e6` | The 69 added lines are identical to the ones below (compared by `diff`). The rest is the handoff and its evidence; no product code |
| Each fails without its protection | Part 9 of `fail-before.txt`: the same three edits as mine, and in each run only the matching test fails, at the check I saw fail |
| The merge of `main`, `f68512be7c6467ab9bfbef9f7b7657dc5cc3806e` | No decision by hand: `git show --cc` and `--remerge-diff` are both empty. Its parents are the reviewed head and `03906e63a3ed10be4b44ec7eb5c38afbd370fcf1`, which is on `main` |
| Overlap with `main` | Only root `CMakeLists.txt` was changed on both sides, in separate places. `main` brought nothing in `ui/` |

Not verified at this head:

- The hosted CI run was still queued, so the new tests haven't run on Linux yet. Test 1 skips there.
- `folder_grid` and `input_ui` last ran at `f0fa213`. The full gate runs them.

# First verdict: CHANGES REQUIRED (tests only)

For the lead and the implementer. Fresh reviewer (Claude Opus); implemented none of this and reviewed no earlier round.

- **PR:** [#59](https://github.com/dvortsis/glancelot/pull/59)
- **Reviewed:** `e59c4b14aa0f2e95e1452f7a55b87100de416411..f0fa213a2918d0251bfe762aff73603a719d7afc`, without `main`'s own content
- **PR head:** `f0fa213a2918d0251bfe762aff73603a719d7afc`
- **Merge of `main`:** `19ad1eb`, its conflict resolutions and `changedNotice` in `keysHost`

**The product code is right as far as I could test it.** Round 4's finding is closed, and I found no way for a command to take a file other than the one shown.

**What blocks is missing tests.** Three protections in this PR can be removed without any test that I ran failing. The brief names "a protection without a working test" as blocking. Tests for all three are below, and they pass on the head. No product change is needed. If only these tests are added, a check of that diff is enough.

## Must fix: three protections without a test

Each was removed on its own, and the stand-alone tests of `b1_followup_opened_ui` stayed green (56 passed each time; the four tables weren't run with it; by reading, none of their 29 ways uses another spelling, right-clicks a ticked file, or goes from a detached grid to the message). The other suites in the table ran with several changes at once.

| Protection | Without it | Other suites that stayed green |
| --- | --- | --- |
| 1. `pathKey()` in `awaitsPhoto()`, `ui/PhotoGrid.qml:116` | A photo opened as `Q3.PNG` while the disk says `q3.png`: the grid's cursor is on it, but every command there takes nothing until the user moves or clicks | `perf_enum_ui`, `b1_followup_ui`, `b1_followup_targets_ui` |
| 2. The cursor move in `chooseForMenu()`, `ui/PhotoGrid.qml:160` | `p1` and `p4` ticked, right-click on `p1`: the cursor and the preview stay on `p4`, so a command for one item takes `p4` | the same three |
| 3. `changedNotice` in the `keysHost` list, `ui/Main.qml:150` | See below: cut takes `notes.txt` and `p2.png`, although the keys are on `p2.png`'s message | `failed_open_ui`, `b1_followup_targets_ui` |

**How a user reaches 3.** All of these together, so it is rare:

1. The grid is in its own window, with two files ticked.
2. The open photo has changed on disk and can't be read, so the message shows.
3. The message doesn't fit, for example at 200% text in a small window. Only then can it take the keys.
4. The user presses Tab into the message, goes to the grid's window and comes back.

The three tests, for `tests/b1_followup_opened_ui_tests.cpp`. Ten runs on the head all passed (about 10 s for the three). Each fails when its protection is removed:

```text
1  aPhotoOpenedInAnotherSpellingIsTaken             taken: 0 files, expected q3.png
2  aRightClickOnAnotherTickedFileShowsIt            cursor: p4.png, expected p1.png
3  theChangedMessageTakesTheKeysFromADetachedGrid   the grid keeps the commands
```

```cpp
    // Windows paths ignore case, and the preview keeps the spelling that the photo was opened with.
    void aPhotoOpenedInAnotherSpellingIsTaken() {
#ifndef Q_OS_WIN
        QSKIP("Here another spelling is another file.");
#endif
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        h.viewer.open(files.path("b/q3.png").toUpper());
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && h.viewer.imageReady() && cursor(h) == "q3.png", kWait);
        focusPane(h, "grid");
        if (QTest::currentTestFailed()) return;
        QCOMPARE(shown(h), QString("Q3.PNG"));
        QCOMPARE(taken(h), QStringList{"q3.png"});
    }
    // A right-click on a ticked file that isn't under the cursor: the ticks stay, and the cursor and the preview go to the file pressed.
    void aRightClickOnAnotherTickedFileShowsIt() {
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        focusPane(h, "grid");
        click(h, h.fileGrid.rowOf(files.path("a/p1.png")));
        click(h, h.fileGrid.rowOf(files.path("a/p4.png")), Qt::ControlModifier);
        if (QTest::currentTestFailed()) return;
        QTRY_VERIFY_WITH_TIMEOUT(settled(h) && shown(h) == "p4.png", kWait);
        press(h, h.fileGrid.rowOf(files.path("a/p1.png")), Qt::RightButton);
        closeMenu(h);
        if (QTest::currentTestFailed()) return;
        QCOMPARE(cursor(h), QString("p1.png"));
        QTRY_COMPARE_WITH_TIMEOUT(shown(h), QString("p1.png"), kWait);
        QCOMPARE(taken(h), (QStringList{"p1.png", "p4.png"}));
    }
    // The grid is detached and has two files ticked. Keys that go to the "changed on disk" message in the main window belong to the photo.
    void theChangedMessageTakesTheKeysFromADetachedGrid() {
        TwoFolders files;
        Harness h;
        QVERIFY(h.window);
        h.monitor.setControllerWindow(h.window);
        startBoth(h, files.path("a/p2.png"));
        if (QTest::currentTestFailed()) return;
        { QFile photo(files.path("a/p2.png")); QVERIFY(photo.open(QIODevice::WriteOnly | QIODevice::Truncate)); photo.write("not a photo any more"); }
        QQuickItem *notice = named(h.window, "changedPhotoNotice"), *scroller = named(h.window, "changedPhotoScroller"), *grid = named(h.window, "photoGrid");
        QVERIFY(notice && scroller && grid);
        QTRY_VERIFY_WITH_TIMEOUT(notice->isVisible(), 20000);
        QVERIFY(h.monitor.detachPane("grid", h.viewer.displayManager()->displays().first().id));
        QTRY_VERIFY_WITH_TIMEOUT(grid->window() && grid->window() != h.window, kWait);
        h.viewer.setTextScale(2);
        h.window->resize(480, 320); // the text no longer fits, so Tab reaches the message
        QTRY_VERIFY_WITH_TIMEOUT(notice->isVisible() && notice->property("overflows").toBool(), kWait);
        const auto tabToTheMessage = [&] { // again if the new window becomes active only now
            if (QGuiApplication::focusWindow() != h.window) { h.window->requestActivate(); return false; }
            if (!scroller->hasActiveFocus()) { focusCanvas(h); QTest::keyClick(h.window, Qt::Key_Tab); }
            return scroller->hasActiveFocus();
        };
        QTRY_VERIFY_WITH_TIMEOUT(tabToTheMessage(), kWait);
        grid->window()->requestActivate();
        QVERIFY(QMetaObject::invokeMethod(grid, "focusGrid"));
        QTRY_VERIFY_WITH_TIMEOUT(QGuiApplication::focusWindow() == grid->window() && flag(h, "gridScope"), kWait);
        QVERIFY(QMetaObject::invokeMethod(grid, "select", Q_ARG(QVariant, h.fileGrid.rowOf(files.path("a/notes.txt"))), Q_ARG(QVariant, int(DirectoryEntryModel::Replace))));
        QVERIFY(QMetaObject::invokeMethod(grid, "select", Q_ARG(QVariant, h.fileGrid.rowOf(files.path("a/p2.png"))), Q_ARG(QVariant, int(DirectoryEntryModel::Toggle))));
        QCOMPARE(taken(h), (QStringList{"notes.txt", "p2.png"}));
        h.window->requestActivate(); // the message still has the focus of the main window
        QTRY_VERIFY_WITH_TIMEOUT(QGuiApplication::focusWindow() == h.window && scroller->hasActiveFocus() && !flag(h, "gridScope"), kWait);
        QCOMPARE(taken(h), QStringList{"p2.png"});
    }
```

## 1. Round 4's finding: closed

The listing was held after the folder's own row. Real keys and commands: Ctrl+X, copy, Ctrl+C, F2, Delete (never confirmed), export's targets, Shift+F10, Enter. The result was the same for tab switch, closing a tab, drop, open and tree:

```text
grid focused, photo not listed   cut=- copy=- path=<photo> rename=- delete=- export=<photo> menu=-   Enter: nothing
grid focused, listed             all take the photo
preview focused, both            all take the photo
```

- **Every moment:** 50 rounds with rows released one by one, both panes. 43,190 looks, 3,934 with nothing taken, **0 differences** between shown and taken.
- **Grid in its own window:** nothing while held, the photo once listed.
- **Ways around the rule:** none found by reading. All go through `deletionTargets()` or `targetPath()`. The grid has no drag. Copying the path and export fall back to the photo in the preview, as the handoff says.

## 2. Does the rule get in the way? Hardly

A file chosen by click or by keys (a photo, a text file, a folder), then 16 situations such as slow listings, sort, refresh, rename and delete from outside, and setting and undoing a filter: 96 cases. 88 passed, 6 didn't apply. Two failed only because my check compared letter case: after a rename that changes only case, the same file's old name shows for a moment.

A command took nothing only:

- up to 6 ms after a rename in the app, and for one look after a rename outside;
- for about 200 ms while the filter really hid the file.

A click on the item already selected takes it again. Paths with upper case, backslashes, dots, a file URL or a junction work.

**Not blocking:** a photo opened by its 8.3 short name (`ALONGP~1.PNG`). The preview shows it, but the grid takes nothing until the user clicks or moves. With the preview focused, commands work.

## 3. The merge

**Right, by reading the remerge diff.** PR 55's block is whole, the `focusRegion` line has both sides, and nothing of PR 55 or PR 71 is missing. One unrelated test row (`Space` to `Ctrl+Space`) also changed inside the merge.

| Case | Result |
| --- | --- |
| PR 55: a photo that can't be opened | Its name shows. Not listed yet: the grid takes nothing. Listed: both panes take it |
| PR 55: the photo behind the cursor is reloaded by itself | No `photoOpened`; the chosen file stayed shown and taken for 12 s |
| PR 71: press while rows arrive, left and right button | The photo pressed is shown and taken |
| `changedNotice` in `keysHost` | Works and matters: must fix 3 |

## 4. `failed_open_ui`: justified

With the old call on the model, `theChangedMessageBelongsToItsPhoto` fails: the state is `""` instead of `"folder"`, because the preview now follows only a move by the user. In `ui/`, only the grid calls `fileGrid.select`, so no user action goes past it. What the test expects is unchanged.

## 5. The folder guard: refuses

With a photo opened outside the root, the helper stopped before the cut and failed the test with `Refused, outside the test folder`. The list of cut files stayed empty and the photo was still there. The author's test covers `holds()`, not the refusal. By reading, an `allows()` that always says yes would go unnoticed.

## 6. Mutations

Eleven, against the 22 stand-alone tests (56 passed unchanged). The `focusRegion` row ran only against `failed_open_ui` and `b1_followup_targets_ui`, together with the `keysHost` row.

| Change | Result |
| --- | --- |
| No look for the photo after a listing | caught, 3 failures |
| Arriving rows don't look for the photo | caught, 1 |
| The entered folder is never forgotten | caught, 2 |
| A click doesn't count as choosing | caught, 6 |
| Export takes the cursor's item | caught, 8 |
| A photo that opens by itself is always shown | caught, 3 |
| Paths compared as text | **survives**, must fix 1 |
| Right-click leaves the cursor | **survives**, must fix 2 |
| `changedNotice` not in `keysHost` | **survives**, must fix 3 |
| `changedNotice` not in `focusRegion`, `ui/Main.qml:153` | **survives**; not blocking |
| The user's scrolling doesn't cancel "bring the photo into view", `ui/PhotoGrid.qml:210` | **survives**; not blocking, moves only the view |

For `focusRegion`: my own probe put the focus on the message straight from the folder tree. Without the line, a command then took nothing. It doesn't block: the clause is PR 55's own and already on `main`, the merge only kept it, and I set the focus by a call, not by keys.

## 7. Budget suites

Under the gate lock, performance cores, first try:

```text
input_ui      35 passed, 0 failed, 1 skipped    90 s (limit 240)
folder_grid   74 passed, 0 failed, 4 skipped   224 s (limit 400)
```

## Not blocking

- **The guard's refusal has no test** (section 5). It protects the tests, not the product, and it works.
- **Enter with no item under the cursor** says nothing, where other commands say "Select a file first." (`ui/PhotoGrid.qml:332`, by reading).
- **While a folder is opening,** the preview names nothing, and the grid takes the item the user chose there. The handoff says so.

## Other checks

- Hosted CI on the head: all jobs passed, `viewer` and `linux-viewer` included.
- `pr_guard.py`: 0 errors, a notice about 2,818 changed lines.
- No unmarked fixed sleeps in the PR's new tests; the two `sleep_for` are marked `sleep-ok`.
- `git merge-tree` with `main` at `ae63f0558cf7a29762f4fbb64b61e964b8cfbe45`: clean. `main` has code that the head lacks.
- My probes worked only in their own folder below the temporary folder, with the guard before each action. No delete was confirmed.
- Setup: Windows 11, MSVC 2022, Qt 6.8.3, offscreen, software renderer.

## Unverified

- The four tables, `stack_confirm_ui`, `pathbar_ui`, `tabs_recovery`, `viewer_acceptance` and `fs_watch_ui` weren't run here; hosted CI ran the full suite.
- "Show in folder" was only read, because running it opens a window.
- Linux: hosted CI only. The three new tests never ran there; test 1 skips there.
- A real network drive, window manager or second monitor.
