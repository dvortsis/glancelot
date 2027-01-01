# B8A: review of both parts (PR 164 and PR 165)

| Part | Head | Base | Verdict |
|---|---|---|---|
| 1. Files open in the running window (PR 164) | `4ab3efdfa8e28a183e058832868e93d26a83ccbe` (code `5a9a04f43e917bcf1f7c61206fbc307c424694d7`) | `a38fd11a52b24b78d94f6531a0075d61f3372e5c` | **CHANGES REQUIRED** (B1, B2, B3, B5, B6) |
| 2. The entry in the file manager (PR 165) | `0451b92857169c590e9d066c34021b3951686dee` (code `28eae66b82c1b0c00916e71f5455ac47bd181044`) | the head of part 1 | **CHANGES REQUIRED** (B4) |

Fresh reviewer, who worked on no part of the packet. By reading only: nothing was compiled, run or registered. Contract: the row B8A, UX-08, SYS-04 and the criteria of F-032. Line numbers are those of `0451b928`; they are the same in both heads for the files of part 1. Part 2 has one blocking point of its own, but sits on part 1 and can't land before it.

The boundary between the processes, the registry code and the lifetime of the threads are sound (see "Checked"). The blocking points in part 1 are about which arrivals count as opened (B1, B2), a late answer (B6) and tests (B3, B5). Each has a small fix.

## Blocking

### B1 (part 1). With "Open photos in a new window" on, the first photo can stay unopened

`src/app/instance_router.cpp` 103-111 and 82-84, `app/main.cpp` `beginViewing`.

With the switch on, a new process still hands its files to any window that says "starting". Nothing checks that the two were opened together.

1. The switch is on. The person opens `a.png`. Its process starts.
2. Later than 700 ms, but before that window's interface is there, the person opens `b.png`.
3. `b`'s process reads "starting" and hands over. `receive()` rightly counts it as another opening.
4. `follow()` returns `b`. `beginViewing` opens `handed` instead of `intent.files`.

Result: one window with `b.png`. `a.png` was never shown, and the person asked for two windows. A cold start takes long enough for this. The same happens with a window that is starting without a file: a photo takes it over instead of getting its own.

`withTheSettingOnlyFilesOfTheSameMomentShareAWindow` can't see it: its `togetherMs` is -1, so everything belongs together.

Fix: with the switch on, a starting window takes only what belongs to its own opening and closes the line for everything else, so that the sender opens its own window. Add a row with two openings, and one with a window that starts without files.

### B2 (part 1). Files of one opening are answered "taken" and dropped, also when the arrow keys can't reach them

`src/app/instance_router.cpp` 184-190.

Every arrival within 700 ms of the last one (for up to 5 s) gets `t`, and its paths are thrown away. That is right for neighbours in one folder. It isn't for these:

- Several photos from different folders, selected in search results or a library in Explorer, and opened with Enter. One is shown. The others are in other folders, and their processes have ended. Without B8A each of them opened.
- Two photos from different folders opened one after the other, where the first process starts slowly and the second quickly. The time is measured at the arrival, so the two can come within 700 ms. The second photo, the one that the person wants, is dropped.

Two such photos of one folder behave the same. I accept that: nothing can tell them from a selection, and the arrow keys reach the other one.

The header says "In doubt a photo opens twice, never not at all" (`instance_router.hpp` 7).

Fix: answer "taken" and drop only where the folder is that of the photo that the opening shows. Leave the others to their sender, which then opens its own window. (Counting them as a new opening isn't enough: each would replace the one before in the same tab, and `take()` returns only the newest.) If the lead decides that "the first one is shown" also holds across folders, this is no longer blocking; then the header, the handoff and the description of the switch have to say so.

### B3 (part 1). `anOptionMeansAWindowOfItsOwn` depends on a photo being decoded in 100 ms

`tests/single_instance_tests.cpp` 637-650.

`ended()` needs exit code 0. With `--quit-after` the app ends with `viewer.loading() ? 3 : 0`. Two of the three runs open a photo and quit after 100 ms, in which the decoder process has to start, read and answer. The third can resume the photo of the first. On a slow machine the test fails with exit code 3, which has nothing to do with the router. The other tests that start the app with a photo give it 2.5 to 8 s.

Fix: accept 0 and 3 here, because only `arrivals == 0` matters, or wait for the end of the process alone.

### B4 (part 2). On Linux the switch can make Glancelot the default, and nothing says so

`src/app/shell_associations.cpp` 254-265, `ui/FileOpeningSettings.qml` (description of `offerInFileManager`).

The MIME applications specification says what happens for a type with no entry under `[Default Applications]` in any `mimeapps.list`: the system takes the most preferred application associated with the type. Its algorithm for that order visits `$XDG_DATA_HOME` before the folders of the system, so this entry comes first. So for each such type (often the RAW types, and every type on a system without a list of defaults) a double-click can open Glancelot after the switch, where another app opened before. The lead's decision is that no default ever changes silently. The handoff names this as unverified, but the switch doesn't tell the person. The Windows text makes the promise, and the Linux text just leaves it out.

A `.desktop` file has no key against it. Ways around it:

- The smallest: say it in the description, for example "For a type without a default app, your system may then use Glancelot."
- Ask for the default of each type before and after, and name the types that changed.
- Leave out the types that have no chosen default. Then the person can't get them from the list, either.
- Writing defaults for other apps into the person's `mimeapps.list` isn't advisable: that file is theirs.

The first is enough for approval.

### B5 (part 1). Four fixed waits in `tests/single_instance_tests.cpp` without the reason that the rule asks for

Lines 420, 565, 587 and 673 wait until a clock has passed 2, 30, 30 and 1500 ms. Wrapped in `qWaitFor` they are still fixed waits, and `guard` doesn't see them. AGENTS.md makes that a blocking finding unless the line ends with `// sleep-ok: <reason>`. The reasons are good (the clock of file times, the end of an opening), so the marks are enough. For the file times, giving the entries times of their own would need no wait at all.

### B6 (part 1). A late answer about a folder can undo what the person did since

`src/app/open_requests.cpp` 55-68.

A path that isn't called like a photo waits for the answer whether it is a folder, for up to 1 s. Until then nothing is opened, and the person can go on in the window. Then `answered()` or the end of `m_patience` opens the path, without looking whether the person has moved meanwhile. "Still what the person asked for last" in the comment is only true if no key was pressed. AGENTS.md: a stale result can't replace a newer selection. It needs a slow drive and a quick person, so it is small, but the rule has no exception.

Fix: remember `m_viewer.filePath()` and the folder (or the controller's count of moves) at the start, and drop the answer if they have changed. A test needs a seam that holds the answer back.

## Not blocking

**Part 1**

- **N1. One selection can make two windows while the running one is busy.** Each sender has 300 ms, and its answer comes from the interface's thread, which is opening the first photo and may be leaving the grid. The late ones gather in a second window. Arrivals that are dropped anyway (same opening, same folder) could be answered on the listening thread.
- **N2. `realWindows` and the 10 s.** The three apps use the real times: 300 ms for the lock and the first byte, and 10 s for a start. If the first start takes longer, a second window is right, and `running() == 1` fails after 60 s whatever the test waits. `theAppHandsOverAndEnds` has the same 300 ms. With several tests at a time (PR 140) this becomes more likely. Give `single_instance` the `ALONE` label once PR 140 is in, or let a test give the app longer times.
- **N3. A name that isn't valid text.** A Windows file name with half a surrogate pair changes on its way through JSON. The other window then reports a file that isn't there, and the sender has ended. Compare `pathsIn(messageFor(paths))` with the paths before handing over, and open them here if they differ.
- **N4. A window that is closing.** `OpenRequests::take()` asks only about `modalOpen`. An arrival that is queued between the accepted close and `aboutToQuit` is still taken, by a window that is going. A few milliseconds; `m_window && m_window->isVisible()` closes the gap. The same line accepts when `m_window` is null.
- **N5. Quitting can wait up to 1 s** for a connected sender that says nothing (`stop()` joins the listening thread, `messageMs`), on the interface's thread. Only a broken process of the same user can cause that.
- **N6. Wayland.** The sender's activation token isn't passed on, so the window can only ask without one. Belongs among the known limits until somebody has tried it.

**Part 2**

- **N7. More than 15 photos in Explorer.** The entry has no `MultiSelectModel`. For a verb with a command line Windows then assumes `Document`, and above 15 selected items the verb isn't offered at all (Microsoft, "How to Employ the Verb Selection Model"). So twenty selected photos don't open with Glancelot, and the router never sees them. `MultiSelectModel=Player` on `Glancelot.<type>\shell\open` raises the limit to 100. It fits, because the files go to one window. One more row in `rows()`; I recommend it for this round.
- **N8. Bringing an entry up to date tells Windows twice.** `add()` begins with `remove()`, which already sends the notification, at a moment when nothing is registered. If the person has chosen Glancelot as the default, Windows could look at that moment and find no program. Notify once, at the end.
- **N9. The app's path with a percent sign.** `"%1"` is a placeholder in the command, and Explorer replaces others like it (`%L`, `%D`) wherever they stand, so also in a folder's name such as `50%Done`. The test has `50%.exe`, which no placeholder matches, and only compares the text in the registry. Unverified; a case for the runbook.
- **N10. `remove()` on Linux deletes the icon also when the `.desktop` file is somebody's own** (lines 267-275). The switch can't get there, because `state` is "off" then, but F6 will call the same function. And "Try again" can't help with such a file, since `add()` always refuses it.
- **N11. The label promises more than the switch does.** "Open photos from Explorer with Glancelot" reads as if photos then open with it. "Offer Glancelot in Explorer" says what happens.
- **N12. Tests of the section.** `itFitsEveryWindow` looks only at the row of part 1. The new row, its note and its two buttons aren't measured, nor is right to left or the largest text. A label on a button is cut with an ellipsis and doesn't wrap.
- **N13. What stays after switching off.** `mimeinfo.cache` on Linux if other entries are there, and on Windows what Windows itself noted about a choice of the person. Both are fine, but "nothing of it is left" in the handoff is a little too strong.

**Both**

- Files outside the grant are listed in the handoff with reasons that hold. The entry point in `open_requests.*` instead of the controller is the better place.
- `git merge-tree` of `0451b928` on January 1, 2027: no conflict with PRs 134 (in files of B8A), 147, 150 and 159; conflicts in files of B8A with PRs 24, 27 and 141 (`CMakeLists.txt`), 144 (`ui/SettingsDialog.qml`, translations), 163 (`CMakeLists.txt`, translations) and 166 (`app/main.cpp`). The other open PRs have none there.

## The questions of the brief

1. **Boundary.** No finding. Windows: an access list with one entry, remote clients refused, the first instance claimed, a name with 32 random bits, identification only for the client's token, and user, session and level of rights of the other process compared on both sides before a path is sent or read. Linux: runtime folder and own folder checked with `lstat` for type, owner and mode; a link is refused; without the variable there is no endpoint; `SO_PEERCRED` on both sides. Size checked before memory is taken, one deadline for the whole message, at most 256 waiting, unknown version refused, other fields ignored. Relative paths and paths without a drive are refused. Device names, shares and alternate streams pass as they do on the command line; only the same user's own processes can send them.
2. **Handing over.** Hanging, crashed, dialog open, closing (but N4) and two starts at once all end with the photo in some window. A presentation or slideshow behaves as with a dropped file. B1 and B2 are the ways to lose one. A first process that dies breaks the line at once, and the others gather at the next one. **The 10 s are right:** the window that is starting appears by itself as soon as it can, and a crash ends the wait at once. Only a start that hangs leaves the person without any sign for 10 s, and then the photo opens.
3. **Speed.** Before the handover: the command line, one read of the settings, the folder and the lock. No application object, no QML, no slot, no log. An ordinary start makes one folder, one pipe or socket, one small file and one thread. Not measured.
4. **Foreground.** Only `AllowSetForegroundWindow` by the process that has the right, then Qt's `raise`, `requestActivate` and, after 400 ms, `alert`. Nothing undocumented. Wayland: N6.
5. **Registry and `.desktop`.** All below `HKEY_CURRENT_USER\Software`: `Classes\Glancelot.<type>`, one value in `Classes\<type>\OpenWithProgids`, `Classes\Directory\shell\Glancelot`, `Glancelot\Capabilities` and one value in `RegisteredApplications`. The default value of a type is never written. Removing takes back exactly these, and keys only when they are empty. Types come from one list. The quoting in `Exec` and `TryExec` follows the specification. Moved and second copies are told apart. Open: B4, N7 to N10.
6. **Two files on the command line.** An option still means a window of its own, and the slot and the resumed session behave as before with an explicit file.
7. **Tests.** Apart from B3, B5, N2 and N12 each can fail for its own reason, folders and keys are unique for each run, children are ended by their handle, and no test reaches the real entry or the real data folder.
8. **Settings.** Keyboard and names come from the shared controls, problems are announced, and the switch keeps its focus while it is briefly disabled. Words: B4, N11. Large text: N12. Read in the source only: no picture, no keyboard and no screen reader was tried.
9. **The seam for PR 159.** As a place, `OpenRequests::open(files)` is enough: everything from outside goes through it. Its bookkeeping isn't. It has a number of its own, which other moves don't raise. So B6 stays possible, and for a folder with a photo's name "the person has gone on" is read from `filePath()`, which under PR 159 doesn't change while a move is open. When both are in, `open()` should begin a numbered move at the start, and the answer should compare that number.

## Compile check by reading

No error found for GCC or MSVC: includes, macros of `windows.h`, designated initializers, move-only types in containers, friend access, libraries, sources in each target's list. The counts 10 and 6 in `tests/path_writes_tests.cpp` are right (I ran its pattern over the two files).

## Unverified

- Everything that needs a build or a run, above all the Windows code of both parts.
- The look of the settings section (no pictures exist yet), its keyboard route and what a screen reader says.
- Explorer, the file managers, the foreground right, other desktops, Wayland.
- Cost of an ordinary start and time of a handover.
- Whether Windows opens a type that had no default app with Glancelot once it is offered.
