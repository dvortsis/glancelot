#!/usr/bin/env python3
"""Self-test for red_runs.py and docs/RED-RUNS.yaml. Run: python scripts/ci/test_red_runs.py"""
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import red_runs  # noqa: E402

HEAD = "a" * 40
ENTRY = {"id": "early", "match": "ATests::early.*elapsed", "example": "test ATests::early: elapsed", "cause": "c", "lesson": "l",
         "fix": "f", "fixed_in": "b" * 40}


def red(*found, key="1:1", head=HEAD):
    return {"key": key, "name": "claude/a", "head": head, "at": "", "where": "url", "jobs": [("viewer", list(found))]}


class Failures(unittest.TestCase):
    def test_github_log(self):
        log = ("\ufeff2026-12-25T17:24:03.1Z \x1b[31mFAIL!  : ATests::late(row 1) 'x' returned FALSE. (after 2898 ms)\x1b[0m\n"
               "2026-12-25T17:24:03.1Z  12/101 Test  #12: a_ui .......................***Failed  331.54 sec\n"
               "2026-12-25T17:24:03.1Z ##[error]a_ui: ATests::late(row 1)\n"
               "2026-12-25T17:24:03.1Z ##[error]Process completed with exit code 8.\n")
        self.assertEqual(red_runs.failures(log), ["test ATests::late: (row 1) 'x' returned FALSE. (after 2898 ms)"])

    def test_names_from_the_report_alone(self):
        self.assertEqual(red_runs.failures("##[error]a_ui: ATests::late(), ATests::other(x)\n"), ["test ATests::late:", "test ATests::other:"])

    def test_docker_log(self):
        log = "#31 1417.5 85/96 Test #85: a_ui ....***Failed 26.38 sec\n#31 1417.6 FAIL!  : ATests::late() Compared values are not the same\n"
        self.assertEqual(red_runs.failures(log), ["test ATests::late: Compared values are not the same"])

    def test_a_program_without_a_named_test(self):
        self.assertEqual(red_runs.failures("1/2 Test #1: a_tool ...***Failed 1 sec\n"), ["test a_tool: Failed"])
        both = "FAIL!  : ATests::late() no\n1/2 Test #1: a_ui ...***Timeout 300 sec\n"
        self.assertEqual(red_runs.failures(both), ["test ATests::late: no", "test a_ui: Timeout"])

    def test_builds_rules_and_machines(self):
        cases = {"/src/tests/a.cpp:173:30: error: no matching function": "compile a.cpp: no matching function",
                 r"D:\a\tests\a.cpp(18,33): error C2664: cannot convert [x]": "compile a.cpp: C2664: cannot convert [x]",
                 "a.obj : error LNK2019: unresolved": "link program: error LNK2019: unresolved",
                 "CMake Error at cmake/A.cmake:3 (message):": "cmake cmake/A.cmake: (message):",
                 "##[error]a.yml: lead-owned": "rule check: a.yml: lead-owned",
                 "##[error]The runner has received a shutdown signal.": "machine runner: The runner has received a shutdown signal."}
        for line, failure in cases.items():
            self.assertEqual(red_runs.failures(line + "\n"), [failure])
        self.assertEqual(red_runs.failures("PASS   : ATests::late()\n##[error]The operation was canceled.\n"), [])


class Sorting(unittest.TestCase):
    def sort(self, runs, contains=None):
        with mock.patch.object(red_runs, "contains", return_value=contains):
            return red_runs.sort_runs(runs, [ENTRY, {**ENTRY, "id": "draft", "match": "^rule check: draft", "expected": True}])

    def test_known_new_and_back(self):
        listed, unlisted = "test ATests::early: elapsed 5", "test ATests::early: another reason"
        for failure, contains, state in ((listed, False, "known"), (listed, None, "known"), (listed, True, "CAME BACK"), (unlisted, True, "NEW")):
            groups, settled = self.sort([red(failure)], contains)
            self.assertEqual([s for s, _ in groups], [state])
            self.assertEqual(settled, ["1:1"] if state == "known" else [])     # shown again until it is traced

    def test_a_log_without_a_reason_is_new(self):
        self.assertEqual([state for state, _ in self.sort([red()])[0]], ["NEW"])

    def test_by_design(self):
        self.assertEqual([state for state, _ in self.sort([red("rule check: draft: x")])[0]], ["expected"])

    def test_one_cause_once(self):
        groups, _ = self.sort([red("test ATests::late: (a) after 5 ms", key="1:1"), red("test ATests::late:", key="2:1"),
                               red("rule check: 12 files", key="3:1"), red("rule check: 14 files", key="4:1")])
        self.assertEqual([len(hits) for hits in groups.values()], [2, 2])

    def test_ci_ok_counts_only_alone(self):
        jobs = '{"jobs": [{"name": "ci-ok", "conclusion": "failure"}%s]}'
        for extra, names in (("", ["ci-ok"]), (', {"name": "viewer", "conclusion": "failure"}, {"name": "core", "conclusion": "success"}', ["viewer"])):
            with mock.patch.object(red_runs, "run", return_value=mock.Mock(stdout=jobs % extra)):
                self.assertEqual([job["name"] for job in red_runs.red_jobs({"databaseId": 1})], names)


class LogFiles(unittest.TestCase):
    def test_which_files_are_red(self):
        with tempfile.TemporaryDirectory() as folder:
            for name, text in {"passed": "100% tests passed\nTT EXIT 0", "running": "building", "stopped": "LT EXIT 130", "broken": f"{HEAD}\nTT EXIT 91",
                               "red": "FAIL!  : ATests::late() no\n"}.items():
                Path(folder, name + ".log").write_text(text, encoding="utf-8")
            files = [os.path.join(folder, name) for name in sorted(os.listdir(folder))]
            found = {r["name"]: r for r in red_runs.file_runs(files, set())}
            self.assertEqual(sorted(found), ["broken", "red"])
            self.assertEqual(found["broken"]["head"], HEAD)
            self.assertEqual(list(red_runs.file_runs(files, {r["key"] for r in found.values()})), [])


class List(unittest.TestCase):
    def test_the_list(self):
        entries = red_runs.load()
        for entry in entries:
            self.assertIs(red_runs.known(entry["example"], entries), entry, f"{entry['id']}: an earlier entry takes its example")
            self.assertTrue(all(str(entry[field]).strip() for field in red_runs.FIELDS), entry["id"])

    def test_a_wrong_entry_is_refused(self):
        for change in ({"match": "something else"}, {"unknown": 1}):
            with tempfile.TemporaryDirectory() as folder:
                path = Path(folder, "list.yaml")
                path.write_text(red_runs.yaml.safe_dump({"causes": [{**ENTRY, **change}]}), encoding="utf-8")
                with self.assertRaises(ValueError):
                    red_runs.load(path)


if __name__ == "__main__":
    unittest.main()
