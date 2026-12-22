#!/usr/bin/env python3
"""Unit tests for ctest_report.py. Run from the repository root: python3 scripts/ci/test_ctest_report.py"""
import sys
import tempfile
import unittest
from pathlib import Path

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
        self.assertIn("3 tests, 1 failed, 1 passed only on a retry.", lines)

    def test_dashed_result_file_names_match(self):
        root = self.build(results={"fs-watch-budget-results.txt": "FAIL!  : B::gap() slow\n"})
        self.assertEqual(ctest_report.functions_for("fs_watch_budget", ctest_report.failed_functions(root)),
                         ["B::gap()"])

    def test_a_test_that_never_started_is_failed(self):
        root = self.build()
        (root / "Testing" / "Temporary" / "LastTestsFailed.log").write_text("3:folder_grid\n4:gone\n", encoding="utf-8")
        lines, annotations = ctest_report.report(root, "Viewer")
        self.assertIn("::error title=Test failed::gone", annotations)
        self.assertIn("4 tests, 2 failed, 1 passed only on a retry.", lines)

    def test_an_advisory_budget_miss_is_a_warning(self):
        root = self.build(results={"cache-results.txt":
                                   "QWARN  : C::t() BUDGET-ADVISORY c.cpp:9: missed ms<5 (timing budget)\n"})
        _, annotations = ctest_report.report(root, "Viewer")
        self.assertIn("::warning title=Timing budget missed::cache: c.cpp:9: missed ms<5 (timing budget)", annotations)

    def test_a_missing_log_is_reported_not_raised(self):
        lines, annotations = ctest_report.report(Path(self.tmp.name), "Viewer")
        self.assertTrue(any("ctest did not run" in line for line in lines))
        self.assertEqual(annotations, [])


if __name__ == "__main__":
    unittest.main()
