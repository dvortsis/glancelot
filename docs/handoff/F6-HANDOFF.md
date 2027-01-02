# F6: packages, installer and notices

Branch `claude/f6-packaging`, draft pull request 187, based on `lead/integrate-24` at `bfbc80384285be11da441cc126ea12e97a600d55`. Reviewed at `699a1211a4e21a48cadc1ab53550e7d9d036d5a0`. The fix round is everything after that.

**Nothing has been released, published, downloaded or built.** The installer script, the staging and the release job have never run. About 1,000 changed lines without documents, fixtures and licence texts, so there is no split.

## What a person notices

- An installer that needs no administrator, keeps the settings through an upgrade, and asks before it deletes them when you uninstall.
- The portable zip starts on a clean Windows. Until now it would not have: the C++ runtime was in the package only as Microsoft's installer, which needs an administrator.
- `SHA256SUMS`, and a folder `licenses` in each package that names every program file and what is inside it.
- "Open with" lists Glancelot after the installation, unless you clear a box. The default app stays the same.

## The commits

| Commit | What | Needs the installer tool or B8A |
| --- | --- | --- |
| 1 | `SECURITY.md`, `CONTRIBUTING.md` | no |
| 2 | Persisted-format fixtures, `tests/persisted_format_tests.cpp`, the rule for new keys in `docs/RELEASING.md` | no |
| 3 | C++ runtime, build kind and commit in both packages, `SHA256SUMS` | no |
| 4 | `notices.py`, `THIRD_PARTY_NOTICES.md` | no |
| 5 | Package smoke test: `--version` against the provenance. (A step with another Qt's plugin folder went in the fix round.) `assume-unchanged` and `skip-worktree` files, and a failing `git ls-files` | no |
| 6 | Installer, runbook, release steps, [job proposal](F6-RELEASE-JOB.md) | the tool |
| 7 | `--file-associations add`, `update` and `remove`, and the installer's calls | both |
| 8 | The archive tests run with the suite. Nothing ran them before | no |
| Fix round | The review's points, see below | no |

**How commit 7 is joined.** B8A's `shell_associations.hpp` is in this base. The commit adds `apply()` beside its calls, one option in `startup_intent.cpp`, and three entries in `installer.iss`. Commit 6 should not land without it: the app's own switch can add the entry, and only commit 7 removes it at an uninstall.

## Fix round after the review

The review is `docs/verification/F6-REVIEW.md` on `claude/review-f6`. A re-review covers `git diff 699a1211` to the tip.

| Point | What changed |
| --- | --- |
| B-1 | The parameter is now `$Condition`. `test_assert` runs the script's own function in PowerShell: it passes for true and throws for false |
| B-2 | `Glancelot\cache` alone no longer stops the installer's check. Any other file there, an entry under "Open with", a file type or a shortcut does. At the end the script deletes the one settings file that it wrote, and no folder |
| B-3 | The quotes are in every place. `windows_package.ps1` refuses a suffix that isn't `-rc.N` or `-dev.N` before it does anything |
| 1 | `stage_windows.py` reads the imports of every program file in the package, and each DLL of the C++ runtime that one of them names has to be in `bin` |
| 2 | The smoke test starts the package in safe mode. It fails unless the report says that the picture is drawn without the graphics card |
| 3 | The step with a foreign plugin folder is gone. `own_plugins` covers the rule |
| 4 | `docs/INSTALLING.md` and the runbook say that an update deletes files that you put into the installer's folders |
| 8 | A release candidate stops for a missing or unconfirmed licence too. To try the packages before that, build `-Suffix '-dev.1'` |
| 9, 10 | `SECURITY.md` says "I try to answer", and links to the new `docs/INSTALLING.md`, a page for people on checking a download |
| 12, 13 | `persisted_format` checks `nearest`, `selectedPreset` and `outputsByDisplay`. Most checks that had not been shown to fail are now in the faults |

**Safe mode without `opengl32sw.dll`.** Safe mode sets `QT_OPENGL=software`, but it draws with Direct3D. Qt's `qwindows.dll` also holds the message "Software OpenGL failed. Falling back to system OpenGL." So it should work, and the new smoke step decides. If that step is red, the file has to come back into the package.

**Left from the review:**

- 5: an upgrade that breaks off halfway leaves no working program until the installer runs again. To be tried once on the virtual machine.
- 6: the uninstaller can't remove the entries when `glancelot.exe` is missing.
- 7: files that are already in a folder `Programs\Glancelot` that isn't ours stay there.
- 11: the fixtures come from a script. Compare them with the files of the first release candidate.

## Installer tool: Inno Setup

| | Inno Setup 7.1.1 | NSIS 3.13 |
| --- | --- | --- |
| Per person, no administrator | One setting, `PrivilegesRequired=lowest` | By hand in the script |
| Upgrade | Built in, through the id of the app | By hand |
| Uninstall | Written by the tool from what it installed | By hand, file by file |
| Accessibility | Ordinary Windows controls, dark mode, and high contrast left alone. 7.1.1 corrects what a screen reader says about check boxes | Ordinary Windows controls; dark mode not checked |
| Licence | Its own short free licence, similar to zlib. Its page asks companies to buy a licence; that isn't a condition | zlib/libpng; parts under bzip2 and CPL 1.0 |
| On a clean machine | GitHub's `windows-2022` has 6.7.1. The job takes the exact version and compares its checksum | The image has 3.10 |

Both tools may be used for a GPL program, because what they add to the installer is free software. **Recommended: Inno Setup.** Most of what the row asks for is built in, so there is less of our own that can go wrong.

- `innosetup-7.1.1-x64.exe`, October 28, 2026, 14,336,568 bytes, <https://github.com/jrsoftware/issrc/releases/download/is-7_1_1/innosetup-7.1.1-x64.exe>
- SHA-256 `8a5a6711c3766a6e5fb74f280ba0e3551e719ce94538d901fdbd1f8f9920b3f0`, from GitHub's own data about that release. The file is also signed ("Pyrsys B.V.").
- The script accepts 6.7 or newer. The newest 6.x is `innosetup-6.7.4.exe`, 10,604,576 bytes, SHA-256 `a549929319f9120716677c685535ca4671e4b937b5fdc87e2585f32d8eb30e8c`.

## An unsigned installer

From Microsoft's page on SmartScreen reputation: a new unsigned file shows "Windows protected your PC". The person selects **More info** and then **Run anyway**. An organization can forbid that. Each new unsigned version starts without reputation again. With **Smart App Control** on, Windows 11 may block the app outright, and that covers every program file, so the zip too. That can also stop the acceptance run on a clean virtual machine, so the runbook has the person write down its state first.

The sentences for the download page are in `docs/RELEASING.md`, "Packages and the installer".

## What can't be proved about licences

A release and a release candidate stop until the first two are settled. Nobody publishes a candidate before that (the lead's decision).

1. **Texts that are missing** for parts inside Qt: Apache-2.0, BSD-2-Clause, CC0-1.0, FTL, HPND, IJG, Imlib2, Libpng, libpng-2.0, MIT, MIT-open-group, MPL-2.0, Unicode-3.0, X11, Zlib. The list comes from Qt's own documents for the usual Windows files; the first staging run names the final one. The texts are in `qtbase-everywhere-src-6.8.3.tar.xz` (46 MB, <https://download.qt.io/archive/qt/6.8/6.8.3/submodules/>). Qt publishes only MD5 sums there. The download needs the user's yes.
2. **Two files that Qt's documents don't describe:** Microsoft's C++ runtime, and ICU in the Linux package. `notices.py` has them as `NOASSERTION`. ICU's text is in its source archive.
3. **The C++ runtime and the GPL.** Microsoft lets programs pass these files on. The GPL is the open question: LICENSE exempts a "System Library" from the duty to give its source, and the FSF's position, as others quote it, is that a DLL that comes with the program isn't one. I couldn't open the FSF's page. The usual answer is a permission that the owner of the code adds to the licence (GPL section 7). Only the user can do that, and contributors after that would give it too.
4. **Qt's SHA-1 sums.** Nearly all installed Windows DLLs differ from the sums in Qt's own documents. So `notices.py` matches by path, and the package's own `provenance.json` has the real sums.

## Tests

The first Linux run of the fix round, on `ecc59134`, compiled everything and passed 13 of 15 tests. Two were red, both through mistakes in my tests, not in the app:

- `persisted_format`: `thePreferencesAreRead` left out the entry `none`, the plain wheel, which `wheelModifiers()` returns too. Lesson: read what the function returns before you write down the value.
- `docker_build_args`: one new test needs Git, which the Linux test machine's container doesn't have. It is skipped there now, like the tests beside it. Lesson: a test that starts a program says what happens without it.

Both runs are queued again on the tip. I have no result of these yet.

- **Green** (`f6-packaging`, tag `final`): `persisted_format`, `shell_associations`, `recovery_startup`, `file_opening_ui`, `single_instance`, `about_page_ui`, `build_info`, `path_writes`, `handed_paths`, `open_filter_ui`, `provenance_configure`, `docker_build_args`, `packaging_checks`, `build_hardening`, `build_hardening_tool`.
- **Red** (tag `faults`): `persisted_format` in every function, `shell_associations` in `theInstallersSteps`, `recovery_startup` in `earlyParserTakesTheInstallersSteps` and the rows `association-step`, `association-image`, `association-safe`, `association-help` and `association-maintenance`, `packaging_checks`. On Windows also `provenance_configure` and `docker_build_args`: their new cases need Git, so on Linux both stay green. The patch renames at least one key in each format, for reading and writing alike: the settings, the layouts, the displays, the window slots, the checkpoint and the journal.

**Not shown to fail:** the row `association-none` of `recovery_startup`. Qt itself refuses an option without its value.

The PowerShell tests in `packaging_checks` need PowerShell 7, so they are skipped on Linux.

The small Python tests ran on the PC, which the brief allows:

```text
test_packaging_checks.py   Ran 30 tests in 12.400s  OK
test_check_hardening.py    Ran 13 tests in 8.736s   OK
```

With the same faults, in a copy outside the repository:

```text
FAIL: test_checksum_list
FAIL: test_names_agree
FAIL: test_a_missing_text_stops_a_package_for_people
FAIL: test_a_program_file_without_an_entry_stops_the_package
FAIL: test_every_file_and_the_parts_inside_it
FAIL: test_what_is_for_people
FAIL: test_assert
FAIL: test_version_suffix
FAIL: test_what_counts_as_a_person_s_settings
FAIL: test_a_file_that_only_a_plugin_needs_is_missing
FAIL: test_no_file_needs_it
Ran 30 tests in 10.004s    FAILED (failures=11)
```

`docker_build_args_test.py`: 13 tests OK on the PC, where Git is, and 1 of them fails with the fault.

The import reader, tried on Qt's real files: `Qt6Gui.dll` and `Qt6Quick.dll` need `msvcp140.dll`, `msvcp140_1.dll`, `msvcp140_2.dll`, `vcruntime140.dll` and `vcruntime140_1.dll`.

`notices.py` also ran on empty stand-ins named like the real files, with Qt's own Windows documents. It found every one.

**Failures that are covered:** an unknown program file, a missing licence text, a package that changed after it was sealed, a missing C++ runtime, a checksum list that exists already or names a file elsewhere, an entry of another copy, Git that can't answer, and a dirty tree for a release or a release candidate.

## Not verified

- Everything that needs Windows: the staging with the C++ runtime, without `opengl32sw.dll` and Direct3D's compiler files; the installer; `windows_installer_check.ps1`. In the order to run them, on the Windows machine or a hosted one:
  1. `windows_package.ps1 -Output <new> -Epoch <epoch> -Suffix '-dev.1'`
  2. `package_smoke.py <extracted zip> <new>`
  3. `windows_installer.ps1`, after the user's yes to Inno Setup
  4. `windows_installer_check.ps1`, only on a machine without Glancelot
- `stage_linux.py` for real, and with it ICU's file names and Qt's Linux documents. `linux_package.sh` does all of it in Docker.
- The Docker image with a foreign plugin folder, and the Open dialog on a KDE desktop. Not done.
- The fixtures come from a script, not from the release build, which doesn't exist yet. The journal's lines are proved equal to what this version writes. The settings are proved only through the readers.

- "No file outside the settings folder" after an uninstall. Two things may stay: temporary folders named `Glancelot-safe-*` from a safe-mode run that was cut off, and Windows' own note of a default app that the person chose. I know both only from reading the code. The run on the clean virtual machine decides.
- That the installer and the app use the same words for `--file-associations`. I compared them by eye, and they match. No test does it.

**Left out:** symbol files beside the release. They need linker options that change the binaries, so I'd do them as their own row.

## Decisions taken

- **The runtime as plain files** in `bin`, not Microsoft's installer: no administrator, and the zip works too. The cost is licence point 3.
- **Two libraries left out:** Direct3D's compiler, which Windows 10 and later have, and Qt's software OpenGL (about 20 MB), which our default and safe mode, both Direct3D, don't load.
- **The box for "Open with" is ticked.** An installer is where people expect it, and nothing becomes the default. To leave it clear, add `Flags: unchecked` to the line in `[Tasks]`. An upgrade never brings back an entry that the person has switched off.
- **"Keep your Glancelot settings?"**, with Yes as the default. The settings folder also holds what Undo needs, and a portable copy uses the same one. A silent uninstall keeps them.
- **The app holds a name while it runs** (`AppMutex`), so that the installer can ask the person to close it. Without it an uninstall would leave files that are in use.
- **File names without a version**, as the tools had them. The release's address has the version.

## Files outside the grant

| File | Why |
| --- | --- |
| `app/main.cpp`, `app/startup_intent.*`, `src/app/shell_associations.*`, and their tests | The installer's calls and the running mark |
| `cmake/ProvenanceGenerate.cmake`, `scripts/docker_build_args.py`, `tests/provenance/*` | Notes 2 and 3 of REL-01's second review, which the row names |
| `cmake/PersistedFormatTests.cmake` and its line in `CMakeLists.txt` | The brief's rule for new tests |
| `.gitattributes` | The fixtures have a checksum per line, so their line ends must stay |
| `SECURITY.md`, `CONTRIBUTING.md`, `docs/runbooks/*` | The row asks for them |
| `docs/INSTALLING.md` | The review asks for it |

`tests/recovery_startup_tests.cpp` and `tests/shell_associations_tests.cpp` got new rows, because the options and calls that they test live there.

## Known conflicts

- `CMakeLists.txt`, one include line: C2B, open-faster, grid-look and B9. Keep both lines.
- `scripts/build.ps1`: `lead/parallel-tests`.
- `cloud-files`, `view-05-07`, `d3-render-reuse`, `f3-gps-handoff` and `a1-load-more` conflict with the base already, in the same files with and without this branch.
- **A packet that adds a setting** now also adds it to `tests/fixtures/persisted/1.0/settings.json`, or `persisted_format` fails.

## Open questions for the lead

For the user, each with what I'd do:

1. **Downloads:** may the release machine download Inno Setup 7.1.1, and may we download Qt's source archive once for the licence texts? I'd say yes to both.
2. **The C++ runtime:** may the licence get a permission that covers Microsoft's runtime files? I'd say yes. Without it, the release has to send people to Microsoft's own installer, which needs an administrator.
3. **Private vulnerability reporting** is off in the repository's settings. SECURITY.md points to it. I'd switch it on before this lands.

For the lead: apply the job proposal, and run `windows_package.ps1` once before the review counts. The user should also know that a PC with Smart App Control on may refuse 1.0 altogether, because it isn't signed.
