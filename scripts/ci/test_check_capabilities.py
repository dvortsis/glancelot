#!/usr/bin/env python3
"""Self-test for check_capabilities.py. Run: python scripts/ci/test_check_capabilities.py"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_capabilities as check  # noqa: E402

ENTRIES = [
    {"format": "JPEG", "variant": "Grey", "fixtures": {"grey.jpg": "JPEG", "grey-2.jpeg": "JPEG"}},
    {"format": "JPEG", "variant": "Turned", "tests": ["tests/a.cpp ATests::turned"]},
    {"format": "TGA", "variant": "Colour", "extensions": [".tga"], "tests": ["tests/a.cpp ATests::tga"]},
    {"format": "JPEG", "variant": "CMYK", "fixtures": {"cmyk.jpg": "JPEG"}, "gap": "Does not open"},
]
SOURCE = "void ATests::turned() {\n}\nvoid ATests::tga() {\n}\n"
PAGE = """# Page

| Another | table |
| --- | --- |

## Image formats

Text.

### Formats and variants

More text.

| Format | Extensions | Variant | Fixture or test |
| --- | --- | --- | --- |
| JPEG | `.jpg` `.jpeg` | Grey | `grey.jpg`, `grey-2.jpeg` |
| JPEG | `.jpg` `.jpeg` | Turned | `ATests::turned` |
| TGA | `.tga` | Colour | `ATests::tga` |

### Known gaps

| Format | Variant | What happens | Fixture |
| --- | --- | --- | --- |
| JPEG | CMYK | Does not open | `cmyk.jpg` |

## Viewing

| Not | ours |
| --- | --- |
"""


class Page(unittest.TestCase):
    def found(self, old, new):
        self.assertIn(old, PAGE)
        return "\n".join(check.page_problems(PAGE.replace(old, new), ENTRIES))

    def test_good(self):
        self.assertEqual(check.page_problems(PAGE, ENTRIES), [])
        self.assertEqual(check.page_problems(PAGE.replace("\n", "\r\n"), ENTRIES), [])

    def test_form(self):
        for old, new, words in (
                ("## Image formats", "## Formats", 'heading "## Image formats"'),
                ("### Formats and variants", "### Variants", 'heading "### Formats and variants"'),
                ("### Known gaps", "### Gaps", 'heading "### Known gaps"'),
                ("### Known gaps", "### Known gaps\n### Known gaps", 'heading "### Known gaps"'),
                ("| Fixture or test |", "| Evidence |", "needs the header"),
                ("| Format | Variant | What happens | Fixture |\n", "", "needs the header"),
                ("| `ATests::turned` |", "| `ATests::turned` | |", "four cells"),
                ("\n## Viewing", "\n| HEIC | `.heic` | All | none |\n\n## Viewing", "outside the two tables"),
                ("\n## Viewing", "\nFormat | Extension\n--- | ---\nHEIC | `.heic`\n\n## Viewing", "outside the two tables"),
                ("\n## Viewing", "\n> | HEIC | `.heic` |\n\n## Viewing", "outside the two tables"),
                ("\n\n### Known gaps", "\nHEIC | `.heic` | Colour | `a.heic`\n\n### Known gaps", 'a "|" in front'),
                ("\n\n### Known gaps", "\nHEIC\n\n### Known gaps", 'a "|" in front'),
                ("\n## Viewing", "\n<table><tr><td>HEIC</td></tr></table>\n\n## Viewing", "No HTML here"),
                ("\n## Viewing", "\nAlso shown\n:--\nHEIC\n\n## Viewing", "one column"),
                ("\n## Viewing", "\n> Also shown\n> --:\n> HEIC\n\n## Viewing", "one column"),
                ("\n\n### Known gaps", "\n\u00a0\nHEIC\n\n### Known gaps", 'a "|" in front: HEIC'),
                ("| TGA |", "|| TGA |", "four cells"),
                ("\n## Image formats", "\n<pre>\n## Image formats", "No HTML here"),
                ("\n## Image formats", "\n<?x\n## Image formats", "No HTML here"),
                ("\n## Image formats", "\n<!--\n## Image formats", "can hide a table"),
                ("### Known gaps", "```\n### Known gaps", "can hide a table"),
                ("\n\nMore text.\n", "\n\n| HEIC |\n\n", "needs the header")):
            with self.subTest(new=new):
                self.assertIn(words, self.found(old, new))

    def test_claims(self):
        row = "| TGA | `.tga` | Colour | `ATests::tga` |\n"
        for old, new, words in (
                (row, row + "| HEIC | `.heic` | Colour | `a.heic` |\n", "HEIC, Colour: on the page, but not in"),
                (row, row + row, "TGA, Colour: on the page twice"),
                (row, "", "TGA, Colour: in"),
                ("| Grey |", "| Grey and CMYK |", "JPEG, Grey and CMYK: on the page, but not in"),
                ("`grey.jpg`, ", "", "JPEG, Grey: the page says"),
                ("| `ATests::tga` |", "| |", "TGA, Colour: the page says"),
                ("| `ATests::tga` |", "| `ATests::tga` and others |", "TGA, Colour: the page says"),
                ("| `.tga` |", "| `.tga` `.icb` |", "TGA, Colour: the page says"),
                ("| JPEG | CMYK | Does not open | `cmyk.jpg` |\n", "", "Known gaps, JPEG, CMYK: in"),
                ("Does not open", "Opens", "Known gaps, JPEG, CMYK: the page says")):
            with self.subTest(new=new):
                self.assertIn(words, self.found(old, new))

    def test_gap_claimed(self):
        text = self.found("| TGA |", "| JPEG | `.jpg` `.jpeg` | CMYK | `cmyk.jpg` |\n| TGA |")
        self.assertIn("Formats and variants, JPEG, CMYK: on the page, but not in", text)


class List(unittest.TestCase):
    def found(self, *entries):
        return "\n".join(check.list_problems(list(entries), {"tests/a.cpp": SOURCE}.get))

    def test_good(self):
        self.assertEqual(self.found(*ENTRIES), "")

    def test_bad(self):
        grey = ENTRIES[0]
        for entries, words in (
                ([], "empty"),
                ([grey, grey], "listed twice"),
                ([grey, grey | {"variant": "Other"}], "grey.jpg: listed twice"),
                ([{"format": "JPEG", "variant": "Grey"}], "no fixture and no test"),
                ([grey | {"note": "x"}], "may hold"),
                ([grey | {"gap": ""}], "a gap needs a text"),
                ([grey | {"fixtures": ["grey.jpg"]}], "what the file holds"),
                ([grey | {"fixtures": {"grey.jpg": ""}}], "what the file holds"),
                ([grey | {"system": "windows"}], 'a system is "windows"'),
                ([ENTRIES[3] | {"system": "windows"}], 'a system is "windows"'),
                ([{"format": "A", "variant": "B", "tests": ["tests/a.cpp ATests::gone"]}], "has no test ATests::gone"),
                ([{"format": "A", "variant": "B", "tests": ["tests/b.cpp ATests::tga"]}], "has no test ATests::tga")):
            with self.subTest(words=words):
                self.assertIn(words, self.found(*entries))


if __name__ == "__main__":
    unittest.main()
