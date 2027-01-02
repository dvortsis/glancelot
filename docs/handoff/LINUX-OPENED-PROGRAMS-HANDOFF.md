# LINUX-OPENED-PROGRAMS handoff

Written for: the lead and the reviewer.

| | |
| --- | --- |
| Branch | `claude/linux-run-path`, draft pull request on `lead/integrate-25` |
| Base | `8a2e297375381c1e79b0e573539fbaae67fd9b3e` |
| Code tip | the last commit named `fix(release)`; after it only this document |
| Origin | Note N-2 of `docs/verification/KEYS-REVIEW-R3.md` |

**No result yet.** Two runs are queued on the Linux machine. Nothing was built or run on the PC, the Python tests included.

## What a person notices

Glancelot from the Linux package no longer passes its own library folder on to the file manager, browser or terminal that it opens. By reading, these could fail to start on a desktop with a newer Qt 6. Nobody has seen it happen.

## What changed

- **Run path** (`cmake/TiffPlugin.cmake`): `glancelot` and `glancelot-decoder` look in `$ORIGIN/qt/lib` (the build folder, which has that link already) and `$ORIGIN/../qt/lib` (the package). They no longer name a folder of the build machine.
- **`Glancelot.sh`** exports nothing. It stays, because menu entries point to it.
- **Order in the package** (`stage_linux.py`): in the package's copies, run paths are marked `DT_RPATH` instead of `DT_RUNPATH`. See "Decisions taken".
- **`dependency_audit.py`** checks each file twice: without `LD_LIBRARY_PATH`, and with a folder of empty files under the names of the package's libraries. A file without a run path of its own is loaded by the packaged program instead. The two programs themselves never get this second chance.
- **`package_smoke.py`** opens the JPEG with that wrong folder in the variable, so the decoder and Qt's plugins get it too.
- **The test for opened programs** is in the same file. The packaged app adds its entry under "Open with", which starts `update-desktop-database`. A stand-in writes down the `LD_LIBRARY_PATH` that it got: once for a person without one, once for a person with their own. Everything happens in the test's own folder.
- **`shell_associations.cpp`** no longer removes the variable.
- **`LINUX-PACKAGE.md`** says all this to the person who has the package.

## Tests

F6 never ran the package build: its handoff lists `stage_linux.py` as unverified, and its runs on the machine were ordinary tests. `linux_package.sh` needs the network, which the queue's container doesn't have. So both runs carry a patch that isn't committed. It registers four tests that make the package from the run's own build, unpack it and check it. The package has placeholders for the commit and for the image's identity.

**Green** (`linux-run-path`, tag `package`):

- `linux_package_stage`, `linux_package_audit`, `linux_package_smoke` (on Xvfb).
- `linux_package_why`: only our two programs keep the changed mark, and Qt's files get their own back. Expected line: `without the variable starts - with another Qt in it doesn't start`. If it says `starts` both times, Qt's files needn't be changed, and `prefer_own_libraries` is for `bin` only.
- `packaging_checks`, `build_hardening`, `shell_associations`, `file_opening_ui`, `single_instance`, `own_plugins`, `tiff_plugin`, `recovery_startup`, `recovery_process`, `viewer_acceptance`.

The run is verbose, so its log has the output of green tests too. `linux_package_stage` prints the run paths that Qt's libraries, ICU and plugins have before the change.

**Red** (tag `faults`): the programs have no run path, the script exports the variable again, and the mark isn't changed.

| Test | Expected |
| --- | --- |
| `linux_package_stage` | green |
| `linux_package_audit` | red: `Unresolved packaged ELF: bin/glancelot without LD_LIBRARY_PATH` |
| `linux_package_smoke` | red: `a program that the app opened got a changed LD_LIBRARY_PATH` |
| `packaging_checks` | red: `test_own_libraries_come_first` only |

A red `linux_package_stage` in the first run can come from F6 and not from this change: its notices for ICU and Qt's Linux documents have never met real files. The same goes for the `--version` and safe-mode steps of `linux_package_smoke`, which come before the JPEG with the wrong variable. The check of opened programs comes before all of them.

## Decisions taken

- **`DT_RPATH` in the package.** The loader looks along `DT_RPATH` before `LD_LIBRARY_PATH`, and along `DT_RUNPATH` after it. The old script put our folder first. With `DT_RUNPATH`, a person whose own variable names another Qt 6 would get a mix of two Qts, so the package would be worse for them than before. `DT_RPATH` also serves libraries that have no run path of their own.
  - Changing it takes one number in each file, so no new tool. Alternatives: `patchelf` (a new dependency), or leaving that person with the mix.
  - It changes Qt's files in the package, which their licences allow. `LINUX-PACKAGE.md` says so. In the SBOM documents, the TIFF plugin has the checksum of the file in the package, because they are now written after the change. Qt's own files still have Qt's checksums there. `provenance.json` has those of all files in the package.
- **The build folder and the Docker image keep the usual order.** Only the packaging changes the mark. The Docker image sets its own variable, as before.
- **The line in `shell_associations.cpp` is gone.** It would also have removed the person's own value, and with it the new test couldn't fail.
- **No new permanent test in the suite.** Packing takes time, and the normal image has no `README.md` to pack. `Dockerfile.package` runs the audit and the smoke test for every package.

## Grant check

`git diff --name-only 8a2e2973..<tip>`: `cmake/TiffPlugin.cmake`, `src/app/shell_associations.cpp`, `tools/platform/{LINUX-PACKAGE.md,dependency_audit.py,package_smoke.py,stage_linux.py,test_packaging_checks.py}` and this file. The brief names all of them except `cmake/TiffPlugin.cmake`, which it gives as the example, and `test_packaging_checks.py`.

## Not verified

- Everything above until the two runs are read.
- `linux_package.sh` and `Dockerfile.package` themselves, in a clean Ubuntu without Qt. In the queue's container Qt is installed, but the audit and the smoke test fail if a Qt library comes from there.
- The Docker image with the new run path. The Docker part of the gate covers it.
- A real KDE desktop with a newer Qt.

## Open questions for the lead

None.
