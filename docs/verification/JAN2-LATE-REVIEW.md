# Review of three small corrections: ratings during a look (C2B), nested settings files (SETTINGS-LIMIT), a remote session (D4)

By reading only. **None of the three heads has been compiled or run yet**, so each verdict holds once its rows under "Runs" have come out as listed.

| Part | Pull request | Reviewed | Before | Verdict |
| --- | --- | --- | --- | --- |
| A. MARKS-PORTIONS (C2B) | 204 | `7176763f..ea7c0551` (the test is `623a5916`) | `MARKS-PORTIONS-REVIEW-R4.md` on `claude/review-marks-portions-r4` | **APPROVED**, with the runs |
| B. SETTINGS-LIMIT | 212 | `7bff8576..8e4b97b1` | `SETTINGS-LIMIT-REVIEW.md` on `claude/review-small-jan3` | **APPROVED**, with the runs |
| C. D4 | 203 | `8cee33cc..e487d677` | `D4-REVIEW-REMOTE.md` on `claude/review-small-jan3` | **APPROVED**, with the runs |

Nothing blocking was found in any of them. No fixed sleep and no deadline under 10 s is added, and every changed file belongs to its packet.

## A. A rating that is written during a look

**Does the test reach its mark now?** By reading, yes. Before, it opened one photo and waited for a second one that the app would decode ahead. That never came: the app looks ahead only into the next folder (`scheduleLookahead()`), and not at the neighbour. Now the test opens both photos. Each is decoded after the watcher's first look (`baselineDeadlineMs`), so it is kept, and opening the second one leaves the first one in place. The wait for two decoded photos comes after the wait for the second photo itself.

**Does it prove what it says?** Yes.

- The rating is written inside the one look that the test has armed, after the names were read. That look is then marked as incomplete. Only complete looks that have the `.xmp` file are counted, and the test waits for two. The second one comes after the first has been dealt with.
- The smallest number of decoded photos is taken at each change, so a moment without them is seen as well.
- The rating has to arrive, whichever comes first: the app's own list of the folder or the report of the file. If the list isn't there yet, the reading that makes it finds the file.
- In the second row the report of the incomplete look is held back until the complete one is there. That doesn't depend on time.

| Fault | The look is told | The next look comes before it is told |
| --- | --- | --- |
| 25 | Red: the complete look counts as changed, and the decoded photos go | Red, for the same reason |
| 26 | Green: the report was dealt with before the complete look | Red: the report that waited counts for the complete look |

Both have to be red at "decoded photos were left". Red at an earlier wait proves nothing, as on `bbb209a1`.

**Fault 22 and `aMarkThatChangedJustBeforeTheReportDecides`.** The row needs no other fault. Round 3 expected the wrong thing, and the handoff's table is right now.

- The row says that "Delete rejected photos" reads the marks itself and doesn't wait for the second look. Fault 18 takes back exactly that, and was red at the comparison with `settled()` (`marks_portions_tests.cpp:358`).
- Fault 22 can't be red there. The second look belongs to a reading that starts 300 ms after the change, and the run with fault 22 was over after 0.19 s. The strict read has put the right mark into the grid by then.
- The second look itself is proven by `aReadingGoesOnAfterAChange` and `aChangeDoesntHoldUpTheFilter`, both seen red with fault 22.

**Not blocking**

1. The Windows run of `7176763f` broke off when the connection was lost, in the middle of `fs_watch`. It shows that the code for the third review compiles there, and that the rows before this test are green, among them `theWaitForTheNextLook`, `aFolderThatIsAwayIsLookedAtAgainSoon` and `aCompleteLookIsComparedWithTheLastOne`. Everything after that is still open: the other programs, the faults and `fs_watch_cost`. The handoff calls that run queued.
2. The points of round 4 that weren't blocking are unchanged.

## B. A settings file that is nested too deeply

**What does a person see and lose?** Nothing is lost in any of these cases: no byte of the file, of its last good copy or of a backup changes.

| When | Before this change | Now |
| --- | --- | --- |
| Start | "Settings could not be read; defaults are active.", after eight looks with pauses, at each place that reads settings | "Settings are invalid or from a newer version; defaults are active. Start Glancelot with --reset-settings to set a damaged file aside.", after one look. The way out is named |
| The layout and the monitor preferences | Their sentences for settings that can't be read | The same. They don't tell the two apart |
| A change of theme | It applies for this session: "Preferences could not be read; theme applies for this session." | It applies for this session: "Unsupported preferences; theme applies for this session." |
| Another change, or an export | Isn't saved | The same |
| An import of such a file | "Import file is nested too deeply to be used." | The same |
| An import of a good file while the app's own is such a file | "Could not save imported settings." | The same |
| A restore, a checkpoint | Refused as unsupported | The same. They have a reader of their own, which said so already |

**Can a file that is only busy or locked be called unsupported?** No. A file that can't be opened, or whose reading fails, returns "unreadable" before anything in it is looked at, and is looked at up to eight times as before. Half a file isn't valid, so it counts as damaged, also as before. "Unsupported" needs a whole file that Qt has accepted. A writer that holds the lock gives "busy", which comes earlier still.

No caller does more with "unsupported" than with "unreadable": nobody replaces the file, and only "busy" is tried again later.

**The new test** `theOwnFileIsReadOnce` counts the bytes that the process has read, on Linux and Windows. One look is about one file size, eight are eight, and the limit is two. What the count itself reads is a few hundred bytes of about 200 KB. Fault f is aimed at the changed line and makes it red at that count.

**Not blocking**

1. The description of the pull request still says that the app's own file "is treated like one that is too large". The handoff is corrected, the description isn't.
2. A file that is too large still has the old answer: eight looks, and a sentence without `--reset-settings`. That is as before this packet. The same word would do there, if somebody wants it.
3. The comment in `include/glancelot/settings_file.hpp` says "another schema" for "unsupported". Nesting belongs there too. That file is the lead's.
4. The branch fits `main` and `lead/integrate-27` without a conflict, but conflicts with `lead/integrate-28` in `CMakeLists.txt`.

## C. A remote desktop session

**Has every place the new state?**

| Place | With `Remote` |
| --- | --- |
| `MonitorLook::sentence()`, the only `switch` | Has its case, together with `Unsaid` |
| `matches()` | No, so the photo isn't converted and the summary says "Colours are shown in sRGB." |
| The capability page, main window and presentation (`capability_service.cpp:210`) | "Unsupported", like `Unsaid` |
| The capability page, each monitor (`:301`) | "Unknown" and no longer "unsupported". That is right: the monitor may have a profile |
| The display settings and the presentation | Only the sentence |
| QML | Knows no state, only the sentence |
| Translations | The sentence exists already, so nothing is new and nothing is left over |

**Is the sentence right?**

- **The session starts.** `Remote` is an answer, so it replaces what was known and takes the table away. The sentence says that the system doesn't tell the profile, and that photos are in sRGB. Both are true.
- **The session ends.** The next look gets the real answer, and the same kept table comes back.
- **Windows is silent.** During the session it isn't asked. If it says nothing at the first looks after the session, `Remote` stays, and its sentence is still true: the system doesn't tell. Before this change it said then that the monitor has no profile.
- **Glancelot starts in the session.** `Remote` is the first answer and goes the same way.

**The tests.** `aRemoteSessionShowsSrgb` asks for the state and the sentence, and is red with fault `r` at the wait for the state, because silence alone keeps the colours. The new row in `whatAMonitorDoesWithColours` checks the page, each monitor, the display settings and the presentation. No fault belongs to that row, but it would be red with the sentence or the support of "no profile".

**Not blocking**

1. The line "Code" in the handoff still names `dd058019` with "only documents follow". The code is at `e487d677`.
2. The branch conflicts with `lead/integrate-27` in `tests/render_reuse_tests.cpp`. `lead/integrate-28` has this head and a resolution already. That resolution isn't part of this review.

## Runs

The verdicts need these rows on **both systems**, none skipped.

| Part | Green | Red |
| --- | --- | --- |
| A, `623a5916` or `ea7c0551` | `fs_watch`, whole, with both rows of `aMarkDuringALookKeepsTheDecodedPhotos` | `fs_watch_fault_25`: both rows of that test at "decoded photos were left", and `aCompleteLookIsComparedWithTheLastOne` (something was written during a look). `fs_watch_fault_26`: only the row "the next look comes before it is told", at the same line |
| B, `8e4b97b1` | `settings_nesting` with `theOwnFileIsReadOnce`, `sl_control`, and the 15 other programs that the earlier review names | `sl_fault_f` in `theOwnFileIsReadOnce` at the count, with about eight times the size. `a1`, `a2`, `b1`, `b2`, `c`, `d`, `e` as in the earlier review |
| C, `e487d677` | `output_colour`, `d4_control_canvas`, `d4_control_capability` (it holds the new row). On Linux also `capability`, whole | `d4_fault_r` in `aRemoteSessionShowsSrgb` at the wait for the state |

Also open, and not changed by these three corrections:

- A, Windows: the rest of the run that broke off, as round 4 lists it.
- C, Linux: `d4_fault_q` red in `noAnswerChangesNothing`, as it was on `6acf690b`. Fault `r` has never been seen red yet: its first run brought no result. `d4-8cee33cc-app-faults` is as the earlier review asked: `output_colour_app`, `d4_control_app` and `d4_control_output` green; `f2`, `h2`, `f3` and `s` red, `s` at the count of decodes.
- C, Windows: what `D4-REVIEW-REMOTE.md` names for that system.

## Unverified

Whether the three heads compile, and every run above. For C also a real session over Remote Desktop, begun at the PC and begun remotely: check 7 of `docs/runbooks/monitor-colours.md`.
