# LINUX-OPENED-PROGRAMS review: PR 200 (F6)

**Verdict: CHANGES REQUIRED.** One point, two sentences in `tools/platform/LINUX-PACKAGE.md`. The code is right as far as reading shows, and the waiting runs stay valid.

- **Reviewer:** a fresh-context Opus subagent. I implemented none of this.
- **Reviewed:** `git diff 8a2e297375381c1e79b0e573539fbaae67fd9b3e 108c62392f08d7ca9abeda5e16aa3297dc37256e`, and the patches of its two runs.
- **By reading only.** When I wrote this, neither run had any output, so it isn't known to build.

## Blocking

**B1. The package changes Qt's files, and its texts don't say so completely.** Before this change they were Qt's own bytes.

- **No date.** `LINUX-PACKAGE.md` says what is changed, but not when. Qt is used under the LGPL 3, which builds on the GPL. Its section 5(a), which section 6 applies to binaries, asks for a notice of the change with "a relevant date". The change to the TIFF plugin has one in all its places.
- **Wrong checksums without a word.** The documents in `qt-sbom` list a SHA-1 for each of Qt's files (read in Qt's Windows documents; I had no Linux ones). They are copied unchanged, so they no longer fit any library, plugin or QML module that got the new mark. Only the handoff says so, and nobody with the package has that. A person who checks the files against the list finds them all altered.

Fix: in `LINUX-PACKAGE.md`, name the project and the date of the change, and say that `qt-sbom` has the checksums of Qt's files before it and `provenance.json` those of the files in the package. No code changes. If `linux_package_why` shows that Qt's files needn't be changed, don't change them; then B1 is gone too.

## What I checked

| Question | Answer |
| --- | --- |
| Is `DT_RPATH` right? | Yes. The loader looks along it before `LD_LIBRARY_PATH`, and along `DT_RUNPATH` after it. The old script put our folder first, so this keeps the order |
| Is it needed in Qt's files too? | By reading, yes. For the libraries that a file needs, the loader ignores the programs' `DT_RPATH` when that file has a `DT_RUNPATH` of its own. So `libQt6Core` would take ICU from a person's folder first. The line of `linux_package_why` is the proof |
| The edit of the file | The offsets and the two numbers (29 to 15) fit 64-bit ELF. Only the copy in the package is written, and only eight bytes |
| Replacing Qt with one's own build | Still works by replacing the files in `qt/lib`, as the notices say |
| Order of the steps | Right: copy, `ldd`, copy the libraries, change the mark, SBOM (which reads the TIFF plugin's checksum), notices (which read the SBOM), marker, seal, check, archive |
| List of components | Not affected. `notices.py` finds files by name |
| `provenance.json` | Right, because it is written after the change |
| Would the audit find a missing run path? | Yes. The two programs get no second chance. Another file passes without a run path only if the packaged program itself can load it, and that is how it is loaded in the app. In the second pass, the loader stops at an empty file with the right name |
| Would the smoke test? | Yes, for everything that the window and the decoder load, with the wrong folder set while the JPEG is shown |
| The test for opened programs | It can fail: with the old script, the stand-in sees the package's folder. It writes only in the test's own folder |
| `shell_associations.cpp` | Right to take the line out. It would also have removed the person's own value |
| Build folder and Docker image | The build folder has the link `qt/lib`. The image sets its own variable, and the programs there had no usable run path before either. `gate_scope.py` answers `docker=true`, so the gate covers the image |

## Notes, none blocking

1. `THIRD_PARTY_NOTICES.md` says that the TIFF plugin isn't the file from Qt's binary release, which reads as if all others were. One sentence about the Linux package would fit there.
2. Better than the sentence on checksums: let `qt_sbom.py` write the new ones for the files that were changed. Its comment "Everything else is as Qt published it" would then need the change as well.
3. `cmake --install` on Linux: `qt_standard_project_setup` gives the programs the run path `$ORIGIN/../lib`, which fits what Qt's install script makes. The new value replaces it, so a program installed that way no longer finds Qt. Nothing in the repository uses or describes this on Linux. Adding `$ORIGIN/../lib` keeps it working.
4. The run with faults has three faults at once, so it doesn't show by itself that the audit finds an unchanged mark. `linux_package_why` shows it for Qt's files, and `packaging_checks` for the function.

## Rows that must be as follows

**`package`:** all 14 tests green (`linux_package_stage`, `_audit`, `_smoke`, `_why`, `packaging_checks`, `build_hardening`, `shell_associations`, `file_opening_ui`, `single_instance`, `own_plugins`, `tiff_plugin`, `recovery_startup`, `recovery_process`, `viewer_acceptance`). In its text:

- `linux_package_why`: `Qt's own marks: without the variable starts - with another Qt in it doesn't start`. With `starts` twice the test is red, and Qt's files must stay as they are.
- `linux_package_stage`: no line `No run path of its own` for `bin/glancelot`, `bin/glancelot-decoder` or a `libQt6*` file.

**`faults`:**

| Test | Expected |
| --- | --- |
| `linux_package_stage` | green |
| `linux_package_audit` | **red**, `Unresolved packaged ELF: bin/glancelot without LD_LIBRARY_PATH` |
| `linux_package_smoke` | **red**, `a program that the app opened got a changed LD_LIBRARY_PATH` |
| `packaging_checks` | **red** in `test_own_libraries_come_first` only |

## Unverified

Everything that needs a build. What the loader does is from knowledge of glibc, not checked in its source. `linux_package.sh` in a clean Ubuntu, and a desktop with a newer Qt, as the handoff says.
