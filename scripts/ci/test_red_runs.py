#!/usr/bin/env python3
"""Self-test for red_runs.py and docs/RED-RUNS.yaml. Run: python scripts/ci/test_red_runs.py"""
import contextlib
import io
import json
import os
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import red_runs  # noqa: E402

HEAD = "a" * 40
ENTRY = {"id": "early", "match": "ATests::early.*elapsed", "example": "test ATests::early: elapsed", "cause": "c", "lesson": "l",
         "fix": "f", "fixed_in": "b" * 40}


def red(*found, key="1:1", head=HEAD):
    return {"key": key, "name": "claude/a", "tested": [head], "at": "", "where": "url", "jobs": [("viewer", list(found))]}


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

    def test_output_with_the_number_of_its_test(self):
        # ctest -V, as the Windows machine runs it: the output comes before the line that says how the program ended.
        start, end = "      Start 101: a_ui\n", "13/14 Test #101: a_ui ....***Failed  188.24 sec\n"
        late = "101: FAIL!  : ATests::late(row 1) no\n"
        before = "      Start 7: b_tool\n1/14 Test   #7: b_tool ....***Failed  1 sec\n"
        self.assertEqual(red_runs.failures(start + late + end), ["test ATests::late: (row 1) no"])
        self.assertEqual(red_runs.failures(before + start + late + end), ["test ATests::late: (row 1) no", "test b_tool: Failed"])
        self.assertEqual(red_runs.failures(start + late), ["test ATests::late: (row 1) no"])     # the log was cut off
        self.assertEqual(red_runs.failures(late), ["test ATests::late: (row 1) no"])
        self.assertEqual(red_runs.failures(start + late + "13/14 Test #101: a_ui ....   Passed    1 sec\n"), [])    # on purpose
        two = start + "      Start 7: b_ui\n7: FAIL!  : BTests::early() no\n" + late + end + "14/14 Test   #7: b_ui ....***Failed  1 sec\n"
        self.assertEqual(red_runs.failures(two), ["test ATests::late: (row 1) no", "test BTests::early: no"])

    def test_why_the_recovery_process_failed(self):
        said = "Recovery process verification FAILED: No actual software device evidence: rhi={'backend': 3}; evidence: /build/run-1\n"
        reason = ["test recovery_process: Recovery process verification FAILED: No actual software device evidence: rhi={'backend': 3}"]
        ended = "2/2 Test #48: recovery_process ....***Failed    8.94 sec\n"
        self.assertEqual(red_runs.failures("    Start 48: recovery_process\n48: " + said + ended), reason)
        self.assertEqual(red_runs.failures(ended + said), reason)
        self.assertEqual(red_runs.failures(ended.replace("Failed", "Timeout")), ["test recovery_process: Timeout"])

    def test_a_program_without_a_named_test(self):
        self.assertEqual(red_runs.failures("1/2 Test #1: a_tool ...***Failed 1 sec\n"), ["test a_tool: Failed"])
        both = "FAIL!  : ATests::late() no\n1/2 Test #1: a_ui ...***Timeout 300 sec\n"
        self.assertEqual(red_runs.failures(both), ["test ATests::late: no", "test a_ui: Timeout"])

    def test_a_second_failure_does_not_hide(self):
        logs = {"##[error]a.yml: lead-owned\n##[error]4701 changed lines is over 3000\n": ["rule check: a.yml: lead-owned", "rule check: 4701 changed lines is over 3000"],
                "FAIL!  : ATests::late(a) one\nFAIL!  : ATests::late(b) two\nFAIL!  : ATests::late(b) two\n": ["test ATests::late: (a) one", "test ATests::late: (b) two"],
                "a.cpp:1:1: error: one\na.cpp:9:1: error: two\n": ["compile a.cpp: one", "compile a.cpp: two"],
                "FAIL!  : ATests::t10() no 1\nFAIL!  : ATests::t100() no 2\nFAIL!  : ATests::t10() no 3\n": ["test ATests::t10: no 1", "test ATests::t100: no 2"]}
        for log, expected in logs.items():
            self.assertEqual(red_runs.failures(log), expected)

    def test_a_crashed_program_beside_a_named_failure(self):
        named = "1/3 Test #1: a_ui ...***Failed 9 sec\nFAIL!  : ATests::late() no\n"
        others = "2/3 Test #2: b_tool ...***Failed 1 sec\n3/3 Test #3: c_ui ....Subprocess aborted***Exception:  31.42 sec\n4/4 Test #4: d ... Passed 1 sec\n"
        self.assertEqual(red_runs.failures(named + others), ["test ATests::late: no", "test b_tool: Failed", "test c_ui: Exception"])
        crash = "1/2 Test #1: a_ui ....***Exception: SegFault 9 sec\nFAIL!  : ATests::late() no\n"
        repeat = "1/1 Test #1: a_ui ....***Failed 9 sec\nFAIL!  : ATests::late() no\n"
        self.assertEqual(red_runs.failures(crash + repeat), ["test ATests::late: no", "test a_ui: Exception"])
        self.assertEqual(red_runs.failures(repeat + crash), ["test ATests::late: no", "test a_ui: Exception"])
        self.assertEqual(red_runs.failures("##[error]a_ui: ATests::late()\n##[error]b_tool\n"), ["test ATests::late:", "test b_tool: Failed"])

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
    def sort(self, runs, contains=False):
        with mock.patch.object(red_runs, "contains", return_value=contains):
            return red_runs.sort_runs(runs, [ENTRY, {**ENTRY, "id": "draft", "match": "^rule check: draft", "expected": True}])

    def test_known_new_and_back(self):
        listed, unlisted = "test ATests::early: elapsed 5", "test ATests::early: another reason"
        for failure, contains, state in ((listed, False, "known"), (listed, None, "UNCLEAR"), (listed, True, "CAME BACK"), (unlisted, True, "NEW")):
            groups, settled = self.sort([red(failure)], contains)
            self.assertEqual([s for s, _ in groups], [state])
            self.assertEqual(settled, ["1:1"] if state == "known" else [])     # shown again until it is traced
        self.assertEqual(self.sort([red(listed, unlisted)])[1], [])
        self.assertEqual(self.sort([red(unlisted, listed)])[1], [])

    def test_one_bad_binding_is_one_cause(self):
        groups, _ = self.sort([red(*(f"test ATests::t{n}: 'warnings.isEmpty()' (ui/Main.qml:9: ReferenceError: width is not defined" for n in "abc"))])
        self.assertEqual(len(groups), 1)

    def test_a_log_without_a_reason_is_new(self):
        self.assertEqual([state for state, _ in self.sort([red()])[0]], ["NEW"])

    def test_by_design(self):
        self.assertEqual([state for state, _ in self.sort([red("rule check: draft: x")])[0]], ["expected"])

    def test_one_cause_once(self):
        groups, _ = self.sort([red("test ATests::late: (a) after 5 ms", key="1:1"), red("test ATests::late:", key="2:1"),
                               red("rule check: 12 files", key="3:1"), red("rule check: 14 files", key="4:1")])
        self.assertEqual([len(hits) for hits in groups.values()], [2, 2])


class GitHub(unittest.TestCase):
    LOG = f"HEAD is now at 1234567 Merge {HEAD} into {'c' * 40}\nFAIL!  : ATests::late() no\n"

    def listed(self, **changes):
        return {"databaseId": 1, "attempt": 1, "conclusion": "failure", "workflowName": "w", "headBranch": "claude/a", "headSha": HEAD,
                "createdAt": "", "url": "url", **changes}

    def test_which_attempts_are_read(self):
        cases = ((dict(), ["1:1"]), (dict(conclusion="cancelled"), ["1:1"]), (dict(conclusion="timed_out"), ["1:1"]), (dict(conclusion="startup_failure"), ["1:1"]),
                 (dict(conclusion="success"), []), (dict(conclusion=""), []), (dict(conclusion="success", attempt=3), ["1:1", "1:2"]),
                 (dict(headBranch="skills-sync/main"), []))
        for changes, keys in cases:
            self.assertEqual([a["key"] for a in red_runs.attempts([self.listed(**changes)], set())], keys)
        self.assertEqual([a["key"] for a in red_runs.attempts([self.listed(attempt=2)], {"1:1"})], ["1:2"])

    def test_ci_ok_counts_only_alone(self):
        def names(conclusion, *jobs):
            data = json.dumps({"jobs": [{"name": name, "conclusion": result} for name, result in jobs]})
            with mock.patch.object(red_runs, "run", return_value=mock.Mock(stdout=data)):
                return [job["name"] for job in red_runs.red_jobs({"run": self.listed(), "number": 1, "conclusion": conclusion})]
        ok = ("ci-ok", "failure")
        self.assertEqual(names("failure", ok), ["ci-ok"])
        self.assertEqual(names("failure", ok, ("viewer", "failure"), ("core", "success")), ["viewer"])
        self.assertEqual(names("cancelled", ok, ("viewer", "cancelled")), [])
        self.assertEqual(names("cancelled", ok, ("viewer", "timed_out")), ["viewer"])

    def test_a_job_that_was_cancelled_after_a_failure(self):
        job = {"name": "viewer", "id": 1, "conclusion": "cancelled", "started_at": "2026-12-25T10:00:00Z"}
        for end, logs in (("2026-12-25T10:20:00Z", 1), ("2026-12-25T10:01:00Z", 0), (None, 0)):
            data = json.dumps({"jobs": [{**job, "completed_at": end}, {"name": "ci-ok", "conclusion": "failure"}]})
            with mock.patch.object(red_runs, "run", return_value=mock.Mock(stdout=data)):
                jobs = red_runs.red_jobs({"run": self.listed(), "number": 1, "conclusion": "cancelled"})
            self.assertEqual(len(jobs), logs)
        cases = (("cancelled", self.LOG, [("viewer", ["test ATests::late: no"])]), ("cancelled", "context canceled\n", []),
                 ("failure", "context canceled\n", [("run", [])]))     # a failed run always has something to show
        for conclusion, log, expected in cases:
            with mock.patch.object(red_runs, "red_jobs", return_value=[{**job, "cut": True}]), mock.patch.object(red_runs, "job_log", return_value=(log, True)):
                self.assertEqual(red_runs.read_attempt({"key": "1:1", "run": self.listed(), "number": 1, "conclusion": conclusion})["jobs"], expected)

    def test_reading_an_attempt(self):
        def read(conclusion, jobs, log=(self.LOG, True)):
            with mock.patch.object(red_runs, "red_jobs", return_value=jobs), mock.patch.object(red_runs, "job_log", return_value=log):
                return red_runs.read_attempt({"key": "1:1", "run": self.listed(), "number": 1, "conclusion": conclusion})
        viewer = [{"name": "viewer", "id": 1}]
        self.assertEqual(read("failure", viewer)["tested"], [HEAD, "c" * 40])
        self.assertEqual(read("failure", viewer)["jobs"], [("viewer", ["test ATests::late: no"])])
        self.assertIn("unexplained log: the download failed", read("failure", viewer, (self.LOG, False))["jobs"][0][1])
        self.assertEqual(read("startup_failure", [])["jobs"], [("run", [])])
        self.assertEqual(read("cancelled", [])["jobs"], [])

    def test_exit_code_and_memory(self):
        with tempfile.TemporaryDirectory() as folder:
            memory = Path(folder, "glancelot-red-runs.json")
            for failure, code, kept in (("test ATests::late: no", 3, []), ("test ATests::early: elapsed", 0, ["1:1"])):
                with mock.patch.object(red_runs, "run", return_value=mock.Mock(stdout=folder)), mock.patch.object(red_runs, "load", return_value=[ENTRY]), \
                        mock.patch.object(red_runs, "contains", return_value=False), mock.patch.object(red_runs, "github_runs", return_value=[red(failure)]) as read, \
                        contextlib.redirect_stdout(io.StringIO()):
                    self.assertEqual(red_runs.main([]), code)
                    self.assertEqual(json.loads(memory.read_text(encoding="utf-8")), kept)
            with mock.patch.object(red_runs, "run", return_value=mock.Mock(stdout=folder)), mock.patch.object(red_runs, "github_runs", return_value=[]) as read, \
                    contextlib.redirect_stdout(io.StringIO()):
                red_runs.main([])
                self.assertEqual(read.call_args.args[1], {"1:1"})
                red_runs.main(["--all"])
                self.assertEqual(read.call_args.args[1], set())


class Commits(unittest.TestCase):
    def test_contains(self):
        with tempfile.TemporaryDirectory() as folder:
            def git(*command):
                return subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@example.com", "-C", folder, *command], check=True, capture_output=True, text=True).stdout.strip()
            git("init", "-q")
            shas = []
            for name in ("before", "fix", "after"):
                git("commit", "-q", "--allow-empty", "-m", name)
                shas.append(git("rev-parse", "HEAD"))
            before, fix, after = shas
            real = subprocess.run
            with mock.patch.object(red_runs.subprocess, "run", side_effect=lambda command, **more: real(command, cwd=folder, **more)) as started:
                self.assertIs(red_runs.contains([before], fix), False)
                self.assertIs(red_runs.contains([after], fix), True)
                self.assertIs(red_runs.contains([before, after], fix), True)    # an old branch, tested with a main that has the fix
                self.assertIsNone(red_runs.contains([before, HEAD], fix))
                self.assertIsNone(red_runs.contains([], fix))
                self.assertIn(["git", "fetch", "-q", "origin", HEAD], [list(call.args[0]) for call in started.call_args_list])
                self.assertIsNone(red_runs.contains([after], "d" * 40))


class LogFiles(unittest.TestCase):
    def test_which_files_are_red(self):
        with tempfile.TemporaryDirectory() as folder:
            for name, text in {"passed": "100% tests passed\nTT EXIT 0", "running": "building", "stopped": "LT EXIT 130", "broken": f"{HEAD}\nTT EXIT 91",
                               "built": "built in 373 s\nno test matches\nTT EXIT 93", "no-image": "no test matches\nTT EXIT 93",
                               "no-list": "built in 373 s\nTT EXIT 93", "no-build": "built in 3 s\nno test matches\nTT EXIT 95",
                               "red": "FAIL!  : ATests::late() no\n"}.items():
                Path(folder, name + ".log").write_text(text, encoding="utf-8")
            files = [os.path.join(folder, name) for name in sorted(os.listdir(folder))]
            found = {r["name"]: r for r in red_runs.file_runs(files, set())}
            self.assertEqual(sorted(found), ["broken", "no-build", "no-image", "no-list", "red"])
            self.assertEqual(found["broken"]["tested"], [HEAD])
            self.assertEqual(list(red_runs.file_runs(files, {r["key"] for r in found.values()})), [])
            old = time.time() - 4 * 3600
            for name in files:
                os.utime(name, (old, old))
            self.assertIn("running", {r["name"] for r in red_runs.file_runs(files, set())})     # it has said nothing for hours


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
