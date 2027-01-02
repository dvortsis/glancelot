#!/usr/bin/env python3
"""Compare the milestone records with docs/REQUIREMENTS.md (audit F-104).

A record is docs/milestones/MILESTONE-<M2.1|M3|M4|1.0>.md. Its status lines are table rows that start with one
requirement ID, then the clause, the status and the evidence:

    | UX-03 | Core tree | verified | `tests/folder_tree_tests.cpp`: `lazyListingExpandsOneLevelAtATime` |

A requirement row needs a line in the record of every milestone its phase names. A range (`M3-M5` or `M3 to M5`) counts
for each milestone in it, except that M2.1 is due only where it is named. M0 to M2 have no record of their own, so they
are due in M3's; M5 and M6 are due in the 1.0 record. Rows whose phase names only 1.x or E1 to E3 need none. Clauses of
a phase are separated by semicolons. A range or list that this script can't read in full is an error, never read in
part. In the evidence, a name in backticks that contains a slash is a path.

Prints one line for each problem, and nothing when there is none:

- a requirement with no status line in a record where it is due, or with two in the same record;
- a verified line without a path, and any evidence path that Git does not track (compared with exact case);
- a status other than verified, partial or unverified, an unknown requirement ID, a phase that cannot be read;
- a requirement ID that REQUIREMENTS.md lists more than once.

Exit code 1 if anything was printed. Without --through every record is checked, so the output is not empty until the
1.0 record exists. Usage: python scripts/ci/milestone_check.py --through M3
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

RECORDS = ["M2.1", "M3", "M4", "1.0"]
STATUSES = {"verified", "partial", "unverified"}
ID = re.compile(r"^\|\s*([A-Z]+-\d+)\s*\|")
# Milestones in order, each with the record it is due in, and the phases that need no record.
MILESTONES = {"M0": "M3", "M1": "M3", "M2": "M3", "M2.1": "M2.1", "M3": "M3", "M4": "M4", "M5": "1.0", "M6": "1.0", "1.0": "1.0"}
LATER = {"1.x", "E1", "E2", "E3"}
# Anything that looks like a phase name, so that an unknown one (M10, M3.7, m4) is seen instead of skipped.
NAME = re.compile(r"\b((?:[ME]\d|1\.[0x])\w*(?:\.\w+)*)", re.I)
DASH = r"[-\u2010-\u2015\u2212]"
RANGE = re.compile(rf"\s*(?:{DASH}|to|through)\s*", re.I)
LIST = re.compile(r"\s*(?:,|/|&|,?\s*and|\(in)\s*", re.I)
# Text around the names that adds milestones without naming them: M3-5, M3+, M3 or later, up to M4.
OPEN = re.compile(rf"^\s*(?:(?:{DASH}|to|through|,|/|&|and)\s*\d|\+)|\b(?:or|and) later\b|\bonwards?\b|\b(?:up to|until|through)\s*$", re.I)
CODE = re.compile(r"`([^`]+)`")


def rows(text):
    """(ID, cells) for every table row that starts with a requirement ID."""
    return [(m.group(1), [c.strip() for c in line.strip().strip("|").split("|")])
            for line in text.splitlines() if (m := ID.match(line))]


def due_in(phase):
    """The records a phase cell names, or None if the cell cannot be read. An empty set means 1.x or E1 to E3 only."""
    due, order, found = set(), list(MILESTONES), False
    for clause in phase.split(";"):
        parts = NAME.split(clause)
        names, between = parts[1::2], parts[2:-1:2]
        if not names:
            continue
        found = True
        ranges = [bool(RANGE.fullmatch(text)) for text in between]
        if (any(name not in MILESTONES and name not in LATER for name in names)
                or OPEN.search(parts[0]) or OPEN.search(parts[-1])
                or any(not ranged and not LIST.fullmatch(text) for ranged, text in zip(ranges, between))
                or any(first and second for first, second in zip(ranges, ranges[1:]))):  # M2-M3-M4
            return None
        due |= {MILESTONES[name] for name in names if name in MILESTONES}
        for start, end, ranged in zip(names, names[1:], ranges):
            if not ranged or (start in LATER and end in LATER):
                continue
            if start in LATER or end in LATER or order.index(start) > order.index(end):
                return None
            inside = order[order.index(start) + 1:order.index(end)]
            due |= {MILESTONES[name] for name in inside if name != "M2.1"}
    return due if found else None


def check(requirements, records, tracked, through="1.0"):
    """List of problems. `records` maps a record name to its text (missing records are left out)."""
    problems, due = [], {}
    for name, cells in rows(requirements):
        records_due = due_in(cells[2]) if len(cells) == 4 else None
        if records_due is None:
            problems.append(f"REQUIREMENTS.md: {name}: the phase cannot be read")
        if name in due:
            problems.append(f"REQUIREMENTS.md: {name}: listed more than once")
        due[name] = due.get(name, set()) | (records_due or set())  # one row can't hide what another one needs
    if not due:
        problems.append("REQUIREMENTS.md: no requirement rows found")
    for record in RECORDS[: RECORDS.index(through) + 1]:
        where, seen = f"MILESTONE-{record}.md", set()
        for name, cells in rows(records.get(record, "")):
            if name not in due:
                problems.append(f"{where}: {name}: not in REQUIREMENTS.md")
            if name in seen:
                problems.append(f"{where}: {name}: more than one status line")
            seen.add(name)
            if len(cells) != 4 or cells[2] not in STATUSES:
                problems.append(f"{where}: {name}: needs four cells with verified, partial or unverified in the third")
                continue
            paths = [code for code in CODE.findall(cells[3]) if "/" in code]
            if cells[2] == "verified" and not paths:
                problems.append(f"{where}: {name}: verified without an evidence path")
            problems += [f"{where}: {name}: evidence path does not exist: {p}" for p in paths if p not in tracked]
        problems += [f"{where}: {name}: no status line" for name in due if record in due[name] and name not in seen]
    return problems


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--through", choices=RECORDS, default="1.0", help="last milestone record to check")
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    args = parser.parse_args()
    tracked = set(subprocess.run(["git", "-C", str(args.root), "ls-files", "-z"], check=True, capture_output=True)
                  .stdout.decode("utf-8").split("\0"))
    records = {}
    for record in RECORDS:
        path = args.root / "docs" / "milestones" / f"MILESTONE-{record}.md"
        if path.is_file():
            records[record] = path.read_text(encoding="utf-8")
    problems = check((args.root / "docs" / "REQUIREMENTS.md").read_text(encoding="utf-8"), records, tracked, args.through)
    for problem in problems:
        print(problem)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
