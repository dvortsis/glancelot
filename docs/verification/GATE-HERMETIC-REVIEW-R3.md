# GATE-HERMETIC review, round 3 (PR 73)

- **Verdict now: APPROVED** on `efde4bcc17cf241a5363bd2b619726f962429876`, see [Confirmation](#confirmation). The rest of this document describes `ff6e909`.
- **Verdict on `ff6e909`: CHANGES REQUIRED.** The new delete code never deleted anything outside its own folder in my probes. But three of its protections have no working test: without each one, files or permissions outside are changed and every unit test I could run still passes. Two are missing tests only; for the third I suggest a small change in the script.
- **Reviewed:** `c3544b8a096307ef80f61c5dd983e43e9a3e6466..ff6e90912ae6b5f45c12d0aa7f323397a9795b17`, the whole script, its tests and the handoff. The head had not moved.
- **Reviewer:** fresh context, wrote none of it.
- **Environment:** Windows 11 with Python 3.15.3 and 3.12.10 and ctest 3.31; Ubuntu 24.04 (WSL) with Python 3.12.3, uid 1000, no ctest. Every probe worked in its own throwaway root, link targets included. No build, gate or Docker.

## Blocking

### 1. Three protections have no working test

All line numbers are in `scripts/ci/ctest_report.py`. "Tests" is `scripts/ci/test_ctest_report.py` with only that line changed.

| Protection removed | Tests | What then happens | Unchanged script |
| --- | --- | --- | --- |
| **a.** Line 323: the build folder must still be the one from the start | 40 of 40 pass | Whole runner, build folder swapped for a junction to a copy after the first ctest: the retry deletes a file outside, **exit 0** | refused, nothing lost |
| **b.** Line 330: no `..` or absolute path | 40 of 40 pass | A test named `../../outside`, target with a marker: the folder outside is emptied, **exit 0** | refused, nothing lost |
| **c.** Line 358: `is_link(...)` in the error handler | 40 of 40 pass on Windows, 16 of 16 without ctest on Linux | Linux, symbolic link in a read-only folder: the **target's** mode changes, file `0444` to `0700`, folder `0755` to `0700` | target untouched |

```
a  unchanged     Refused | precious.txt outside survives: True      (3.15.3 and 3.12.10)
a  line removed  exit 0  | precious.txt outside survives: False     (3.15.3 and 3.12.10)
b  unchanged     exit 1  | outside: .glancelot-test-run, LastTest.log, good-results.txt, keep.txt
b  line removed  exit 0  | outside: .glancelot-test-run, config
```

The existing swap test (line 510) swaps only after the runner is in the build folder, so it never reaches check **a**. On Windows, **c** made no difference: a read-only junction's target kept its flag without the check too.

**How likely:** all three unlikely. They block because the brief asks for a test that fails without each protection, as in round 2, finding 3.

**Tests for a and b.** I tried these in class `Run`: both pass on the head on Windows, and each fails there without its line. The first also does so on Linux.

```python
def test_a_build_directory_swapped_before_the_delete_is_refused(self):
    self.tests(good="PASS   : P::good()")
    folder = self.outside("test-home", "good")
    os.rename(self.build, self.build.parent / "moved-away")
    link_folder(self.build, self.build.parent / "outside")
    with self.assertRaises(ctest_report.Refused):
        ctest_report.clear(self.build, [Path("test-home/good")], [])
    self.assertEqual(len(list(folder.iterdir())), 4)

def test_a_test_name_that_leaves_the_build_directory_is_refused(self):
    self.tests(good="PASS   : P::good()")
    listing, folder = self.build / "CTestTestfile.cmake", self.outside()
    text = listing.read_text(encoding="utf-8")
    listing.write_text(text.replace("(good ", "([==[../../outside]==] "), encoding="utf-8")
    self.refused(*folder.iterdir())
```

**For c,** a Linux test: a symbolic link inside a folder with mode `0555`, `remove_tree`, then compare the target's mode. Better together with note 1.

## Not blocking

1. **On Linux the error handler can change permissions outside (lines 360-362).** Deleting there depends only on the parent folder's mode, so changing the target's own mode is never needed, and for the top folder the parent isn't ours:

   | Linux case | Head | With the change below |
   | --- | --- | --- |
   | TEMP made read-only (`0555`) during the run | TEMP itself becomes `0700` | TEMP untouched, warning |
   | Outside file hard-linked into a read-only folder | its mode becomes `0700` | stays `0444` |
   | Symbolic link in a read-only folder | not deleted: warning, or the run stops | deleted, target untouched |

   The old loop handled the third case, so that is a small step back. The change, tried on Linux with the probes and the 6 unit tests that cover it and need no ctest, and on Windows with all 40 tests:

   ```python
   if action not in (os.unlink, os.rmdir) or not isinstance(problem, PermissionError):
       raise problem
   if os.name == "nt":
       if is_link(os.lstat(target)):
           raise problem
       os.chmod(target, stat.S_IRWXU)
   elif os.path.normpath(target) == os.path.normpath(path):
       raise problem  # its parent isn't ours
   else:
       os.chmod(os.path.dirname(target), stat.S_IRWXU)
   action(target)
   ```

2. **A Linux bind mount inside a deleted folder is emptied.** `rmtree` goes into it, deletes the files, then stops with error 16. The old loop had no check for this either. It needs root or a private namespace, and nothing in this project mounts anything there. The brief says to block for any delete outside; I rank this lower on that ground, and the lead can decide otherwise.
3. **The script needs Python 3.12** (`onexc`; `contextlib.chdir` needs 3.11). `docs/CI-GATE-RUNNER.md` line 63 only says "Python 3". An older one stops with an error, never with a pass.
4. **A read-only junction inside a folder isn't deleted on Windows** (`WinError 5`). The run stops or warns, and the target is untouched.
5. **On Windows `rmtree` lists a folder first and deletes later,** so the moment in which a swap inside it could matter is longer than in the old loop. Under the lead's decision this is no finding.

Known from round 2 and unchanged: a leftover `.deleting-<random>` folder, Python tracebacks for some errors, and a hard-linked file outside losing its read-only flag on Windows.

## 1. Can it delete outside?

| Case | Result |
| --- | --- |
| Junction inside, at two levels (3.15.3, 3.12.10); symbolic link inside (Linux) | link removed, target untouched |
| Hard link inside | only that name goes, the file stays |
| Junction or symbolic link in place of the folder | refused |
| Build folder or its parent swapped before the delete | refused, nothing lost |
| Temporary folder replaced by a junction | left alone, with a warning |
| `subst` drive as build folder, two runs with a retry | exit 0, outside untouched |
| Upper case, short (8.3) name | cleared correctly |
| Path over 500 characters below the folder, a name ending in a dot, `dot` next to `dot.`, read-only folders | all deleted |

**Python versions**

| Where | Version | `rmtree` and links |
| --- | --- | --- |
| This PC (`python` on the PATH) | 3.15.3 | checks the top, treats junctions inside as files; read and tried |
| Hosted Windows `viewer` | 3.15.3, from the Qt action | the same |
| Hosted Windows `core` | 3.12.10, from the image's list | the same; read and tried |
| Hosted Windows gate, advisory | 3.12, from `setup-python` | the same; not run there |
| Hosted Linux | 3.12.3 | works through folder handles, safe against swaps; tried |
| Docker | the image never runs this script | not applicable |

## 2. Failures

| Case | This run | Next run |
| --- | --- | --- |
| File in use before the delete | refused after 5 seconds, everything still there | works |
| File opened after the rename | stops with `WinError 32` and the path; `test-home.deleting-<random>` stays | the delete works; `test-home` is back after a configure, as documented |
| Folder that may not be listed | stops with `WinError 5` (Linux: error 13) | works once access is back |
| Temporary folder in use | warning with the path | not touched, as documented |

No failure counted as a pass. The handler acts only on a refused `unlink` or `rmdir`, and passes on everything else. **It can change permissions outside:** on Linux those of TEMP itself and of a hard-linked file (note 1), on Windows only a hard-linked file's read-only flag.

## 3. Working directory

It was restored in every probe, also after `Refused` and `OSError`. ctest and the tests start outside the block, so they never see the change.

## 4. Deliberate errors

Unchanged: 40 of 40 pass on Python 3.15.3 and 3.12.10, none skipped. Then 12 changes, on Windows with 3.15.3:

| Caught (5) | Survived (7) |
| --- | --- |
| working directory not restored; read-only flag not cleared; `rmtree` ignores errors; handler swallows errors; link check off in `check_inside` | **blocking:** a, b, c. **No wrong delete or wrong pass that I could find, by reading:** handler accepts any action; handler accepts any error; no long-path prefix (this PC allows long paths). **Linux only:** parent folder not made writable; no test has a read-only folder, the delete would then fail loudly |

## Rest of the diff

`Totals:`, `NO_QTEST`, the exit code when the report counts a failure, and the documentation read correctly and match their tests. No fixed sleeps in the tests. `guard`, both `core` jobs and `fuzz-smoke` passed on this head; `guard` and the Windows `core` job run these unit tests with symbolic links and junctions.

## Unverified

- Hosted `viewer` and `linux-viewer` on this head: still running when this was written. They show whether every QTest program writes `Totals:`.
- On Linux, the 24 unit tests that need ctest, with my changes. The hosted jobs run them unchanged.
- Symbolic links on Windows (this account may not create them) and a mounted volume; by reading, `rmtree` treats both like a junction.
- A PC without long-path support, and the full gates.

## Confirmation

- **Result: APPROVED.** Reviewed: `ff6e90912ae6b5f45c12d0aa7f323397a9795b17..efde4bcc17cf241a5363bd2b619726f962429876` without `main`'s own content: one commit (`c067a3c`, three files) and a merge of `main` at `88a6479`. `git show --remerge-diff` is empty for the merge, so it holds no hand edits.
- **Counted as mechanical:** my two tests and my change to the error handler are taken over as written. Besides them there are only the author's two Linux tests for the handler, the line about mounts in the script's description (lead decision) and the handoff.

**The author's two tests** check what they say: links and a hard link in a read-only folder leave the modes outside alone, and a read-only TEMP stays read-only, with a warning.

The unchanged head passes: on Windows all 44 tests, 2 of them skipped because they are for Linux only; on Linux (Python 3.12.3) the 6 for the temporary folder and my 2. Then I changed one protection at a time:

| Changed | Windows | Linux |
| --- | --- | --- |
| Build folder not compared with the original | my swap test fails | my swap test fails |
| `..` and absolute paths allowed | my name test fails | my name test fails |
| Handler of `ff6e909` | not run | both of the author's tests fail |
| The same, without its link check | not run | both fail |
| Handler may change the parent of the top folder | not run | the TEMP test fails |
| Handler changes the target's mode too | not run | the read-only folder test fails |
| Handler doesn't make the folder writable | not run | the read-only folder test fails |

WSL has no ctest, so the name test ran there with a small stand-in that only lists the test. The two tests that `main` brings in, `format_fixtures` and `xmp_engine`, write a result file, so `NO_QTEST` needs no entry.

**Unverified:** hosted `viewer` and `linux-viewer` on this head, which show whether every QTest program writes `Totals:` (the lead watches them), and the full gates.
