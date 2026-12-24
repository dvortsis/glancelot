#!/usr/bin/env python3
"""Unit tests for milestone_check.py. Run from the repository root: python3 scripts/ci/test_milestone_check.py"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import milestone_check  # noqa: E402

REQUIREMENTS = """| ID | Requirement | Phase | Acceptance |
| --- | --- | --- | --- |
| AA-01 | Tree | M2.1 NEXT: core tree; M3: favorites | x |
| AA-02 | Loop | M2 | x |
| AA-03 | Compare | M4 | x |
| AA-04 | Later | E1 | x |
"""
TRACKED = {"tests/a.cpp", "docs/verification/b.md"}
GOOD = {
    "M2.1": "| AA-01 | Core tree | verified | `tests/a.cpp`: `lazy` |\n",
    "M3": "| AA-01 | Favorites | partial | None. Missing: a test |\n| AA-02 | All | verified | `docs/verification/b.md` |\n",
}


class Phases(unittest.TestCase):
    def test_phase_forms_in_requirements(self):
        for phase, due in {
            "M2": {"M3"}, "M2.1": {"M2.1"}, "M2.1 NEXT: core tree; M3: favorites": {"M2.1", "M3"},
            "M2-M3": {"M3"}, "M1-M6": {"M3", "M4", "1.0"}, "M3-M5": {"M3", "M4", "1.0"}, "M2; tune M3": {"M3"},
            "M0 proof; M4": {"M3", "M4"}, "ICO M5 (in 1.0); ICNS E3": {"1.0"}, "M6 gate": {"1.0"},
            "M0 baseline; 1.0 measured report; 1.x gate": {"M3", "1.0"},
            "1.x conditional per platform; 1.0 keeps the reference": {"1.0"},
            "1.x": set(), "E2 conditional by decoder": set(), "1.x stills; E2 sequences": set(),
        }.items():
            self.assertEqual(milestone_check.due_in(phase), due, phase)

    def test_ranges_are_read_in_full(self):
        for phase, due in {
            "M2.1-M4": {"M2.1", "M3", "M4"}, "M3 to M5": {"M3", "M4", "1.0"}, "M3 through M4": {"M3", "M4"},
            "M3 \u2013 M5": {"M3", "M4", "1.0"}, "M3\u2014M5": {"M3", "M4", "1.0"}, "M2-M2.1": {"M2.1", "M3"},
            "M3-1.0": {"M3", "M4", "1.0"}, "M4 to 1.0": {"M4", "1.0"}, "M0 proof; M2.1-M4 rest": {"M2.1", "M3", "M4"},
            "E1-E3": set(),
        }.items():
            self.assertEqual(milestone_check.due_in(phase), due, phase)

    def test_lists_are_read_in_full(self):
        for phase in ("M3, M4", "M3/M4", "M3 and M4", "M3 & M4", "M3, and M4"):
            self.assertEqual(milestone_check.due_in(phase), {"M3", "M4"}, phase)

    def test_a_dash_or_to_that_makes_no_range(self):
        for phase in ("moved to M4", "M4 keeps the always-on-top part", "M4 subset via FS-01", "M4 - the rest"):
            self.assertEqual(milestone_check.due_in(phase), {"M4"}, phase)

    def test_unreadable_phases(self):
        for phase in ("", "soon", "M3.7", "M7", "M10", "m4", "M3; M10"):
            self.assertIsNone(milestone_check.due_in(phase), phase)

    def test_a_range_that_cannot_be_read_in_full_is_an_error(self):
        for phase in ("M3-M4.1", "M3-M10", "M3-5", "M3 to 5", "M3, 4", "M3+", "M3 or later", "M3 onwards", "up to M4",
                      "M3 up to M5", "M3 until M5", "M3..M5", "M2-M3-M4", "M5-M3", "M5-M3; 1.x", "M3-E2", "M3 to 1.x",
                      "M3 basic M4 full"):
            self.assertIsNone(milestone_check.due_in(phase), phase)


class Check(unittest.TestCase):
    def problems(self, through="M3", **changes):
        records = {**GOOD, **{key.replace("M21", "M2.1"): value for key, value in changes.items()}}
        return milestone_check.check(REQUIREMENTS, records, TRACKED, through)

    def test_complete_records_print_nothing(self):
        self.assertEqual(self.problems(), [])

    def test_later_records_are_missing_without_through(self):
        self.assertEqual(self.problems(through="1.0"), ["MILESTONE-M4.md: AA-03: no status line"])

    def test_a_split_row_needs_a_line_in_each_record(self):
        only_loop = GOOD["M3"].splitlines()[1]
        self.assertEqual(self.problems(M3=only_loop), ["MILESTONE-M3.md: AA-01: no status line"])

    def test_evidence_must_be_tracked_with_exact_case(self):
        for path in ("tests/gone.cpp", "tests/A.cpp"):
            self.assertEqual(self.problems(M21=f"| AA-01 | Core tree | verified | `{path}` |"),
                             [f"MILESTONE-M2.1.md: AA-01: evidence path does not exist: {path}"])

    def test_verified_needs_a_path(self):
        self.assertEqual(self.problems(M21="| AA-01 | Core tree | verified | `lazy` passes |"),
                         ["MILESTONE-M2.1.md: AA-01: verified without an evidence path"])

    def test_duplicate_unknown_and_malformed_lines(self):
        self.assertEqual(self.problems(M21=GOOD["M2.1"] * 2), ["MILESTONE-M2.1.md: AA-01: more than one status line"])
        self.assertEqual(self.problems(M21=GOOD["M2.1"] + "| ZZ-09 | x | partial | x |"),
                         ["MILESTONE-M2.1.md: ZZ-09: not in REQUIREMENTS.md"])
        for bad in ("| AA-01 | Core tree | done | `tests/a.cpp` |", "| AA-01 | verified | `tests/a.cpp` |"):
            self.assertEqual(len(self.problems(M21=bad)), 1, bad)

    def test_a_requirement_listed_twice(self):
        first, later = "| AA-03 | Compare | M4 | x |\n", "| AA-03 | Compare | 1.x | x |\n"
        twice, missing = "REQUIREMENTS.md: AA-03: listed more than once", "MILESTONE-M4.md: AA-03: no status line"
        for text in (first + later, later + first):
            self.assertEqual(milestone_check.check(text, {}, TRACKED, "M4"), [twice, missing], text)
        line = {"M4": "| AA-03 | All | verified | `tests/a.cpp` |"}
        self.assertEqual(milestone_check.check(first * 2, line, TRACKED, "M4"), [twice])

    def test_a_half_read_range_is_reported(self):
        text = "| AA-03 | Compare | M3-5 | x |"
        self.assertEqual(milestone_check.check(text, {}, TRACKED, "M2.1"),
                         ["REQUIREMENTS.md: AA-03: the phase cannot be read"])

    def test_requirements_that_cannot_be_read(self):
        self.assertEqual(milestone_check.check("", {}, set(), "M3"), ["REQUIREMENTS.md: no requirement rows found"])
        self.assertEqual(milestone_check.check("| AA-01 | Tree | soon | x |", {}, set(), "M3"),
                         ["REQUIREMENTS.md: AA-01: the phase cannot be read"])


if __name__ == "__main__":
    unittest.main()
