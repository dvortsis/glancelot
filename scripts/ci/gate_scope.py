#!/usr/bin/env python3
"""Decide whether a full gate needs its Docker part (docs/decisions/2026-12-22-docker-gate-scope.md).

Docker runs for a release, and when the change touches Linux-specific code or what the image is built from. Every
other change relies on the hosted linux-viewer job, which builds the app and runs the whole suite on each ready pull request.
A condition that this script doesn't know counts as Linux code. Known limit: a test or CMake file that starts to read
a file outside the folders the Dockerfile copies.

Usage: python scripts/ci/gate_scope.py [--base origin/main] [--head HEAD]
Prints "docker=true" or "docker=false", then the reasons. With $GITHUB_OUTPUT set, the first line goes there too.
Exit code 0 in both cases; anything else is an error, and the caller must then run Docker.

It also holds the rule for what is only a document (is_docs_only). pr_guard.py imports it, and lead-merge.ps1 asks for
it with --code, which reads lines of "<status><tab><path>", prints "judged=<number of lines>" and then the ones that
are not documents.
"""
import argparse
import os
import re
import subprocess
import sys

# What the image is built from, and this script, which the gated branch supplies itself. The image build also runs the
# tests, and packaging_checks imports artifacts.py and collect_build.py: an error in either one stops the build.
IMAGE_PATHS = re.compile(r"^(Dockerfile|\.dockerignore|\.gitattributes|docker/.*|scripts/linux-bootstrap\.sh|"
                         r"scripts/docker_build_args\.py|scripts/ci/gate_scope\.py|tools/platform/(qt_sbom|fetch_source|artifacts|collect_build)\.py|"
                         r"cmake/(TiffSources|ImagePlugins)\.cmake)$")
# Part of the program: Settings > About shows these texts (cmake/AboutPageTests.cmake), so any change to them is code.
COMPILED_IN = {"LICENSE", "THIRD_PARTY_NOTICES.md"}
READ_BY_TESTS = {"docs/RELEASING.md"}  # the CTest docker_build_args runs its commands, but not in the image, which lacks docs/
# The Dockerfile, scripts/build.ps1 or the Linux package copies these documents, so losing one breaks the build.
SHIPPED = {"README.md", "assets/fonts/geist/OFL.txt", "tools/platform/LINUX-PACKAGE.md"}
SHARED_SKILLS = (".claude/skills/", ".agents/skills/")  # instructions for agents, copied from dvortsis/skills; no build reads them
# Folders the Dockerfile copies, then folders the build doesn't read. It copies tools too, but needs only the files
# that IMAGE_PATHS names, stage_linux.py (a Linux file by its name) and the tests beside them.
# A new file anywhere else may be missing in the image.
KNOWN_FOLDERS = {"cmake", "app", "assets", "include", "src", "ui", "tests", "translations", "scripts", "docker",
                 "docs", ".github", "tools"}
LINUX_NAME = re.compile(r"(?:^|[/_.-])(?i:linux|posix|unix|xdg|wayland|x11|xcb|inotify)(?:[/_.-]|$)|"
                        r"Linux|Posix|Unix|Xdg|Wayland|X11|Xcb|Inotify")
CODE = re.compile(r"\.(?:c|cc|cpp|cxx|h|hpp|inc|mm)$")
CMAKE = re.compile(r"(?:^|/)CMakeLists\.txt$|\.cmake$")
# Conditions that are the same on every platform. Anything that is neither here nor in WINDOWS counts as Linux code.
NEUTRAL = re.compile(r"(?:defined|QT_VERSION(?:_CHECK)?|NDEBUG|NOMINMAX|WIN32_LEAN_AND_MEAN|"
                     r"GLANCELOT_(?:FS_WATCH|RECOVERY)_TESTING|GLANCELOT_DECODER_PATH|BUILD_TESTING|GLANCELOT_BUILD_VIEWER|NOT|AND|OR|TARGET)")
WINDOWS = re.compile(r"(?:Q_OS_WIN\w*|_WIN32|_WIN64|WIN32|_MSC_VER|MSVC|defined|AND)")
NAME = re.compile(r"[A-Za-z_]\w*")
CPP_DIRECTIVE = re.compile(r"^\s*#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*)$", re.S)
CMAKE_DIRECTIVE = re.compile(r"^\s*(if|elseif|else|endif)\s*\((.*)$", re.I | re.S)
# A new package or library may be missing from the runtime image, which only the Docker build checks.
CMAKE_IMAGE = re.compile(r"^\s*(?:find_\w+|install|qt_generate_deploy\w*|FetchContent_\w+|pkg_\w+|add_subdirectory)\s*\(", re.I)
CMAKE_LINK = re.compile(r"^\s*target_link_libraries\s*\(\s*\S+", re.I)
OWN_LIBRARY = re.compile(r"(?:Qt6::\w+|Threads::Threads|glancelot\w*|PUBLIC|PRIVATE|INTERFACE|\$\{\w+\})")
QML_IMPORT = re.compile(r"^\s*import\s+([\w.]+)")


def listed(path, names):
    return path.casefold() in {name.casefold() for name in names}


def is_docs_only(path, status="M"):
    """A docs-only pull request skips the builds: nothing here reaches a compiler or a test."""
    if "~" in path or listed(path, COMPILED_IN | READ_BY_TESTS) or (listed(path, SHIPPED) and status in ("D", "removed")):  # Git's word and GitHub's
        return False
    return path.startswith(("docs/", *SHARED_SKILLS)) or path.endswith(".md")


def code_lines(lines):
    """The lines of "<status><tab><path>" whose file is not only a document."""
    return [line for line in lines if not is_docs_only(*reversed(line.split("\t", 1)))]


def split(text):
    """Lines as Git counts them: only a line feed ends one."""
    return [line.rstrip("\r") for line in text.split("\n")]


CPP_TEXT = re.compile(r'//[^\n]*|/\*.*?\*/|R"([^()\s\\]*)\(.*?\)\1"|"(?:\\.|[^"\\\n])*"|(?<!\w)\'(?:\\.|[^\'\\\n])+\'', re.S)
CMAKE_TEXT = re.compile(r'#?\[(=*)\[.*?\]\1\]|#[^\n]*|"(?:\\.|[^"\\])*"|\\.', re.S)


def code_only(text, cmake):
    """The text without comments and quoted text, with every line still on its own number."""
    def blank(match):
        whole = match.group(0)
        quoted = not whole.startswith(("#", "//", "/*"))
        return ('""' if quoted else "") + "\n" * whole.count("\n")
    return (CMAKE_TEXT if cmake else CPP_TEXT).sub(blank, text)


def statements(text, cmake):
    """Yield (first, last, text): one line, or several joined where a condition or a CMake call continues."""
    lines, number = split(code_only(text, cmake)), 0
    while number < len(lines):
        first, statement = number, lines[number]
        if cmake:
            while statement.count("(") > statement.count(")") and number + 1 < len(lines):
                number += 1
                statement += "\n" + lines[number]
        else:
            while lines[number].rstrip().endswith("\\") and number + 1 < len(lines):
                number += 1
                statement = statement.rstrip("\\ \t") + " " + lines[number]
        yield first + 1, number + 1, statement
        number += 1


def is_neutral(condition):
    return all(NEUTRAL.fullmatch(name) for name in NAME.findall(condition))


def is_windows_only(word, condition):
    names = NAME.findall(condition)
    return word != "ifndef" and any(n not in ("defined", "AND") for n in names) and \
        all(WINDOWS.fullmatch(n) for n in names) and not re.search(r"[!|<>=]", condition)


def linux_lines(text, cmake):
    """(line numbers in, or making up, a branch that Linux may build; whole Windows-only blocks as (first, last))."""
    found, blocks, stack, rest, readable = set(), [], [], False, True
    for first, last, statement in statements(text, cmake):
        lines = range(first, last + 1)
        readable &= not cmake or statement.count("(") == statement.count(")")
        match = (CMAKE_DIRECTIVE if cmake else CPP_DIRECTIVE).match(statement)
        if not match:
            windows = any(level["windows"] for level in stack)
            if rest or (not windows and any(level["platform"] for level in stack)):
                found.update(lines)
            if cmake and any(level["platform"] for level in stack) and re.match(r"^\s*return\s*\(", statement):
                rest = True  # what follows is built only where this branch wasn't taken
            continue
        word, condition = match.group(1).lower(), match.group(2)
        condition = re.sub(r"\)\s*$", "", condition) if cmake else condition
        readable &= bool(stack) or word in ("if", "ifdef", "ifndef")
        if word in ("if", "ifdef", "ifndef"):
            stack.append({"platform": not is_neutral(condition), "windows": is_windows_only(word, condition),
                          "first": first, "plain": is_windows_only(word, condition)})
        elif word != "endif" and stack:
            stack[-1]["platform"] |= word != "else" and not is_neutral(condition)
            stack[-1]["windows"] = word != "else" and is_windows_only(word, condition)
            stack[-1]["plain"] = False
        if rest or (stack and stack[-1]["platform"]):
            found.update(lines)
        if word == "endif" and stack:
            level = stack.pop()
            if level["plain"] and not rest:
                blocks.append((level["first"], last))
    if not readable or stack:  # a structure this can't follow to its end: the whole file counts
        return set(range(1, len(split(text)) + 1)), []
    return found, blocks


ROOT = None


def git(*args, check=True):
    global ROOT
    if ROOT is None:
        ROOT = subprocess.run(["git", "rev-parse", "--show-toplevel"], check=True, capture_output=True,
                              encoding="utf-8").stdout.strip()
    result = subprocess.run(["git", "-C", ROOT, "-c", "color.ui=never", *args], check=check, capture_output=True)
    return result.stdout.decode("utf-8", "replace") if result.returncode == 0 else ""


def show(revision, path):
    return git("show", f"{revision}:{path}", check=False)


def changed_lines(base, head, path):
    """(removed line numbers in base, added line numbers in head)."""
    removed, added = set(), set()
    diff = git("diff", "--no-ext-diff", "--no-textconv", "--no-renames", "--unified=0", base, head, "--", f":(literal){path}")
    for line in diff.split("\n"):
        match = re.match(r"^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@", line)
        if match:
            start, count, start2, count2 = (int(g) if g is not None else 1 for g in match.groups())
            removed.update(range(start, start + count))
            added.update(range(start2, start2 + count2))
    return removed, added


def text_reason(text, numbers, cmake):
    found, blocks = linux_lines(text, cmake)
    changed = set(numbers)
    for first, last in blocks:
        if changed.issuperset(range(first, last + 1)):  # a whole Windows-only block came or went
            changed -= set(range(first, last + 1))
    hit = sorted(changed & found)
    if hit:
        return f"line {hit[0]} is in a branch that Linux may build"
    if cmake:
        for first, last, statement in statements(text, True):
            if not numbers & set(range(first, last + 1)):
                continue
            if CMAKE_IMAGE.match(statement):
                return f"line {first} changes a dependency, a subfolder or an install rule"
            if "PLATFORM_ID" in "".join(split(text)[first - 1:last]):
                return f"line {first} has a platform expression"
            if CMAKE_LINK.match(statement):
                names = CMAKE_LINK.sub("", statement).replace(")", " ").split()
                if not all(OWN_LIBRARY.fullmatch(name) for name in names):
                    return f"line {first} links a library"
    return None


def file_reason(path, status, before, after, removed, added, known_imports=frozenset()):
    """Why this file needs Docker, or None."""
    if IMAGE_PATHS.match(path):
        return "the image or this decision is built from it"
    if listed(path, COMPILED_IN):
        return "the program is built from it"
    if listed(path, SHIPPED) and status == "D":
        return "the image or a package copies it"
    if path.startswith("docs/"):
        return None
    if status == "A" and (path.split("/")[0] not in KNOWN_FOLDERS if "/" in path else not path.endswith(".md")):
        return "a new place that the Dockerfile may not copy"
    if LINUX_NAME.search(path):
        return "a Linux file by its name"
    changed = [(before, removed), (after, added)]
    if CODE.search(path) or CMAKE.search(path):
        for text, numbers in changed:
            reason = text_reason(text, set(numbers), bool(CMAKE.search(path)))
            if reason:
                return reason
    if path.endswith(".qml"):
        for text, numbers in changed:
            for number, line in enumerate(split(text), 1):
                imported = QML_IMPORT.match(line)
                if number in numbers and ("Qt.platform" in line or (imported and imported.group(1) not in known_imports)):
                    return f"line {number} has a new import or a platform check"
    return None


def reasons(base, head):
    entries = git("diff", "--no-ext-diff", "--no-renames", "--name-status", "-z", base, head).split("\0")
    pairs = list(zip(entries[0::2], entries[1::2]))
    if not pairs:
        return ["the head has no changes against the base, so there is nothing to judge by"]
    imports = git("grep", "-hE", r"^\s*import\s", base, "--", "ui/*.qml", check=False)
    known = {m.group(1) for m in map(QML_IMPORT.match, split(imports)) if m}
    found = []
    for status, path in pairs:
        reason = file_reason(path, status, show(base, path), show(head, path), *changed_lines(base, head, path), known)
        if reason:
            found.append(f"{path}: {reason}")
    return found


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--base", default="origin/main")
    parser.add_argument("--head", default="HEAD")
    parser.add_argument("--code", action="store_true", help="read <status><tab><path> lines; print their number and those that aren't documents")
    args = parser.parse_args(argv)
    if args.code:
        lines = [line for line in split(sys.stdin.buffer.read().decode("utf-8-sig", "replace")) if line]
        sys.stdout.buffer.write("".join(f"{line}\n" for line in [f"judged={len(lines)}", *code_lines(lines)]).encode("utf-8"))
        return 0
    base = git("merge-base", args.base, args.head).strip()
    found = reasons(base, args.head)
    answer = f"docker={'true' if found else 'false'}"
    print(answer)
    for reason in found or ["no Linux-specific change; the hosted linux-viewer job covers Linux"]:
        print(f"- {reason}")
    if os.environ.get("GITHUB_OUTPUT"):
        with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as out:
            out.write(answer + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
