# DIAG-OPEN-FOLDER review: PR 96

**Verdict: APPROVED** at `04d55d9b1c5d632ba62768c5bc31d0d430793084`. Nothing blocks this PR. The conflict note for PR 95 in the handoff is incomplete: whoever lands second must also do the two steps under N-1.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of this packet.
- **Reviewed:** `git diff origin/main...2911a46a` (merge base `98fa2dcc`), then `git diff 2911a46a 04d55d9b`. The second changes only the handoff and removes three lines and one comment in the test. Shipped source and QML are the same as in `036e6c63`; since then only the include line in `CMakeLists.txt` moved.
- **Environment:** Windows 11, MSVC 2022, Qt 6.8.3, Release, offscreen with the software renderer, in a build slot. The probes and changes below ran at `2911a46a`, the packet's own test at both heads.
- **Skills:** `design-review` and `application-interface-design`.

## Findings

### Important, for the merge with PR 95 (not a defect in this PR)

- **N-1: the handoff's proposal for the footer is right but not enough.** I merged `725de430` into `2911a46a` and resolved it as proposed. Git reports three conflict blocks, all in the footer, and the merged sheet works. Two things are missing from the proposal:
  1. `everyLabelIsTheRegistrysOwn` in `tests/shortcuts_help_tests.cpp` (PR 95) expects 37 rows. With the new "Help" card there are 39, so the test fails until the number changes.
  2. The proposal leaves the name of the "Done" button open. It should be PR 95's `doneButton`, with `shortcutSheetDone` changed in this packet's test. PR 95's layout test looks the button up with `if (auto* button = ...)`, so under another name it would skip the check that "Done" stays inside the sheet, without failing.

  `defaultKeys` of the two new entries can go together with `label`.

### Polish

- **N-2: a very long path pushes "Done" out of the smallest window at 200 % text.** At 540x360 the default Windows folder (73 characters) fits. With a 133-character path the dialog takes the full height and "Done" ends 12 px below the window, or 25 px with large targets. Close, Escape and the full path stay visible. Fix: put the message and path in a scroll area that takes the remaining height.
- **N-3: an unreachable network folder counts as "Nothing has been recorded".** Windows reports a missing share or drive with the same error class as a missing folder. This needs `GLANCELOT_CONFIG_DIR` on a share that has gone offline. Fix: say so only when the parent folder can be read, otherwise use the failure message.
- **N-4: a late result while Help is already open leaves the focus in the hidden search field.** `onOpened` doesn't run again. Escape still closes the sheet. It needs a slow folder and F1 in between. Fix: move the focus in `showFolderMessage` when the sheet is already open.
- **N-5: Help lists the command but can't run it**, as for every other row of the sheet, and shows "unbound" for its key. The command runs from Settings, Controls, and from a shortcut that the user assigns there. No menu has an entry for it, nor for the shortcut sheet itself. That meets the acceptance text; the PR description's "in Help" could be read as more.

- **N-6: the dialog has no name for a screen reader.** The accessible dialog reports an empty name. That comes from the shared `ui/UiDialog.qml`, which sets none, so it isn't from this PR and probably concerns every dialog. Fix there, with the title as the name.

### For the lead

- **N-7: files outside the queue row's grant.** The row grants the command block, the Help component and one test file. The PR also changes `CMakeLists.txt` (one include line, lead-owned), adds a cmake file, `src/app/diagnostics_folder.{hpp,cpp}`, a getter in `src/app/diagnostics.{hpp,cpp}`, a paragraph in `docs/DIAGNOSTICS.md` and four texts in the translations file. The handoff lists all of them and each is needed. I see no reason to refuse them.

## What I checked

| Question | Result |
| --- | --- |
| What is opened | Only the folder of the app's own diagnostics session. QML can start the command but can't pass a path |
| How | The existing `PlatformIntegration::revealInFileManager()`: the file manager gets the path as one argument, without a shell. On Linux that is `xdg-open`, if installed |
| Unusual paths | With a fake opener, a folder with spaces, punctuation, `%TEMP%` and non-ASCII letters reaches the opener unchanged. No session, a missing folder and a folder without files say that nothing is recorded. Something that can't be listed gives the failure message with the path. A folder removed between looking and opening fails too, because the opener checks that it exists (read, not run). Write access doesn't matter, because the command only lists the folder (read, not run) |
| Window thread | Looking and opening run on a worker. The result is dropped if the service is gone. A second call while one runs is ignored |
| Privacy | The command only lists the folder and opens it. It creates, changes and sends nothing. The texts agree with `docs/DIAGNOSTICS.md`, which says what the files hold |
| Docker | The runtime image installs no `xdg-utils` and sets `GLANCELOT_CONFIG_DIR=/config`, so the user gets the message with `/config/diagnostics`, as documented |
| Routing | Own block in the registry, global scope. Handled in the component's own `Connections`; `ui/Main.qml` is untouched. The order of the handlers doesn't matter here, because the result always arrives later |
| Keyboard and focus | From the command list, "Done" gets the focus with a visible ring; Enter or Escape closes. Afterwards the photo has the focus again |
| Screen reader | The message is an alert with its text as name, the path is focusable and read as text, "Done" is a button. Roles and names only, no real screen reader |
| Sizes | 24 layouts: 1180x780 and 540x360, 100 and 200 % text, normal and large targets, three path lengths. Only the two cases in N-2 leave the window |
| Tests | Every UI case replaces the opener and the folder before the command runs, and the session case replaces the opener before it opens. No file manager opened. No fixed sleeps, deadlines of 10 s |
| Translations | The four `qsTr` texts of the sheet are the four new entries. Compared by hand, because `lupdate` isn't in the local Qt |
| Merge with `main` (`6bdc9807`) | No conflict |

## Runs

The packet's test at the reviewed head:

```
1/1 Test #72: diagnostics_folder_ui ............   Passed   16.22 sec
100% tests passed out of 1
```

At `2911a46a`: `Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 26666ms`.

`python scripts/ci/pr_guard.py --base origin/main --head-ref claude/diag-open-folder`: `pr_guard: code=True, 0 error(s)`.

My own changes, one at a time, restored afterwards. Each made the named case fail:

| Change | Failure |
| --- | --- |
| Focus on the search field instead of "Done" | `theMessageIsModalAndHelpComesBack`: `'done->hasActiveFocus()' returned FALSE` |
| Command not handled | `theCommandListFindsAndRunsIt`: `'b.message().startsWith(nothing)' returned FALSE` |
| Help entry missing | `helpListsIt`: actual 0, expected 1 |
| Message at the full size of the sheet | `theMessageIsModalAndHelpComesBack`: `height < 300` returned FALSE |
| Sheet left out of `modalOpen` | `theMessageIsModalAndHelpComesBack`: `'flag(b.h, "modalOpen")' returned FALSE` |
| Folder taken from the decoder's variable | `theFolderIsTheOneOfTheAppsSession`: `opened.count()` 0, expected 1 |

The fifth change failed at `modalOpen`, after the arrow-key check had passed. That confirms the author's reason for removing the key check in `04d55d9b`.

Merged with PR 95, with the "Done" button named `doneButton` in both tests:

```
diagnostics_folder_ui, 4 cases of the packet and 1 probe: Totals: 7 passed, 0 failed
FAIL!  : ShortcutsHelpTests::everyLabelIsTheRegistrysOwn() Compared values are not the same
   Actual   (rows.size()): 39
   Expected (37)         : 37
Totals: 10 passed, 1 failed, 0 skipped, 0 blacklisted, 3617ms
```

## Not verified

- A real file manager, on either system, and so how it treats unusual paths. The function that starts it is shared and not changed here.
- A reachable network (UNC) folder. Only a share that doesn't exist was run.
- A run on Linux or in Docker by me. The hosted run on `04d55d9b` had not finished when I wrote this. On `2911a46a` `linux-viewer` passed and the Windows job was replaced by the new push. On `036e6c63` the Windows job passed, and `linux-viewer` failed only in `failed_open_ui` (81 of 82 passed), whose failing case opens large photos and doesn't touch this code.
- A real screen and a real screen reader.
- The full suite and the gate.
