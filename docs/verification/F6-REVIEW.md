# F6 review: PR 187

**Verdict: APPROVED at `9ce2bde5dc074b6b68633ed420c02f9b1dc59f04`, on the condition that the runs under "Re-review" below come out as named there.** When this was written, those runs had no result. The three blocking faults are fixed.

**First round, at `699a1211a4e21a48cadc1ab53550e7d9d036d5a0`: CHANGES REQUIRED.** Three faults, all in the scripts and steps around the installer, and all small to fix. I found no blocking fault in the installer's own script, the app's code, the notices or the tests, but nothing of it had run on Windows.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of this packet.
- **Reviewed in the first round:** `git diff bfbc80384285be11da441cc126ea12e97a600d55 699a1211a4e21a48cadc1ab53550e7d9d036d5a0`, by reading. Also how it is joined in `118d903d` (batch 25).
- **Compiled:** on Linux only, as part of the joined head `09424bdf`. One program of another packet didn't link there. No Windows line has been compiled: the name that the app holds while it runs, the registry part behind `--file-associations`, and the install block in `CMakeLists.txt`.
- **No test result existed** for this packet in either round. Its runs are queued.
- **What I ran:** short PowerShell probes of single language rules, and `notices.py`'s reading of Qt's own Windows documents. Nothing was built, installed or downloaded.

## Re-review of the fix round

Reviewed: `git diff 699a1211 9ce2bde5`, by the same reviewer and by reading. The tip `ecc59134ca447752c73e0f943f1a502dec7734b3` adds only the handoff. It joins batch 25 (`118d903d`) without a conflict.

### The blocking points

| Point | Fix | Confirmed |
| --- | --- | --- |
| B-1, `Assert` | The parameter is `$Condition`. A test runs the script's own line in PowerShell with a true and a false condition | Yes |
| B-2, refusal after the smoke test | Only `Glancelot\cache` is allowed. Any other file, the program folder, the uninstall entry, the shortcut, a file type or an entry under "Open with" still stops the script. A test runs the function that decides it | Yes, by reading. The package run has to show that a start leaves nothing else |
| B-3, the suffix | The quotes are in every place, and `windows_package.ps1` refuses a cut suffix before it builds | Yes |

### What is more than mechanical

- **Import reader.** Each read goes through a bounds check, the loop has a limit, and a damaged file stops the package. I ran it on all 270 libraries of Qt's Windows folders without an error. Of 300 damaged copies of one library, 255 were refused, 45 could still be read, and none ended in another kind of error. It finds the five runtime files that Qt needs.
- **What the reader doesn't look at:** libraries that are loaded later (delay-loaded), and libraries other than the C++ runtime. That is enough here. The smoke test starts the app with only the Windows folders in its search path, so a missing library of another kind shows there. Only the C++ runtime could hide, because a build machine has it in the Windows folder.
- **Safe mode.** The step needs a drawn photo with the right colours, and a report that says "safe mode" and names a drawing device without a graphics card. A report without any device fails. On a virtual machine without a graphics card the normal start uses such a device too. So there the step proves that safe mode works without `opengl32sw.dll`, and not that it avoids a real card.
- **The deleted settings file.** The script deletes one file by its full name, the one that it wrote, and no folder. It can't be a person's file, because the script refuses to start where there is one.
- **PowerShell tests.** They take the functions and the line out of the real scripts, so they can't drift apart from them. They are skipped where PowerShell 7 is missing, which includes the Linux test image.
- **Release candidates.** The build kind `rc` and the suffix `-rc.N` alone both stop without the licence texts, in both staging scripts. `dev` and local builds only name what is missing.
- **Saved settings.** The three names from the first round are now tested through a change in the app, and the waits are on a condition with 10 s. `nearest` is tested through the reset.
- **Dropped step.** The foreign plugin folder is gone from the smoke test. `own_plugins` covers the rule.

### Runs that the verdict depends on

All on `ecc59134`.

1. **Linux, `f6-packaging`, tag `final`:** compiles, and all 15 tests are green: `persisted_format`, `shell_associations`, `recovery_startup`, `file_opening_ui`, `single_instance`, `about_page_ui`, `build_info`, `path_writes`, `handed_paths`, `open_filter_ui`, `provenance_configure`, `docker_build_args`, `packaging_checks`, `build_hardening`, `build_hardening_tool`. In `persisted_format`, `aResetTakesNearestAway`, `theOptionsOfEachDisplayAreKept` and `theChosenPresetIsKept` pass and aren't skipped.
2. **Linux, tag `faults`:** compiles, and these are red:
   - `persisted_format` in all ten test functions
   - `shell_associations` in `theInstallersSteps`
   - `recovery_startup` in `earlyParserTakesTheInstallersSteps` and the rows `association-step`, `association-image`, `association-safe`, `association-help` and `association-maintenance`
   - `provenance_configure`, `docker_build_args` and `packaging_checks`
3. **Windows, the same list as in 1, and `image_plugin_list`:** compiles with MSVC and is green. `shell_associations` `theInstallersSteps` isn't skipped. `packaging_checks` says "Ran 30 tests" and "OK" without "skipped", so that the three PowerShell tests have run.
4. **Windows, the package of build kind `dev`:**
   - "suffix without quotes" is refused with "is not a version suffix".
   - The steps build, package, archive, extract, tree and hardening end with 0.
   - `bin` has `msvcp140.dll`, `msvcp140_1.dll`, `msvcp140_2.dll`, `vcruntime140.dll` and `vcruntime140_1.dll`, and has neither `opengl32sw.dll` nor `d3dcompiler_47.dll`.
   - The smoke test ends with 0. Its safe mode part names `d3d11-warp` and `cpu-device-type`, with more than 0 frames.
   - The settings folder wasn't there before. Afterwards it holds only `Glancelot` and `Glancelot\cache` with its contents. If it was there before, compare the two lists. Anything else means that B-2 isn't fixed yet.

If safe mode is red, `opengl32sw.dll` comes back into the package, as the handoff says, and with it a notice for that file.

### Not blocking

1. `docs/INSTALLING.md` names Windows 10, but "Open in Terminal" is a menu entry of Windows 11. On Windows 10, people hold **Shift**, right-click and select **Open PowerShell window here**.
2. Only `SECURITY.md` links to that page. `README.md`, and the text for the download page in `docs/RELEASING.md`, should do so too, or nobody finds it.
3. `SECURITY.md` says that the page shows how to make sure that a download "is the real one". The checksum is in the same place as the file, so it shows that the file arrived unchanged. The page itself says it right.
4. A damaged program file stops the staging without naming the file. One more word in the message helps.

Still open from the first round, as the handoff lists: notes 5, 6, 7 and 11. The installer, `windows_installer_check.ps1`, the Linux package and the release job have still never run. They have to before the first release, not before this packet lands.

## Blocking (first round, all fixed)

### B-1. The installer's check can never pass

`tools/platform/windows_installer_check.ps1`, `function Assert([bool]$True, [string]$Message)`. `$True` is a constant in PowerShell, so a parameter can't have that name. In PowerShell 7.6 each call stops with "Cannot overwrite variable True because it is read-only or constant", for a true and for a false condition alike.

So the script installs Glancelot and stops at its first check. The proposed release job would never get to `publish`, and this script is the only automatic proof of install, upgrade and uninstall.

**Fix:** another name, such as `$Condition`.

### B-2. The same check refuses to start after the smoke test

The script stops when the folder `%LOCALAPPDATA%\Glancelot` exists. The proposed job and the handoff's order both start the packaged app first (`package_smoke.py`), as the same user.

The smoke test moves only the settings (`GLANCELOT_CONFIG_DIR`). Qt keeps its graphics cache in `Glancelot\Glancelot\cache` in that folder, wherever the settings are, and nothing in `app` or `src` turns that off. A normal start leaves the folder `qtpipelinecache-...` there. So the check would say "Glancelot is in use on this machine". This is from reading and from such a folder that a normal start had left; I didn't run the smoke test.

Fixing B-1 alone would only bring this one to light.

**Fix:** refuse for the program folder, the uninstall entry, or anything besides `cache` in the settings folder. Or run the check in a job of its own, on a fresh machine. The last line deletes the whole folder as "made by this script", so it must stay true.

### B-3. The written command for a release candidate doesn't work

`docs/RELEASING.md` ("use `-Suffix -rc.1`") and step 1 of the handoff. Without quotes, PowerShell cuts `-rc.1` in two: the suffix becomes `-rc`, and `.1` goes to the next free parameter, which is `-BuildDir`. The configure step then refuses the suffix. This is the command for the two installers that the runbook needs.

**Fix:** `-Suffix '-rc.1'` in both places. The job passes a variable, which works.

## Not blocking (first round)

**Package**

1. `stage_windows.py` checks for three files of the C++ runtime. Qt's Core, Gui and Quick also import `msvcp140_1.dll` and `msvcp140_2.dll`. CMake normally copies them, but if they were missing, only the runbook would notice: the smoke test finds the build machine's own copies in `System32`. Check for all five.
2. Safe mode still asks for Qt's software OpenGL (`QT_OPENGL=software` in `app/startup_environment.cpp`), and `opengl32sw.dll` is no longer in the package. Safe mode draws with Direct3D, so this is probably harmless, but no check starts the package in safe mode. Add one start with `--safe-mode` to the smoke test.
3. The smoke test with a foreign plugin folder probably can't fail for the reason it names. It cuts each plugin to 4 KB, and Qt skips such a file in any search order. `own_plugins` in the suite uses plugins that do load, so the rule itself is covered. Say so in the comment, or drop the step.

**Installer**

4. An upgrade deletes the whole folders `bin`, `plugins`, `qml`, `qt-sbom`, `licenses` and `translations` in the program folder, with anything that the person put there. Uninstalling leaves such files alone. That is a fair choice. The runbook or the release notes should say it in a sentence.
5. As far as I know, Inno Setup doesn't bring back what `[InstallDelete]` removed. An upgrade that breaks off halfway would leave no working program, and running the installer again repairs it. Unverified; worth one try on the virtual machine.
6. If `glancelot.exe` is missing or can't start, the uninstaller can't remove the entries under "Open with". Installing again and then uninstalling does.
7. Files that are already in a folder `Programs\Glancelot` that isn't marked as ours stay and could be loaded. Only a program of the same person can put them there, and such a program could change the installed app anyway. That comes with every installation without an administrator.

**Notices**

8. Only a build of the kind `release` stops for a missing licence text or an unconfirmed licence. The job also drafts release candidates, which people could get without these texts, although `THIRD_PARTY_NOTICES.md` says that the texts are beside the list. Stop for `rc` too, or don't publish a candidate before the texts are in.

**Documents**

9. `SECURITY.md` is right whether private reporting is on or off, because it names a second way. Reporting is off today, and the queue row asks for it to be on. "You'll get an answer" is a promise; "I'll try to answer" is one that a single person can keep.
10. `SECURITY.md` sends people to `docs/runbooks/INSTALL.md` to check a download. That page is a test plan for a clean virtual machine. People need a short page of their own with the Windows warning and the checksum (SYS-04 asks for an install page).

**Tests**

11. `persisted_format` reads files that a script made, not files of an old version. The handoff says so. The row asks for files of the release build, so make or compare them with the first release candidate.
12. The test's first comment says that a key that is "read no more" fails. `nearest` is in the fixture, and no code reads it any more, only the reset removes it. `selectedPreset` and `outputsByDisplay` aren't compared with what the app reads. The other settings are.
13. `everySettingIsInTheFile` and four command line rows have not been shown to fail. The handoff names them.

## Checked and in order (first round)

- **What the installer touches:** one folder for the person, a Start menu entry, and the entries that the app itself writes. "Remove" leaves the entry of another copy that still exists, and an upgrade doesn't bring back an entry that the person switched off. Settings stay unless the person selects No, and always in a silent uninstall.
- **A running copy:** the app holds the name that the installer looks for until it ends, and the three `--file-associations` steps don't hold it. They write no message box that could block the installer.
- **Seal:** a changed, missing or added file or folder stops the check, and the installer is made only from a folder that passes.
- **Version:** the installer, the file list and the app get it from `project(... VERSION)` and the suffix.
- **Notices:** all 135 release libraries of Qt's Windows folders are found in Qt's own documents, and an unknown program file stops the package. Qt's tool and CMake know all the new options.
- **Order of commits:** the commit with the installer (`c0732843`) comes directly before the one that removes the entries (`53b999d5`). Together they are fine; never take the first one alone.
- **Joined head `118d903d`:** the list of settings, the fixtures and this test are the same as on the packet. B9 adds no key to `settings.json` there, so the fixture needed no change.
- **Suite:** two additions, `persisted_format` (limit 120 s) and the archive tests inside `packaging_checks` (about 6 s on a PC, limit 120 s). No fixed sleeps.

## Licences: where I'm not sure

I'm not a lawyer. Naming the exact source archives on Qt's and libtiff's servers looks right for the GPL and the LGPL, as long as they stay reachable; `docs/RELEASING.md` has the check before each release. Open, as the handoff says: Microsoft's runtime beside a GPL program, ICU's text, and the missing texts for the parts inside Qt. A build of the kind `release` stops on the last two and on the runtime's unconfirmed entry.

## Unverified (first round)

- Everything on Windows: compile, package, smoke test, installer, its check, and the runbook. Before the full gate, the joined head needs a Windows build, and `windows_package.ps1` needs one run.
- The Linux package for real, with ICU's file names and Qt's Linux documents.
- `installer.iss` with its compiler. I read it against the documented rules from memory.
- The release job. It is a proposal, and I only read it.
