# F5B and F7 review: the runbooks

| | |
| --- | --- |
| Pull request | 208, `claude/f5b-runbooks`, base `lead/integrate-27` |
| Reviewed | `4a725da367c93af14c92f0afdc03f6c8c6a788e9..08bd1226a7c15a1f9d7b4a02295668a1ae444f44`. The times, the texts of the program and `monitor-colours.md` were read at `47ded311` on `lead/integrate-28` |
| Kind | Documents only, one round. It covers F5B and F7 |
| How | By reading. Nothing was built, run or timed, and no PowerShell block was run |
| Verdict | **CHANGES REQUIRED**: a few sentences in three files. The points and their wording went to the lead directly. The lead can apply them without a second review |

The sorting into three lists is right, and the steps are clear. The cuts in the handoff name tests that exist. What follows isn't blocking.

## Shorter: 178 minutes to about 116

The minutes are the runbooks' own estimates, with all the hardware. Without a second monitor, a colour profile, a screen reader and OneDrive, 123 becomes about 83.

"Test" means that an automated test proves it, "agent" that list B does it, "merged" that the user does it once and not twice.

| Row | Now | Then | What changes |
| --- | --- | --- | --- |
| A1 Prepare | 15 | 15 | Stays. See note 1 |
| A2 Graphics card | 33 | 21 | **Merged:** the pixel check is also in A6, on both monitors. Do it in A2 only without a second monitor (3). **Merged:** check 1 of `photo-quality.md` has the same set-up as the run `small` of check 2: look at the rings there (2). **Merged:** `actual` and `pan144` are the same run, **Ctrl+1** and ten seconds of circles. Run `small` and `actual` at the highest rate, then one run at 60 Hz (2). **Test:** check 3, stepping. `photoShownSmallerIsClean` in `view_quality` shows that the first picture is the clean one, the printed line has no limit to compare with, and "Hold Next" shows stepping on the real card (2). **Test:** check 4 of `frame-pacing.md`. `theShippedWindow` in `render_reuse_app` counts no frame for a still photo. An agent can add the processor time in B3 (3) |
| A3 Own photos | 5 | 2 | **Merged** with "Hold Next": copy the 30 photos once, into `own`, with an upright one and a RAW file among them. Look at the colours while stepping |
| A4 Driver, sleep | 20 | 15 | **Test:** check 2, the comparison, and its two minutes of waiting. `twoPhotosSideBySideComeBack` in `render_reuse`. Check 1 keeps the real restart, with up to three windows |
| A5 Stick | 30 | 20 | **Agent:** the move in check 2, 11 of its 16 steps. B10 moves photos between two drives and compares hashes. Keep the deletion on the real stick, with one of the photos that are there already (5). **Test and agent:** check 7. `closeAnywaySaysHowManyPhotos` and `aDriveThatDoesntAnswerLetsTheWindowClose` in `culling_ui`, `theNextStartSavesThem` in `kept_marks`, and B11, which also closes the window while marks are saved. Add one step to check 6 instead: close and start Glancelot with the stick in, and select **Save them now** (5) |
| A6 Second monitor | 15 | 10 | **Merged:** check 4 into check 1. After **F8** press **Right** twice and open Settings; the rest is `testMirrorRoutingAndStaleRejection` and `testEscapeDismissal` in `monitor_output` (3). **Test:** check 5. `placement` in `startup_window_geometry` (2) |
| A7 Monitor colours | 20 | 13 | **Agent:** check 7, the remote session, and check 4, another profile, if the test machine's display takes a colour profile and its Windows accepts remote sessions. Otherwise check 7 goes to list C. The rules are in `aRemoteSessionShowsSrgb` and `aNewProfileIsNoticed`; only Windows' own answer is open (6). **Merged:** lock and unlock is also in A4. Do it once, here, if there is a monitor with a profile (1) |
| A8 Screen reader | 10 | 4 | **Agent:** checks 2 and 7, with B9. Keep check 1. With NVDA on the test machine the agent could do check 1 too: the Speech Viewer shows as text what is said, and that is all the runbook asks. That needs the user's yes to one download, and then A8 is 0 |
| A9 Final try-out | 20 | 10 | **Agent:** B12 does every task. Keep for the user what is worth a person's look: Find 2, C2, C4, O2, R4. F7's acceptance asks for a complete table, not for who fills it in |
| A10 OneDrive | 10 | 6 | **Test:** steps 4, 5, 8 and 10. `theViewerLooksAheadOnlyAtPhotosThatAreHere`, `passingPhotosDownloadsNothing`, `aSyncedPhotoIsNotDeletedOutright`, `aFolderIsLookedThroughBeforeItGoes` and `copyingAndMovingASyncedPhotoReadsIt` in `cloud_files`. Keep steps 1 to 3, 6, 7 and 9: the real OneDrive, a real failure and a real Recycle Bin |
| **Together** | **178** | **116** | 112 if an agent does all of A8 |

Two conditions:

- **A test counts only if it ran.** Several of these skip without a desktop or a sync folder. Before a step goes, look for the test in the log of the release candidate's Windows gate, and check that it passed and wasn't skipped.
- **They are stand-ins in part.** The tests simulate the lost card, the slow drive, the monitors and OneDrive. That is why one real restart, one pulled stick, one unplugged monitor and the real OneDrive stay.

**Are the times believable?** Not all. A5 copies 1,500 files twice, A6 counts pixels in Paint on two monitors, A7 compares with another program, and A10 waits for OneDrive. Expect more than is written there. The README says that nobody has timed it, which is right.

## Would a person who isn't a programmer finish list A?

Yes, apart from these places.

1. **Copy the settings before installing.** "Prepare once" installs first. The installer offers to start Glancelot at its end, and the new version may then have changed the settings already. Move the three steps about `Glancelot-before-checks` in front.
2. **"Install the release candidate, as in INSTALL.md"** leads to a page for an agent with two installers. Write in the README what the user does: double-click `Glancelot-windows-x86_64-setup.exe` and follow it. Before that, one line to compare the checksum (check 1 of `INSTALL.md`). And: "If Windows offers no **Run anyway**, stop and tell the lead. Change nothing in Windows Security."
3. **One block in place of four.** The blocks of the README, the rings and the try-out, and the folders `storage`, `own` and `many-marks` can be made in one go. That also saves pressing **Ctrl+V** eight times.
4. **Results are written twice,** as ticks in the README and as a table in each runbook. Let the ticks be enough, with a note only where something differed.
5. **"A program that is known to use monitor profiles"** in `monitor-colours.md`, check 2: name one.
6. **Hand over list A only when the release candidate has the text size of 200% and the keyboard pan.** Without the first, A9 stops at its set-up. `47ded311` has neither. Both branches have the words and keys that the runbook uses.
7. **The clean-up of `frame-pacing.md`** deletes copies of the user's own photos. Put the look at the originals in front of it, as `decoding.md` has it.

## Words and keys

Every quoted command, key, button and message of lists A and B was looked up in `ui/`, `src/` and the command registry at `47ded311`. They fit, apart from what belongs to packets that aren't in yet: 200% text, **Show on map** and **Pan left**. The runbooks say so at each place. Three things that could have failed on a healthy app don't: a photo smaller than the window can be dragged, going on after a mark is off by default, and marking 1,500 photos asks nothing.

## List B

8. **B5, proof of check 7, fails on a healthy app.** `reg query HKCU\Software\Classes /s /f glancelot` also finds Windows' own list of programs that were started (`Local Settings\Software\Microsoft\Windows\Shell\MuiCache`). Leave out everything under `Local Settings`.
9. The disk blocks of B10 read right. They format only the one new virtual disk, and stop if it isn't blank, isn't small or isn't alone.

## For the lead

10. **F6's acceptance** says that the user runs `INSTALL.md`. List B is the right place, so that row needs the change. Otherwise list A grows by 20 minutes.
11. **F5B's row** still asks for the matrix script and for "the user's run".
12. `F5B-HANDOFF.md` says 173 minutes and that `monitor-colours.md` isn't there. In `lead/integrate-28` both are out of date. The dead links to that file are alive there, the README's sums are right (178, 208 and 120), and `second-monitor.md` is the same in both.
13. Remote desktop is in `monitor-colours.md` 7 and in `graphics-driver.md` 7. One of them is enough.

## Private things

No user name, computer name, network address or path of a user is in the changed files. No unfixed finding is described.

## Unverified

- Everything that needs a real run: the times, what the PowerShell blocks do, and what Explorer, OneDrive, NVDA and the graphics driver really show.
- Whether the named tests ran on Windows at the release candidate's commit.
- Whether the test machine's display takes a colour profile, and whether its Windows accepts remote sessions.
