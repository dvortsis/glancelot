# F6: packages, installer and notices

Branch `claude/f6-packaging`, draft pull request 187, based on `lead/integrate-24` at `bfbc80384285be11da441cc126ea12e97a600d55`. The code that the runs test is `a68ad2dd60e239c8b7f1275fa1ccf4aaa1885fdf`; later commits change only this file.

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
| 5 | Package smoke test: `--version` against the provenance, and another Qt's plugin folder. `assume-unchanged` and `skip-worktree` files, and a failing `git ls-files` | no |
| 6 | Installer, runbook, release steps, [job proposal](F6-RELEASE-JOB.md) | the tool |
| 7 | `--file-associations add`, `update` and `remove`, and the installer's calls | both |
| 8 | The archive tests run with the suite. Nothing ran them before | no |

**How commit 7 is joined.** B8A's `shell_associations.hpp` is in this base. The commit adds `apply()` beside its calls, one option in `startup_intent.cpp`, and three entries in `installer.iss`. Commit 6 should not land without it: the app's own switch can add the entry, and only commit 7 removes it at an uninstall.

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

A release build stops until the first two are settled.

1. **Texts that are missing** for parts inside Qt: Apache-2.0, BSD-2-Clause, CC0-1.0, FTL, HPND, IJG, Imlib2, Libpng, libpng-2.0, MIT, MIT-open-group, MPL-2.0, Unicode-3.0, X11, Zlib. The list comes from Qt's own documents for the usual Windows files; the first staging run names the final one. The texts are in `qtbase-everywhere-src-6.8.3.tar.xz` (46 MB, <https://download.qt.io/archive/qt/6.8/6.8.3/submodules/>). Qt publishes only MD5 sums there. The download needs the user's yes.
2. **Two files that Qt's documents don't describe:** Microsoft's C++ runtime, and ICU in the Linux package. `notices.py` has them as `NOASSERTION`. ICU's text is in its source archive.
3. **The C++ runtime and the GPL.** Microsoft lets programs pass these files on. The GPL is the open question: LICENSE exempts a "System Library" from the duty to give its source, and the FSF's position, as others quote it, is that a DLL that comes with the program isn't one. I couldn't open the FSF's page. The usual answer is a permission that the owner of the code adds to the licence (GPL section 7). Only the user can do that, and contributors after that would give it too.
4. **Qt's SHA-1 sums.** Nearly all installed Windows DLLs differ from the sums in Qt's own documents. So `notices.py` matches by path, and the package's own `provenance.json` has the real sums.

## Tests

One Linux run and one run with faults are queued. I have no result of either yet.

- **Green** (`f6-packaging`, tag `final`): `persisted_format`, `shell_associations`, `recovery_startup`, `file_opening_ui`, `single_instance`, `about_page_ui`, `build_info`, `path_writes`, `handed_paths`, `open_filter_ui`, `provenance_configure`, `docker_build_args`, `packaging_checks`, `build_hardening`.
- **Red** (tag `faults`): `persisted_format` in all its functions except `everySettingIsInTheFile`, `shell_associations` in `theInstallersSteps`, `recovery_startup` in the rows `association-image`, `association-safe`, `provenance_configure`, `docker_build_args`, `packaging_checks`. The patch renames one key in each format, for reading and writing alike: the settings, the layouts, the displays, the window slots, the checkpoint and the journal.

**Not shown to fail:** `everySettingIsInTheFile`, `earlyParserTakesTheInstallersSteps`, and the rows `association-step`, `association-none`, `association-help` and `association-maintenance` of `recovery_startup`. The patch with the faults doesn't reach what they check.

The small Python tests ran on the PC, which the brief allows:

```text
test_packaging_checks.py   Ran 23 tests in 5.971s   OK
docker_build_args_test.py  Ran 13 tests in 12.569s  OK
```

With the same faults, in a copy outside the repository:

```text
FAIL: test_checksum_list
FAIL: test_names_agree
FAIL: test_a_missing_text_stops_only_a_release
FAIL: test_a_program_file_without_an_entry_stops_the_package
FAIL: test_every_file_and_the_parts_inside_it
Ran 23 tests in 6.379s     FAILED (failures=5)
FAIL: test_files_that_git_was_told_not_to_check_are_refused
Ran 13 tests in 10.996s    FAILED (failures=1)
```

`notices.py` also ran on empty stand-ins named like the real files, with Qt's own Windows documents. It found every one.

**Failures that are covered:** an unknown program file, a missing licence text, a package that changed after it was sealed, a missing C++ runtime, a checksum list that exists already or names a file elsewhere, an entry of another copy, Git that can't answer, and a dirty tree for a release or a release candidate.

## Not verified

- Everything that needs Windows: the staging with the C++ runtime, without `opengl32sw.dll` and Direct3D's compiler files; the installer; `windows_installer_check.ps1`. In the order to run them, on the Windows machine or a hosted one:
  1. `windows_package.ps1 -Output <new> -Epoch <epoch> -Suffix -rc.1`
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
