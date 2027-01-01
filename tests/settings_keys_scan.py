#!/usr/bin/env python3
"""Finds every top-level key of settings.json that the sources read or write, and fails when one isn't listed in
src/app/settings_keys.hpp. A key that this scan can't read from the text fails too, unless UNREADABLE explains it.

Looked at are the edits given to updateSettings(), updateSettingsUnless() and saveWithRetry(), what follows readSettings(NAME) in its
block, and save({"key"}). An edit is a lambda in the call, or one with a name in the same file. A call whose edit can't be read fails
too. A settings object that is handed on to another function isn't followed there.
Run without arguments for the sources; --selftest checks the scan itself.
"""
import argparse
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LIST = "src/app/settings_keys.hpp"
# File and expression -> where the keys come from instead.
UNREADABLE = {
    ("src/app/settings_file.cpp", "it.key()"): "the import, after keepPreferences()",
    ("src/app/viewer_controller.cpp", "name"): "save(), which gets its keys as save({...})",
}
OPEN, CLOSE = "([{", ")]}"
RAW = re.compile(r'(?:u8|[uUL])?R"([^()\\\s]{0,16})\(')
LITERAL = re.compile(r'^(?:QStringLiteral|QLatin1String|QLatin1StringView|QString)?\s*[({]?\s*"([^"\\]*)"(?:_L1|_s)?\s*[)}]?$')
METHODS = "value|contains|remove|insert|take|find|constFind"
EDITS = {"updateSettings": 0, "updateSettingsUnless": 1, "saveWithRetry": 2}  # which argument is the edit
PARAMETER = re.compile(r"\s*\(\s*(?:QJsonObject|auto)\s*&\s*(\w+)\s*\)[^{;]*\{")
NO_EDIT = "the edit given to "


def masked(text):
    """The text with comments and the insides of literals blanked; every offset stays."""
    out, i = list(text), 0

    def blank(start, end):
        for at in range(start, min(end, len(out))):
            if out[at] != "\n":
                out[at] = " "

    while i < len(text):
        raw = RAW.match(text, i) if text[i] in "uULR" and not (i and (text[i - 1].isalnum() or text[i - 1] == "_")) else None
        if raw:
            end = text.find(")" + raw[1] + '"', raw.end())
            end = len(text) if end < 0 else end
            blank(raw.end(), end)
            i = end + len(raw[1]) + 2
        elif text.startswith("//", i) or text.startswith("/*", i):
            line = text[i + 1] == "/"
            end = text.find("\n" if line else "*/", i + 2)
            end = len(text) if end < 0 else end + (0 if line else 2)
            blank(i, end)
            i = end
        elif text[i] == '"' or (text[i] == "'" and not re.search(r"(?<!\w)\d[\w']*$", text[max(0, i - 40):i])):
            end = i + 1
            while end < len(text) and text[end] not in (text[i], "\n"):
                end += 2 if text[end] == "\\" else 1
            blank(i + 1, end)
            i = end + 1
        else:
            i += 1
    return "".join(out)


def closing(code, start):
    """The offset of the bracket that closes the one at `start`."""
    depth = 0
    for i in range(start, len(code)):
        depth += (code[i] in OPEN) - (code[i] in CLOSE)
        if not depth:
            return i
    return len(code)


def block_end(code, start):
    """Where the block that holds `start` ends."""
    depth = 0
    for i in range(start, len(code)):
        depth += (code[i] == "{") - (code[i] == "}")
        if depth < 0:
            return i
    return len(code)


def arguments(code, start, end):
    """Offsets of the arguments between two brackets."""
    depth, first = 0, start
    for i in range(start, end):
        depth += (code[i] in OPEN) - (code[i] in CLOSE)
        if code[i] == "," and not depth:
            yield first, i
            first = i + 1
    yield first, end


def scan(text, path):
    """(key or None, expression, line) for every use of a top-level key in `text`."""
    code, found = masked(text), set()

    def key(start, end):
        expression = " ".join(text[start:end].split())
        literal = LITERAL.match(expression)
        name = literal[1] if literal else None
        if name is None and re.fullmatch(r"\w+", expression):  # a constant of the same file
            constant = re.search(rf'\bconst(?:expr|init)?\b[^;=(){{}}]*\b{expression}(?:\[\])?\s*(?:=|\{{|\()\s*([^;]*?"[^"\\]*"[^;]*?)[)}}]?\s*;', text)
            literal = LITERAL.match(" ".join(constant[1].split())) if constant else None
            name = literal[1] if literal else None
        found.add((name, expression, text.count("\n", 0, start) + 1))

    def uses(name, start, end):
        names = {name}
        for copy in re.finditer(rf"\b(?:auto|QJsonObject)\s+(\w+)\s*(?:=\s*|[({{]\s*){name}\s*[;,)}}]", code[start:end]):
            names.add(copy[1])
        for each in names:
            for use in re.compile(rf"(?<![\w.>:]){each}\s*(?:\[|\.\s*(?:{METHODS})\s*\()").finditer(code, start, end):
                first = use.end()
                key(*next(arguments(code, first, closing(code, first - 1))))

    def edit_at(start):
        """What a lambda that begins at `start` calls the settings, and where its body begins."""
        parameter = PARAMETER.match(code, closing(code, start) + 1)
        return parameter and (parameter[1], parameter.end())

    def edit(start, end):
        start += len(code[start:end]) - len(code[start:end].lstrip())
        name = code[start:end].strip()
        if name.startswith("["):
            return edit_at(start)
        if re.fullmatch(r"\w+", name):  # the last lambda of that name whose block isn't over yet
            for named in reversed(list(re.finditer(rf"\b{name}\s*=\s*(?=\[)", code[:start]))):
                if block_end(code, named.end()) >= start:
                    return edit_at(named.end())
        return None

    for call in re.finditer(r"\b(updateSettingsUnless|updateSettings|saveWithRetry|readSettings|save)\s*\(", code):
        end = closing(code, call.end() - 1)
        if call[1] == "save":
            if code[call.end():end].lstrip().startswith("{"):
                start = code.index("{", call.end())
                for argument in arguments(code, start + 1, closing(code, start)):
                    key(*argument)
        elif call[1] == "readSettings":
            name = code[call.end():end].strip()
            if re.fullmatch(r"\w+", name):
                uses(name, end, block_end(code, end))
        elif "std::function<" not in code[call.end():end]:  # that is where the function itself is declared
            given = list(arguments(code, call.end(), end))
            body = edit(*given[EDITS[call[1]]]) if len(given) > EDITS[call[1]] else None
            if body:
                uses(body[0], body[1], closing(code, body[1] - 1))
            else:
                found.add((None, f"{NO_EDIT}{call[1]}", text.count("\n", 0, call.start()) + 1))
    return found


def listed(text):
    return {name: kind == "true" for name, kind in re.findall(r'\{"(\w+)", (true|false)[,}]', text)}


def problems(sources, known):
    """What is wrong, and the keys that were found."""
    wrong, found = [], set()
    for path, text in sources:
        for name, expression, line in sorted(scan(text, path), key=lambda use: use[2]):
            if name is None:
                if expression.startswith(NO_EDIT):
                    wrong.append(f"{path}:{line}: {expression}() can't be read from the text. Write it as a lambda, in the call or with a name before it.")
                elif (path, expression) not in UNREADABLE:
                    wrong.append(f"{path}:{line}: the key `{expression}` can't be read from the text. Write it as a literal.")
                continue
            found.add(name)
            if name != "schema" and name not in known:
                wrong.append(f'{path}:{line}: the setting "{name}" isn\'t in {LIST}. List it there, and say whether it is a preference.')
    return wrong, found


def sources():
    for folder in ("src", "app"):
        for path in sorted((ROOT / folder).rglob("*")):
            if path.suffix in (".cpp", ".hpp", ".h", ".mm"):
                yield path.relative_to(ROOT).as_posix(), path.read_text(encoding="utf-8")


class ScanTests(unittest.TestCase):
    def keys(self, text, path="src/app/a.cpp"):
        return {name for name, _, _ in scan(text, path)}

    def test_finds_each_form(self):
        rows = {
            'updateSettings([&](QJsonObject& root) { root["x"] = 1; });': {"x"},
            'updateSettings([&](QJsonObject& root) mutable { root.remove(QStringLiteral("x")); });': {"x"},
            'saveWithRetry(this, "c", [a](QJsonObject& o) { auto s = o.value("x").toObject(); s["y"] = a; o["x"] = s; }, [](auto r) { r["z"]; });': {"x"},
            'saveWithRetry(q, "c", [a](QJsonObject& o) { o.insert(QLatin1String("x"), a); });': {"x"},
            'updateSettings([](QJsonObject& root) { auto copy = root; copy["x"] = 1; });': {"x"},
            'void f() { QJsonObject o; if (!readSettings(o).ok()) return; g(o.value("x")); } void h() { o["y"]; }': {"x"},
            '{ QJsonObject o; readSettings(o); } other["y"] = o["z"];': set(),
            'd->save({"x", "y"});': {"x", "y"},
            'file.save(name); image.save("x");': set(),
            'constexpr const char* kKey = "x"; void f() { save({kKey}); }': {"x"},
            'constexpr QLatin1String kKey{"x"}; void f() { updateSettings([](QJsonObject& o) { o[kKey] = 1; }); }': {"x"},
            'static const QString kKey = QStringLiteral("x"); void f() { updateSettings([](QJsonObject& o) { o[kKey] = 1; }); }': {"x"},
            'updateSettings([](QJsonObject& o) { /* } o["a"] */ f("}) o[\\"b\\"]"); o["x"] = 1\'000; }); // o["c"]': {"x"},
            'updateSettingsUnless(stop, [&](QJsonObject& root) { root["x"] = 1; });': {"x"},
            'updateSettings([](auto& root) { root["x"] = 1; });': {"x"},
            'void f() { const auto edit = [a](QJsonObject& o) { o["x"] = a; }; updateSettings(edit, true); saveWithRetry(this, "c", edit, done); }': {"x"},
            'void f() { const auto edit = [](QJsonObject& o) { o["y"]; }; } void g() { auto edit = [](QJsonObject& o) { o["x"]; }; updateSettings(edit); }': {"x"},
            'bool updateSettings(const std::function<void(QJsonObject&)>& edit, bool wait) { return at(edit); }': set(),
            'updateSettings([](QJsonObject& o) { f(R"(}) )"); g(\'}\', \'"\'); o["x"] = 1; });': {"x"},
        }
        for text, keys in rows.items():
            with self.subTest(text=text):
                self.assertEqual(self.keys(text), keys)

    def test_a_key_that_is_not_listed(self):
        wrong, found = problems([("src/app/a.cpp", '\nupdateSettings([](QJsonObject& o) { o["x"] = 1; o["sort"] = 2; o["schema"] = 1; });')], {"sort": True})
        self.assertEqual(found, {"x", "sort", "schema"})
        self.assertEqual(len(wrong), 1)
        self.assertIn('src/app/a.cpp:2: the setting "x"', wrong[0])

    def test_a_key_that_cannot_be_read(self):
        text = "updateSettings([](QJsonObject& o) { o[it.key()] = 1; });"
        self.assertEqual(len(problems([("src/app/a.cpp", text)], {})[0]), 1)
        self.assertEqual(problems([("src/app/settings_file.cpp", text)], {})[0], [])

    def test_an_edit_that_cannot_be_read(self):
        for text in (
            "updateSettings(change);",
            "updateSettings(changeTo(3));",
            "updateSettings([](const QJsonObject& o) { g(o); });",
            "void f() { const auto edit = [](QJsonObject& o) { o[a]; }; } void g(Edit edit) { updateSettings(edit); }",
            'saveWithRetry(this, "c", change, [](auto& o) { o["x"]; });',
        ):
            with self.subTest(text=text):
                wrong, found = problems([("src/app/a.cpp", text)], {})
                self.assertEqual(len(wrong), 1)
                self.assertIn("the edit given to", wrong[0])
                self.assertNotIn("x", found)

    def test_reads_the_list(self):
        self.assertEqual(listed('{"a", true, QJsonValue::Bool}, {"b", false}, // {"c"}'), {"a": True, "b": False})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--selftest", action="store_true")
    if parser.parse_args().selftest:
        return 0 if unittest.TextTestRunner().run(unittest.defaultTestLoader.loadTestsFromTestCase(ScanTests)).wasSuccessful() else 1
    known = listed((ROOT / LIST).read_text(encoding="utf-8"))
    wrong, found = problems(sources(), known)
    # What no edit names: the scan has gone blind, or the key is gone. `recovery` is written by recovery_checkpoint.cpp alone.
    for name in sorted(set(known) - found - {"recovery"}):
        wrong.append(f'{LIST}: nothing in the sources uses "{name}". Take it out, or teach this scan where it is used.')
    for line in wrong:
        print(line)
    print(f"{len(found)} keys found, {len(known)} listed, {len(wrong)} problems")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
