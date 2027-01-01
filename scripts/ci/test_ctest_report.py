#!/usr/bin/env python3
"""Unit tests for ctest_report.py. Run from the repository root: python3 scripts/ci/test_ctest_report.py"""
import contextlib
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).parent))
import ctest_report  # noqa: E402


def block(index, name, result, output=""):
    return (f"{index}/3 Testing: {name}\n{index}/3 Test: {name}\nCommand: \"x\"\nOutput:\n"
            f"----------------------------------------------------------\n{output}<end of output>\n"
            f"Test time =   0.04 sec\n----------------------------------------------------------\n"
            f"Test {result}.\n\"{name}\" end time: Dec 17 11:11 MST\n\n")


# The shape CTest 4.x writes for `--repeat until-pass:2` (recorded from a probe project).
LOG = (block(1, "fs_watch", "Failed") + block(1, "fs_watch", "Passed", "second run passes\n")
       + block(2, "cache", "Passed") + block(3, "folder_grid", "Failed") + block(3, "folder_grid", "Failed"))


class Report(unittest.TestCase):
    def build(self, log=LOG, results=None):
        root = Path(self.tmp.name)
        (root / "Testing" / "Temporary").mkdir(parents=True)
        (root / "Testing" / "Temporary" / "LastTest.log").write_text(log, encoding="utf-8")
        for name, text in (results or {}).items():
            (root / name).write_text(text, encoding="utf-8")
        return root

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()

    def tearDown(self):
        self.tmp.cleanup()

    def test_every_attempt_is_counted(self):
        runs = ctest_report.attempts(LOG)
        self.assertEqual(runs, {"fs_watch": ["Failed", "Passed"], "cache": ["Passed"],
                                "folder_grid": ["Failed", "Failed"]})

    def test_retried_pass_is_a_warning_and_failure_names_qtest_functions(self):
        root = self.build(results={"folder_grid-results.txt": "PASS   : G::a()\nFAIL!  : G::b() wrong\n"})
        lines, annotations = ctest_report.report(root, "Viewer")
        self.assertIn("::error title=Test failed::folder_grid: G::b()", annotations)
        self.assertIn("::warning title=Passed on retry::fs_watch (Failed then Passed)", annotations)
        self.assertNotIn("cache", "\n".join(annotations))
        self.assertIn("3 tests, 1 failed, 1 passed only on a retry, 0 skips.", lines)

    def test_the_first_line_counts_every_skipped_function_and_row(self):
        root = self.build(results={"folder_grid-results.txt": "SKIP   : G::a() no second volume\nPASS   : G::b()\n",
                                   "cache-results.txt": "SKIP   : C::t(row one) x\nSKIP   : C::t(row two) x\n"})
        lines, _ = ctest_report.report(root, "Viewer")
        self.assertIn("3 tests, 1 failed, 1 passed only on a retry, 3 skips.", lines)

    def test_dashed_result_file_names_match(self):
        root = self.build(results={"fs-watch-budget-results.txt": "FAIL!  : B::gap() slow\n"})
        self.assertEqual(ctest_report.functions_for("fs_watch_budget", ctest_report.failed_functions(root)),
                         ["B::gap()"])

    def test_a_test_that_never_started_is_failed(self):
        root = self.build()
        (root / "Testing" / "Temporary" / "LastTestsFailed.log").write_text("3:folder_grid\n4:gone\n", encoding="utf-8")
        lines, annotations = ctest_report.report(root, "Viewer")
        self.assertIn("::error title=Test failed::gone", annotations)
        self.assertIn("4 tests, 2 failed, 1 passed only on a retry, 0 skips.", lines)

    def test_an_advisory_budget_miss_is_a_warning(self):
        root = self.build(results={"cache-results.txt":
                                   "QWARN  : C::t() BUDGET-ADVISORY c.cpp:9: missed ms<5 (timing budget)\n"})
        _, annotations = ctest_report.report(root, "Viewer")
        self.assertIn("::warning title=Timing budget missed::cache: c.cpp:9: missed ms<5 (timing budget)", annotations)

    def test_a_missing_log_is_reported_not_raised(self):
        lines, annotations = ctest_report.report(Path(self.tmp.name), "Viewer")
        self.assertTrue(any("ctest did not run" in line for line in lines))
        self.assertEqual(annotations, [])

    def test_a_data_tag_with_spaces_is_named_whole(self):
        self.assertEqual(ctest_report.failures_in("FAIL!  : G::b(two words) Compared values\n"), ["G::b(two words)"])


class OptIn(unittest.TestCase):
    """The rule for required opt-in tests, per state of the machine."""
    NAME = "CopyMoveTests::testOverwriteMoveCrossVolume"

    def status(self, line, mode="auto", variables=(), selected=("copy_move",), registered=("copy_move",)):
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder) / "copy_move-results.txt").write_text(line, encoding="utf-8")
            state = {"opt_in": mode, "variables": list(variables), "selected": list(selected),
                     "registered": list(registered), "results": {"copy_move": "copy_move-results.txt"}}
            return ctest_report.opt_in_status(folder, state, windows=False)[0][1]

    def test_only_a_result_line_counts_as_run(self):
        self.assertEqual(self.status(f"PASS   : {self.NAME}()\n"), "ran")
        self.assertEqual(self.status(f"FAIL!  : {self.NAME}() wrong\n"), "ran")
        self.assertEqual(self.status("PASS   : CopyMoveTests::other()\n", "require"), "skipped")

    def test_a_skip_counts_when_the_variable_is_set_or_the_run_requires_it(self):
        skip = f"SKIP   : {self.NAME}() Cannot create a folder on the other volume.\n"
        self.assertEqual(self.status(skip), "not run here")
        self.assertEqual(self.status(skip, variables=["GLANCELOT_CROSS_VOLUME_DIR"]), "skipped")
        self.assertEqual(self.status(skip, "require"), "skipped")

    def test_a_filtered_run_is_not_blamed_but_a_removed_test_is(self):
        self.assertEqual(self.status("", "require", selected=["filter"]), "not selected")
        self.assertEqual(self.status("", "require", selected=["filter"], registered=["filter"]), "skipped")

    def test_the_summary_line(self):
        items = ctest_report.REQUIRED_OPT_IN
        self.assertEqual(ctest_report.opt_in_line([(item, "ran", "") for item in items]),
                         "required opt-in tests: 3 ran, 0 skipped")
        self.assertEqual(ctest_report.opt_in_line([(items[0], "ran", ""), (items[1], "not run here", "")]),
                         "required opt-in tests: 1 ran, 0 skipped, 1 not run here")

    def test_the_required_functions_exist(self):
        tests = Path(__file__).resolve().parents[2] / "tests"
        for item in ctest_report.REQUIRED_OPT_IN:
            text = (tests / f"{item.test}_tests.cpp").read_text(encoding="utf-8")
            self.assertIn(f"void {item.function.split('::')[1]}(", text)
            self.assertIn(item.variable, text)


def link_folder(link, target):
    if os.name == "nt":
        subprocess.run(["cmd", "/c", "mklink", "/J", str(link), str(target)], check=True, stdout=subprocess.DEVNULL)
    else:
        os.symlink(target, link, target_is_directory=True)


class TemporaryFolder(unittest.TestCase):
    def setUp(self):
        holder = tempfile.TemporaryDirectory()
        self.addCleanup(holder.cleanup)
        self.root = Path(holder.name).resolve()
        (self.root / "temp").mkdir()
        (self.root / "checkout").mkdir()
        patch = mock.patch.object(tempfile, "tempdir", str(self.root / "temp"))
        patch.start()
        self.addCleanup(patch.stop)

    def test_deletes_its_own_folder_and_nothing_else(self):
        outside = self.root / "outside"
        outside.mkdir()
        (outside / "keep.txt").write_text("keep", encoding="utf-8")
        neighbour = self.root / "temp" / "glt-00000000"  # looks like an older run's folder
        neighbour.mkdir()
        folder = ctest_report.TemporaryFolder(self.root / "checkout")
        inside = Path(folder.path) / "deep"
        inside.mkdir()
        (inside / "read-only.txt").write_text("x", encoding="utf-8")
        os.chmod(inside / "read-only.txt", 0o400)
        link_folder(inside / "link", outside)
        self.assertTrue(folder.delete())
        self.assertFalse(os.path.lexists(folder.path))
        self.assertTrue((outside / "keep.txt").exists(), "the target of a link was deleted")
        self.assertTrue(neighbour.exists(), "a folder of another run was deleted")

    @unittest.skipIf(os.name == "nt", "Windows deletes by the file's own flag, not by its folder's mode")
    def test_a_read_only_folder_is_deleted_without_touching_modes_outside(self):
        outside, folder = self.root / "outside", self.root / "temp" / "folder"
        outside.mkdir()
        folder.mkdir()
        (outside / "file").write_text("keep", encoding="utf-8")
        os.symlink(outside / "file", folder / "link")
        os.symlink(outside, folder / "folder-link")
        os.link(outside / "file", folder / "hard-link")
        os.chmod(outside / "file", 0o444)
        os.chmod(outside, 0o755)
        os.chmod(folder, 0o555)
        ctest_report.remove_tree(folder)
        self.assertFalse(folder.exists())
        self.assertEqual([oct(path.stat().st_mode & 0o777) for path in (outside / "file", outside)], ["0o444", "0o755"])

    @unittest.skipIf(os.name == "nt", "Windows deletes by the file's own flag, not by its folder's mode")
    def test_a_read_only_parent_stays_read_only(self):
        folder = ctest_report.TemporaryFolder(self.root / "checkout")
        os.chmod(self.root / "temp", 0o555)
        self.addCleanup(os.chmod, self.root / "temp", 0o755)
        with contextlib.redirect_stdout(io.StringIO()) as output:
            self.assertFalse(folder.delete(seconds=0))
        self.assertEqual((self.root / "temp").stat().st_mode & 0o777, 0o555)
        self.assertIn("could not delete", output.getvalue())

    def test_a_folder_that_took_its_place_is_left_alone(self):
        folder = ctest_report.TemporaryFolder(self.root / "checkout")
        os.rename(folder.path, folder.path + "-moved")
        os.mkdir(folder.path)
        with contextlib.redirect_stdout(io.StringIO()) as output:
            self.assertFalse(folder.delete())
        self.assertTrue(os.path.isdir(folder.path))
        self.assertIn("left alone", output.getvalue())

    def test_an_existing_name_is_never_taken_over(self):
        (self.root / "temp" / "glt-12345678").mkdir()
        with mock.patch.object(ctest_report.secrets, "token_hex", return_value="12345678"):
            with self.assertRaises(FileExistsError):
                ctest_report.TemporaryFolder(self.root / "checkout")

    def test_a_temporary_folder_inside_the_checkout_is_refused(self):
        with self.assertRaises(SystemExit):
            ctest_report.TemporaryFolder(self.root)


# A stand-in for a QTest program: argv is its result file, a marker folder and what to do.
PROBE = '''
import json, os, sys, tempfile, time
result, marks, what = sys.argv[2].rpartition(",")[0], sys.argv[3], sys.argv[4]
def write(text):
    failed = text.count("FAIL!")
    with open(result, "w", encoding="utf-8") as handle:
        handle.write(text + "Totals: 1 passed, %d failed, 0 skipped, 0 blacklisted, 1ms\\n" % failed)
mark = os.path.join(marks, os.path.basename(result))
again = os.path.exists(mark)
open(mark, "a").close()
settings = os.path.join(os.environ["GLANCELOT_CONFIG_DIR"], "settings.json") if "GLANCELOT_CONFIG_DIR" in os.environ else ""
if what == "environment":
    leaked = tempfile.mkdtemp(prefix="probe_tests-")
    with open(os.path.join(marks, "environment.json"), "w") as handle:
        json.dump({"temp": [os.environ.get(n) for n in ("TEMP", "TMP", "TMPDIR")], "leaked": leaked,
                   "settings": os.path.exists(settings)}, handle)
    open(settings, "w").close()
    write("PASS   : P::environment()\\n")
elif what == "flaky" and not again:
    open(settings, "w").close()
    write("FAIL!  : P::firstTime() wrong\\n"); sys.exit(1)
elif what == "flaky":
    write("FAIL!  : P::settingsKept()\\n" if os.path.exists(settings) else "PASS   : P::firstTime()\\n")
    sys.exit(os.path.exists(settings))
elif what == "broken":
    write("FAIL!  : P::%s() wrong\\n" % ("second" if again else "first")); sys.exit(1)
elif what.startswith("beside:"):  # waits for that many tests at once; "beside:0" gives others time to start beside it
    wanted, name = int(what[7:]), os.path.basename(result)[:-len("-results.txt")]
    with open(os.path.join(marks, "order"), "a") as handle: handle.write(name + "\\n")
    open(os.path.join(marks, "running-" + name), "w").close()
    most, until = 0, time.monotonic() + (20 if wanted else 1)
    while most < (wanted or 2) and time.monotonic() < until:
        most = max(most, sum(entry.startswith("running-") for entry in os.listdir(marks)))
        time.sleep(0.02)  # sleep-ok: polls with a deadline
    with open(os.path.join(marks, "most-" + name), "w") as handle: handle.write(str(most))
    if wanted:  # the others must see this one too before it goes
        while sum(entry.startswith("most-") for entry in os.listdir(marks)) < wanted and time.monotonic() < until:
            time.sleep(0.02)  # sleep-ok: polls with a deadline
    os.remove(os.path.join(marks, "running-" + name))
    write("PASS   : P::beside()\\n")
elif what.startswith("raw:"):  # exactly this, without a Totals line
    with open(result, "w", encoding="utf-8") as handle: handle.write(what[4:])
elif what != "silent":
    write(what + "\\n")
'''


@unittest.skipUnless(shutil.which("ctest") or os.environ.get("CI"), "ctest is not on the PATH")
class Run(unittest.TestCase):
    """`run` with the real ctest on a hand-written test list, which needs no CMake configure and no compiler."""

    def setUp(self):
        holder = tempfile.TemporaryDirectory()
        self.addCleanup(holder.cleanup)
        root = Path(holder.name).resolve()
        self.build, self.marks, self.temp = root / "build", root / "marks", root / "temp"
        for folder in (self.build, self.marks, self.temp):
            folder.mkdir()
        (root / "probe.py").write_text(PROBE, encoding="utf-8")
        self.probe = root / "probe.py"

    def tests(self, properties={}, **what):
        """name="disabled" makes a test with that CTest property. Every other value is for PROBE. `properties`: more of
        CTest's properties by test name."""
        lines = []
        for name, action in what.items():
            home = self.build / "test-home" / name / "config"
            home.mkdir(parents=True, exist_ok=True)
            (home.parent / ctest_report.MARKER).touch()  # as cmake/TestLabels.cmake does
            command = [sys.executable, self.probe, "-o", f"{(self.build / name).as_posix()}-results.txt,txt", self.marks, action]
            if action == "missing":
                command = [self.build / "no-such-program"]
            if action == "no QTest":
                command = [sys.executable, "--version"]
            quoted = " ".join(f"[==[{part.as_posix() if isinstance(part, Path) else part}]==]" for part in command)
            lines += [f"add_test({name} {quoted})",
                      f'set_tests_properties({name} PROPERTIES ENVIRONMENT "GLANCELOT_CONFIG_DIR={home.as_posix()}")']
            if action == "disabled":
                lines.append(f"set_tests_properties({name} PROPERTIES DISABLED TRUE)")
            if name in properties:
                lines.append(f"set_tests_properties({name} PROPERTIES {properties[name]})")
        (self.build / "CTestTestfile.cmake").write_text("\n".join(lines) + "\n", encoding="utf-8")

    def run_suite(self, *options, ctest=(), variables=None):
        environment = {name: value for name, value in os.environ.items() if not name.startswith("GLANCELOT_")}
        environment.update({"TEMP": str(self.temp), "TMP": str(self.temp), "TMPDIR": str(self.temp)}, **(variables or {}))
        script = Path(ctest_report.__file__).resolve()
        done = subprocess.run([sys.executable, str(script), "run", "--build-dir", str(self.build), *options, "--", *ctest],
                              env=environment, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        return done.returncode, done.stdout.decode("utf-8", errors="replace")

    def test_a_run_gets_its_own_temporary_folder_and_empty_settings(self):
        self.tests(probe="environment")
        for _ in range(2):  # the second run must not see what the first one wrote
            code, output = self.run_suite()
            self.assertEqual(code, 0, output)
            seen = json.loads((self.marks / "environment.json").read_text(encoding="utf-8"))
            self.assertEqual(len(set(seen["temp"])), 1)
            self.assertEqual(Path(seen["temp"][0]).parent, self.temp)
            self.assertEqual(Path(seen["leaked"]).parent, Path(seen["temp"][0]))
            self.assertFalse(seen["settings"], "settings of an earlier run were found")
            self.assertEqual(list(self.temp.iterdir()), [], "the run left something in the temporary folder")

    def test_a_retry_keeps_and_names_the_first_failure(self):
        self.tests(flaky="flaky", good="PASS   : P::good()")
        code, output = self.run_suite("--retry-failed", ctest=["--output-junit", "junit.xml"])
        self.assertEqual(code, 0, output)
        self.assertIn("- `flaky`: Failed then Passed; failed first: P::firstTime()", output)
        self.assertIn("2 tests, 0 failed, 1 passed only on a retry, 0 skips.", output)
        first = self.build / "Testing" / "run" / "attempt-1"
        self.assertIn("P::firstTime() wrong", (first / "flaky-results.txt").read_text(encoding="utf-8"))
        self.assertIn("PASS", (self.build / "flaky-results.txt").read_text(encoding="utf-8"))
        self.assertTrue((self.build / "junit.xml").exists() and (self.build / "junit-retry.xml").exists())
        _, annotations = ctest_report.report(self.build, "T")
        self.assertIn("::warning title=Passed on retry::flaky (Failed then Passed; failed first: P::firstTime())", annotations)

    def test_a_test_that_fails_twice_fails_the_run(self):
        self.tests(broken="broken")
        code, output = self.run_suite("--retry-failed")
        self.assertNotEqual(code, 0)
        self.assertIn("- `broken` (Failed then Failed): P::second(); first attempt: P::first()", output)

    def test_without_the_switch_nothing_is_retried(self):
        self.tests(flaky="flaky")
        code, output = self.run_suite()
        self.assertNotEqual(code, 0)
        self.assertIn("- `flaky` (Failed): P::firstTime()", output)

    def test_a_program_that_cannot_start_fails_the_run(self):
        self.tests(gone="missing", good="PASS   : P::good()")
        code, output = self.run_suite("--retry-failed")
        self.assertNotEqual(code, 0)
        self.assertIn("- `gone` (Not run then Not run)", output)
        self.assertIn("gone was selected but never started in the first attempt", output)

    def test_a_retry_that_never_starts_shows_no_first_results_as_its_own(self):
        self.tests(flaky="flaky")
        real, calls = subprocess.run, []

        def once(command, **options):  # the retry's ctest ends before it does anything
            if "--rerun-failed" in command and "--show-only=json-v1" not in command:
                calls.append(command)
                return subprocess.CompletedProcess(command, 0)
            return real(command, **options)
        options = mock.Mock(build_dir=str(self.build), config=None, opt_in="auto", jobs=3, retry_failed=True, title="T")
        with mock.patch.object(ctest_report.subprocess, "run", once), mock.patch.object(tempfile, "tempdir", str(self.temp)):
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(ctest_report.run(options, ["-Q"]), 1, "the retry's exit code 0 was believed")
        self.assertEqual(len(calls), 1)
        self.assertTrue((self.build / "Testing" / "run" / "attempt-1" / "flaky-results.txt").exists())
        self.assertFalse((self.build / "flaky-results.txt").exists(), "the first attempt's results pass for the retry's")

    # Several tests at a time. ALONE is what cmake/TestLabels.cmake sets for the label budget.

    ALONE = "LABELS budget RUN_SERIAL TRUE COST -1"

    def most(self, name):
        return int((self.marks / f"most-{name}").read_text(encoding="utf-8"))

    def test_three_run_at_a_time_and_the_ones_that_measure_time_alone_at_the_end(self):
        self.tests({"t1": self.ALONE, "t2": self.ALONE}, t1="beside:0", a="beside:3", t2="beside:0", b="beside:3", c="beside:3")
        code, output = self.run_suite(ctest=["--output-junit", "junit.xml"], variables={"CTEST_PARALLEL_LEVEL": "1"})
        self.assertEqual(code, 0, output)
        self.assertEqual([self.most(name) for name in ("a", "b", "c", "t1", "t2")], [3, 3, 3, 1, 1])
        order = (self.marks / "order").read_text(encoding="utf-8").split()
        self.assertEqual((set(order[:3]), set(order[3:])), ({"a", "b", "c"}, {"t1", "t2"}))
        self.assertIn("5 tests, 0 failed, 0 passed only on a retry, 0 skips.", output)
        self.assertIn("Up to 3 at a time, then 2 alone.", output)
        self.assertEqual((self.build / "junit.xml").read_text(encoding="utf-8").count("<testcase "), 5)

    def test_the_long_ones_start_first_whatever_failed_last_time(self):
        self.tests({"long": "COST 9", "middle": "COST 5"}, short="beside:0", middle="beside:2", long="beside:2")
        logs = self.build / "Testing" / "Temporary"
        logs.mkdir(parents=True)
        (logs / "CTestCostData.txt").write_text("short 1 99\n---\nshort\n", encoding="utf-8")
        code, output = self.run_suite("--jobs", "2")
        self.assertEqual(code, 0, output)
        self.assertEqual((self.marks / "order").read_text(encoding="utf-8").split()[2:], ["short"])
        self.assertEqual(self.most("long"), 2)

    def test_a_run_that_ends_before_the_ones_alone_is_red(self):
        self.tests({"timed": self.ALONE}, good="PASS   : P::good()", timed="PASS   : P::timed()")
        real = subprocess.run

        def ends_early(command, **options):  # and ctest's exit code is 0
            return real(command if "--show-only=json-v1" in command else [*command, "-LE", "budget"], **options)
        options = mock.Mock(build_dir=str(self.build), config=None, opt_in="auto", jobs=3, retry_failed=True, title="T")
        output = io.StringIO()
        with mock.patch.object(ctest_report.subprocess, "run", ends_early), mock.patch.object(tempfile, "tempdir", str(self.temp)):
            with contextlib.redirect_stdout(output):
                self.assertEqual(ctest_report.run(options, ["-Q"]), 1)
        self.assertIn("timed was selected but never started", output.getvalue())

    def test_failures_of_both_kinds_are_retried_one_at_a_time(self):
        self.tests({"timed": self.ALONE}, plain="flaky", timed="flaky", good="PASS   : P::good()")
        real, commands = subprocess.run, []

        def record(command, **options):
            if "--show-only=json-v1" not in command:
                commands.append(command)
            return real(command, **options)
        options = mock.Mock(build_dir=str(self.build), config=None, opt_in="auto", jobs=3, retry_failed=True, title="T")
        output = io.StringIO()
        with mock.patch.object(ctest_report.subprocess, "run", record), mock.patch.object(tempfile, "tempdir", str(self.temp)):
            with contextlib.redirect_stdout(output):
                self.assertEqual(ctest_report.run(options, ["-Q"]), 0)
        self.assertEqual([[part for part in command if part.startswith("-j")] for command in commands], [["-j3"], ["-j1"]])
        self.assertIn("3 tests, 0 failed, 2 passed only on a retry, 0 skips.", output.getvalue())

    def test_a_test_that_measures_time_must_be_set_to_run_alone(self):
        self.tests({"timed": "LABELS budget"}, timed="PASS   : P::timed()")
        code, output = self.run_suite()
        self.assertNotEqual(code, 0, output)
        self.assertIn("These tests measure time but may run beside others: timed.", output)
        self.assertEqual(list(self.marks.iterdir()), [], "it ran anyway")

    def test_the_number_at_a_time_has_one_place(self):
        self.tests(good="PASS   : P::good()")
        for options, ctest in (([], ["-j8"]), ([], ["-j", "8"]), ([], ["--parallel", "8"]), (["--jobs", "0"], [])):
            with self.subTest(options=options, ctest=ctest):
                code, output = self.run_suite(*options, ctest=ctest)
                self.assertNotEqual(code, 0, output)
                self.assertIn("--jobs", output)
        self.assertEqual(list(self.marks.iterdir()), [], "it ran anyway")

    def test_a_selection_is_named(self):
        self.tests(good="PASS   : P::good()", other="PASS   : P::other()")
        code, output = self.run_suite(ctest=["-R", "good"])
        self.assertEqual(code, 0, output)
        self.assertIn("The ctest arguments leave out 1 of 2 registered tests.", output)

    # Tests that never ran. Each case with and without a retry.

    def both(self, *ctest, more=()):
        for options in ([*more], [*more, "--retry-failed"]):
            with self.subTest(options=options):
                shutil.rmtree(self.marks)
                self.marks.mkdir()
                code, output = self.run_suite(*options, ctest=ctest)
                yield code, output

    def test_no_tests_found_fails(self):
        self.tests(good="PASS   : P::good()")
        for code, output in self.both("-R", "no_such_test"):
            self.assertNotEqual(code, 0, output)
            self.assertIn("no tests were found", output)
        self.tests()
        for code, output in self.both():
            self.assertNotEqual(code, 0, output)
        (self.build / "CTestTestfile.cmake").unlink()
        for code, output in self.both():
            self.assertNotEqual(code, 0, output)

    def test_tests_that_were_not_started_fail_even_if_the_retry_passes(self):
        self.tests(flaky="flaky", later="PASS   : P::later()")
        for code, output in self.both("--stop-on-failure", more=["--jobs", "1"]):
            self.assertNotEqual(code, 0, output)
            self.assertIn("later was selected but never started", output)

    def test_a_test_that_passes_without_proof_fails(self):
        self.tests(good="PASS   : P::good()", silent="silent", empty="raw:", cut="raw:PASS   : P::first()\nPASS   : P::sec",
                   wrong="FAIL!  : P::wrong()", unknown="no QTest", navigation="no QTest")
        for code, output in self.both():
            self.assertEqual(code, 1, output)
            for name in ("silent", "empty", "cut"):
                self.assertIn(f"{name} passed but {name}-results.txt has no Totals line", output)
            self.assertIn("wrong passed but wrong-results.txt counts 1 failed", output)
            self.assertIn("unknown has no QTest result file and is not in NO_QTEST", output)
            for name in ("good", "navigation"):
                self.assertNotRegex(output, rf"  {name} (passed|has)")

    def test_a_test_that_should_fail_must_count_a_failure(self):
        for text, expected in (("FAIL!  : P::x()", 0), ("PASS   : P::x()", 1)):
            with self.subTest(text=text):
                self.tests(strict=text)
                listing = self.build / "CTestTestfile.cmake"  # exit code 3 stands for the failure
                command = listing.read_text(encoding="utf-8").replace("PROPERTIES", "PROPERTIES WILL_FAIL TRUE", 1)
                listing.write_text(command, encoding="utf-8")
                self.probe.write_text(PROBE + "sys.exit(3)\n", encoding="utf-8")
                code, output = self.run_suite()
                self.assertEqual(code, expected, output)

    def test_only_an_ordinary_failure_is_retried(self):
        self.tests(flaky="flaky")
        real, codes = subprocess.run, []

        def dies(command, **options):  # ctest crashes after its last test
            done = real(command, **options)
            if "--show-only=json-v1" not in command:
                codes.append(done.returncode)
                done.returncode = -1
            return done
        options = mock.Mock(build_dir=str(self.build), config=None, opt_in="auto", jobs=3, retry_failed=True, title="T")
        with mock.patch.object(ctest_report.subprocess, "run", dies), mock.patch.object(tempfile, "tempdir", str(self.temp)):
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(ctest_report.run(options, ["-Q"]), -1)
        self.assertEqual(codes, [8], "it was retried")

    def test_a_disabled_test_is_neither_missing_nor_failed(self):
        self.tests(good="PASS   : P::good()", off="disabled")
        for code, output in self.both():
            self.assertEqual(code, 0, output)
            self.assertIn("1 tests, 0 failed", output)
            self.assertIn("Disabled in CMake: off.", output)

    # Deletes. In every case something outside the build directory, or not made by a run, must survive.

    def refused(self, *kept, options=()):
        ran = self.marks / "good-results.txt"
        before = {path: path.read_text(encoding="utf-8") for path in kept}
        code, output = self.run_suite(*options)
        self.assertNotEqual(code, 0, output)
        self.assertIn("ERROR: refused to delete old test files", output)
        self.assertFalse(ran.exists(), "the tests ran anyway")
        for path, text in before.items():
            self.assertTrue(path.exists(), f"{path} was deleted")
            self.assertEqual(path.read_text(encoding="utf-8"), text)

    def outside(self, *parts):
        """A folder outside the build directory that looks like one of a test run, marker included."""
        folder = self.build.parent.joinpath("outside", *parts)
        folder.mkdir(parents=True)
        for name in ("keep.txt", ctest_report.MARKER, "LastTest.log", "good-results.txt"):
            (folder / name).write_text("keep", encoding="utf-8")
        return folder

    def replace_with_link(self, place, target):
        if place.exists():
            shutil.rmtree(place)
        place.parent.mkdir(parents=True, exist_ok=True)
        link_folder(place, target)

    def test_a_link_on_the_way_to_a_deleted_folder_is_refused(self):
        cases = {"test-home": "good", "test-home/good": "", "Testing": "run", "Testing/run": "", "Testing/Temporary": ""}
        for place, below in cases.items():
            with self.subTest(link=place):
                self.tests(good="PASS   : P::good()")
                old = self.build / "good-results.txt"
                old.write_text("old", encoding="utf-8")
                folder = self.outside(*filter(None, [below]))
                self.replace_with_link(self.build / place, self.build.parent / "outside")
                self.refused(*folder.iterdir(), old)
                (os.rmdir if os.name == "nt" else os.unlink)(self.build / place)
                shutil.rmtree(self.build.parent / "outside")

    def test_a_link_on_the_way_to_a_result_file_is_refused(self):
        self.tests(good="PASS   : P::good()")
        listing = self.build / "CTestTestfile.cmake"
        text = listing.read_text(encoding="utf-8")
        listing.write_text(text.replace("/good-results.txt", "/sub/good-results.txt"), encoding="utf-8")
        folder = self.outside()
        link_folder(self.build / "sub", folder)
        self.refused(*folder.iterdir())

    def test_a_result_file_in_a_subfolder_is_refused(self):
        self.tests(good="PASS   : P::good()")
        listing, old = self.build / "CTestTestfile.cmake", self.build / "sub" / "good-results.txt"
        text = listing.read_text(encoding="utf-8")
        listing.write_text(text.replace("/good-results.txt", "/sub/good-results.txt"), encoding="utf-8")
        old.parent.mkdir()
        old.write_text("keep", encoding="utf-8")
        self.refused(old)

    def test_a_result_file_outside_the_build_directory_is_refused(self):
        self.tests(good="PASS   : P::good()")
        listing, folder = self.build / "CTestTestfile.cmake", self.outside()
        text = listing.read_text(encoding="utf-8")
        listing.write_text(text.replace(self.build.as_posix() + "/good-", folder.as_posix() + "/good-"), encoding="utf-8")
        self.refused(*folder.iterdir())

    def test_a_folder_without_the_marker_is_refused_and_nothing_else_is_deleted(self):
        for place in ("test-home/zed", "Testing/run"):
            with self.subTest(folder=place):
                self.tests(good="PASS   : P::good()", zed="PASS   : P::zed()")
                mine, settings = self.build / place / "mine.txt", self.build / "test-home" / "good" / "config" / "old.json"
                mine.parent.mkdir(parents=True, exist_ok=True)
                for path in (mine, settings):
                    path.write_text("keep", encoding="utf-8")
                (mine.parent / ctest_report.MARKER).unlink(missing_ok=True)
                self.refused(mine, settings)
                shutil.rmtree(self.build / place)

    def test_a_link_inside_a_deleted_folder_is_removed_but_not_followed(self):
        self.tests(good="PASS   : P::good()")
        folder, link = self.outside(), self.build / "test-home" / "good" / "config" / "link"
        link_folder(link, folder)
        code, output = self.run_suite()
        self.assertEqual(code, 0, output)
        self.assertFalse(os.path.lexists(link))
        self.assertEqual(len(list(folder.iterdir())), 4)

    def swapped(self, place, function):
        """Run with `place` swapped for a link to a look-alike outside, right before `function` is called on it."""
        real, swaps = getattr(ctest_report, function), []

        def hook(path, *rest):
            if not swaps and str(path).startswith(place.name):
                swaps.append(path)
                if place.exists():
                    os.rename(place, self.build / "moved-away")
                link_folder(place, self.build.parent / "outside")
            return real(path, *rest)
        options = mock.Mock(build_dir=str(self.build), config=None, opt_in="auto", jobs=3, retry_failed=False, title="T")
        with mock.patch.object(ctest_report, function, hook), mock.patch.object(tempfile, "tempdir", str(self.temp)):
            with contextlib.redirect_stdout(io.StringIO()), self.assertRaises(ctest_report.Refused):
                ctest_report.run(options, ["-Q"])
        self.assertEqual(len(swaps), 1, "the swap never happened")

    def test_a_folder_swapped_for_a_link_after_the_check_is_not_followed(self):
        for name, below in (("test-home", "good"), ("Testing", "run"), ("Testing", "Temporary")):
            for function in ("set_aside", "remove_tree"):  # before the rename, and between the second check and the delete
                with self.subTest(folder=name, below=below, before=function):
                    self.tests(good="PASS   : P::good()")
                    code, output = self.run_suite()
                    self.assertEqual(code, 0, output)
                    folder = self.outside(below)
                    self.swapped(self.build / name, function)
                    kept = {path.name: path.read_text(encoding="utf-8") for path in folder.iterdir()}
                    self.assertEqual(kept, dict.fromkeys(("keep.txt", ctest_report.MARKER, "LastTest.log", "good-results.txt"), "keep"))
                    shutil.rmtree(self.build)  # removes a link in it, without following it
                    self.build.mkdir()
                    shutil.rmtree(self.build.parent / "outside")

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

    def test_a_swapped_build_directory_or_parent_is_not_followed(self):
        """Right before a step, the folder is swapped for a link to a look-alike. Windows must refuse the swap."""
        def fill(folder):
            for name in ("test-home/good/x", "Testing/run/x", "Testing/Temporary/LastTest.log", "good-results.txt",
                         f"test-home/good/{ctest_report.MARKER}", f"Testing/run/{ctest_report.MARKER}"):
                (folder / name).parent.mkdir(parents=True, exist_ok=True)
                (folder / name).write_text("keep", encoding="utf-8")

        def files(folder):
            return {path.relative_to(folder): path.read_text(encoding="utf-8") for path in folder.rglob("*") if path.is_file()}
        # The fourth rename gives Testing its name back; after it only the result file is left to delete.
        steps = (("check_owned", 1), ("set_aside", 1), ("remove_tree", 1), ("rename", 4))
        for number, (level, (function, call)) in enumerate((level, step) for level in ("build", "above") for step in steps):
            with self.subTest(swapped=level, before=function):
                root = self.temp / str(number)
                build, outside = root / "above" / "build", root / "outside"
                place = build if level == "build" else build.parent
                fill(build)
                fill(outside if level == "build" else outside / "build")
                before, real, calls, swapped = files(outside), getattr(ctest_report, function), [], []

                def hook(*arguments):
                    calls.append(arguments)
                    if len(calls) == call:
                        try:
                            os.rename(place, root / "moved-away")
                            link_folder(place, outside)
                            swapped.append(place)
                        except PermissionError:
                            pass
                    return real(*arguments)
                with mock.patch.object(ctest_report, function, hook):
                    ctest_report.clear(build, [Path("test-home/good")], [Path("Testing/Temporary/LastTest.log"),
                                       Path("good-results.txt")], [Path("Testing/run")])
                self.assertGreaterEqual(len(calls), call)
                self.assertEqual(bool(swapped), os.name != "nt")
                self.assertEqual(files(outside), before)
                self.assertFalse(((root / "moved-away" if swapped and level == "build" else build if not swapped
                                   else root / "moved-away" / "build") / "good-results.txt").exists())

    def test_remove_tree_refuses_a_link_itself(self):
        folder, link = self.outside(), self.build / "link"
        link_folder(link, folder)
        with self.assertRaises(OSError):
            ctest_report.remove_tree(link)
        self.assertEqual(len(list(folder.iterdir())), 4)

    def test_an_old_result_is_no_evidence(self):
        self.tests(copy_move="silent")
        name = OptIn.NAME
        (self.build / "copy_move-results.txt").write_text(f"PASS   : {name}()\n", encoding="utf-8")
        code, output = self.run_suite(ctest=["-R", "copy_move"], variables={"GLANCELOT_CROSS_VOLUME_DIR": "x"})
        self.assertEqual(code, 1, output)
        self.assertIn(f"- `copy_move` {name}: skipped (no result was recorded [GLANCELOT_CROSS_VOLUME_DIR is set])", output)

    def test_a_skipped_opt_in_test_decides_the_exit_code(self):
        self.tests(copy_move=f"SKIP   : {OptIn.NAME}() Set GLANCELOT_CROSS_VOLUME_DIR", other="PASS   : P::good()")
        code, output = self.run_suite()
        self.assertEqual(code, 0, output)
        self.assertIn(f"{OptIn.NAME}: not run here (covered by the hosted viewer job; GLANCELOT_CROSS_VOLUME_DIR is not set)", output)
        code, output = self.run_suite(variables={"GLANCELOT_CROSS_VOLUME_DIR": "x"})
        self.assertEqual(code, 1, output)
        code, output = self.run_suite("--opt-in", "require")
        self.assertEqual(code, 1, output)
        code, output = self.run_suite("--opt-in", "require", ctest=["-R", "other"])  # a filtered run on purpose; the
        self.assertIn("1 not selected", output)                                      # other two aren't in this list


if __name__ == "__main__":
    unittest.main()
