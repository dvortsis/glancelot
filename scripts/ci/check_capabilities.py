#!/usr/bin/env python3
"""Check that docs/SUPPORTED-CAPABILITIES.md claims exactly the image formats and variants that have a test.

tests/format-fixtures.json lists them. tests/format_fixture_tests.cpp decodes every fixture in it and compares its
extensions with the navigation allowlist; this script compares it with the page's two tables. It runs on every pull
request, because one that changes only documents runs no C++ test. Standard library only.

It reads those two tables and no prose: a format claimed in a sentence, or under another "##" heading, goes unnoticed.
Anything else in the section that may show as a table is an error, and so is anything that may hide one.

Usage: python scripts/ci/check_capabilities.py
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PAGE = "docs/SUPPORTED-CAPABILITIES.md"
LIST = "tests/format-fixtures.json"
SECTION = "## Image formats"
TABLES = {"### Formats and variants": "| Format | Extensions | Variant | Fixture or test |",
          "### Known gaps": "| Format | Variant | What happens | Fixture |"}
KEYS = {"format", "variant", "fixtures", "tests", "extensions", "gap", "system"}


def names_of(entry):
    return sorted(list(entry.get("fixtures", {})) + [test.split(" ")[-1] for test in entry.get("tests", [])])


def list_problems(entries, read):
    """What is wrong with the list itself. `read` gives a source file's text, or None."""
    problems, seen, variants = [], set(), set()
    if not entries:
        problems.append("The list is empty.")
    for entry in entries:
        name = f"{entry.get('format')}, {entry.get('variant')}"
        if not entry.get("format") or not entry.get("variant") or set(entry) - KEYS:
            problems.append(f"{name}: an entry needs a format and a variant, and may hold {sorted(KEYS)}.")
        if name in variants:
            problems.append(f"{name}: listed twice.")
        variants.add(name)
        if not names_of(entry):
            problems.append(f"{name}: no fixture and no test.")
        if "gap" in entry and (not entry["gap"] or not entry.get("fixtures") or entry.get("tests")):
            problems.append(f"{name}: a gap needs a text and fixtures.")
        if "system" in entry and (entry["system"] != "windows" or not entry.get("gap", "").endswith(" on Windows")):
            problems.append(f'{name}: a system is "windows", for a gap whose text ends in "on Windows".')
        fixtures = entry.get("fixtures", {})
        if not isinstance(fixtures, dict) or not all(isinstance(facts, str) and facts for facts in fixtures.values()):
            problems.append(f"{name}: fixtures are names, each with what the file holds.")
        for fixture in fixtures:
            if fixture in seen:
                problems.append(f"{fixture}: listed twice.")
            seen.add(fixture)
        for test in entry.get("tests", []):
            source, _, function = test.partition(" ")
            if not re.search(rf"^void {re.escape(function)}\(\) \{{", read(source) or "", re.M):
                problems.append(f"{name}: {source} has no test {function}.")
    return problems


def cells(line):
    return [cell.strip() for cell in line.strip().removeprefix("|").removesuffix("|").split("|")]


def quoted(cell):
    """The names in a cell, which holds nothing but names in backticks; None if it holds more."""
    return sorted(re.findall(r"`([^`]+)`", cell)) if re.fullmatch(r"`[^`]+`(,? `[^`]+`)*", cell) else None


def page_tables(page):
    """The rows of both tables, and what is wrong with their form."""
    lines, problems, rows = page.splitlines(), [], {}
    if lines.count(SECTION) != 1:
        return {}, [f'The page needs the heading "{SECTION}" once.']
    start = lines.index(SECTION)
    end = next((n for n in range(start + 1, len(lines)) if lines[n].startswith("## ")), len(lines))
    problems += [f"HTML comments and code blocks can hide a table: {line}" for line in lines[:end] if re.search(r"<!--|^\s*(```|~~~)", line)]
    problems += [f"No HTML here: {line}" for line in lines[:end] if re.search(r"<[a-zA-Z/!?]", line)]
    used = set()
    for heading, header in TABLES.items():
        if lines[start:end].count(heading) != 1 or lines.count(heading) != 1:
            problems.append(f'"{SECTION}" needs the heading "{heading}" once.')
            continue
        at = lines.index(heading) + 1
        while at < end and not lines[at].lstrip().startswith(("|", "#")):
            at += 1
        if at >= end or lines[at] != header or not re.fullmatch(r"\|( -+ \|){4}", lines[at + 1] if at + 1 < end else ""):
            problems.append(f'The first table under "{heading}" needs the header "{header}".')
            continue
        used |= {at, at + 1}
        at += 2
        rows[heading] = []
        while at < end and lines[at].strip(" \t"):  # a table goes on until an empty line, with or without a "|" in front
            used.add(at)
            if lines[at].startswith("|") and len(cells(lines[at])) == 4:
                rows[heading].append(cells(lines[at]))
            else:
                problems.append(f'This row needs four cells and a "|" in front: {lines[at]}')
            at += 1
    # A claim in another table would never be compared with anything.
    problems += [f'Text with a "|" outside the two tables: {lines[n]}' for n in range(start, end)
                 if "|" in lines[n] and n not in used and len(rows) == len(TABLES)]
    problems += [f"A table with one column: {line}" for line in lines[start:end] if re.fullmatch(r"[\s>*+\-\d.)]*(:-+:?|-+:)\s*", line)]
    return rows, problems


def compare(what, on_page, listed):
    """Both are lists of (key, rest). Names every difference."""
    problems, page, wanted = [], {}, dict(listed)
    for key, rest in on_page:
        if key in page:
            problems.append(f"{what}, {', '.join(key)}: on the page twice.")
        page[key] = rest
    for key in page.keys() - wanted.keys():
        problems.append(f"{what}, {', '.join(key)}: on the page, but not in {LIST}.")
    for key in wanted.keys() - page.keys():
        problems.append(f"{what}, {', '.join(key)}: in {LIST}, but not on the page.")
    for key in page.keys() & wanted.keys():
        if page[key] != wanted[key]:
            problems.append(f"{what}, {', '.join(key)}: the page says {page[key]}, {LIST} says {wanted[key]}.")
    return sorted(problems)


def page_problems(page, entries):
    rows, problems = page_tables(page)
    if problems:
        return problems
    works = [entry for entry in entries if "gap" not in entry]
    extensions = {}
    for entry in works:
        extensions.setdefault(entry["format"], set()).update(
            [Path(name).suffix for name in entry.get("fixtures", {})] + entry.get("extensions", []))
    formats, gaps = (rows[heading] for heading in TABLES)
    return (compare("Formats and variants", [((kind, variant), (quoted(suffixes), quoted(names))) for kind, suffixes, variant, names in formats],
                    [((e["format"], e["variant"]), (sorted(extensions[e["format"]]), names_of(e))) for e in works])
            + compare("Known gaps", [((kind, variant), (text, quoted(names))) for kind, variant, text, names in gaps],
                      [((e["format"], e["variant"]), (e["gap"], names_of(e))) for e in entries if "gap" in e]))


def main():
    def read(name):
        path = ROOT / name
        return path.read_text(encoding="utf-8") if path.is_file() else None
    entries = json.loads(read(LIST))
    problems = list_problems(entries, read) or page_problems(read(PAGE), entries)
    for problem in problems:
        print(f"::error file={PAGE}::{problem}")
    if not problems:
        print(f"{PAGE} matches {LIST}: {len(entries)} variants.")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
