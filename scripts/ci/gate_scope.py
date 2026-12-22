#!/usr/bin/env python3
"""Decide whether a full gate needs its Docker part (docs/decisions/2026-12-22-docker-gate-scope.md).

Docker runs for a release, and when the change touches Linux-specific code or what the image is built from. Every
other change relies on the hosted linux-viewer job, which builds the app and runs the whole suite on each pull request.
When this script can't tell, the answer is yes.

Usage: python scripts/ci/gate_scope.py [--base origin/main] [--head HEAD]
Prints "docker=true" or "docker=false", then the reasons. With $GITHUB_OUTPUT set, the first line goes there too.
Exit code 0 in both cases; anything else is an error, and the caller must then run Docker.
"""
import argparse
import os
import re
import subprocess
import sys

# What the image is built from. The Dockerfile copies the shipped documents, so losing one breaks the build.
IMAGE_PATHS = re.compile(r"^(Dockerfile|\.dockerignore|docker/.*|scripts/linux-bootstrap\.sh|scripts/docker_build_args\.py)$")
SHIPPED = {"LICENSE", "README.md", "THIRD_PARTY_NOTICES.md", "assets/fonts/geist/OFL.txt"}
LINUX_NAME = re.compile(r"(?:^|[/_.-])(?:linux|posix|unix|xdg|wayland|x11|xcb|inotify)(?:[/_.-]|$)", re.I)
CODE = re.compile(r"\.(?:c|cc|cpp|cxx|h|hpp|mm)$")
CMAKE = re.compile(r"(?:^|/)CMakeLists\.txt$|\.cmake$")
PLATFORM = re.compile(r"\b(?:Q_OS_\w+|_WIN32|_WIN64|WIN32|_MSC_VER|MSVC|__linux__|__unix__|__APPLE__|UNIX|LINUX|APPLE|"
                      r"CMAKE_SYSTEM_NAME|CMAKE_HOST_SYSTEM_NAME)\b")
WINDOWS = re.compile(r"\b(?:Q_OS_WIN\w*|_WIN32|_WIN64|WIN32|_MSC_VER|MSVC|Windows)\b")
NOT = re.compile(r"!|\bNOT\b|\bifndef\b|\bUNLESS\b")
CPP_DIRECTIVE = re.compile(r"^\s*#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*)$")
CMAKE_DIRECTIVE = re.compile(r"^\s*(if|elseif|else|endif)\s*\((.*)$", re.I)
# A new package or Qt module may be missing from the runtime image, which only the Docker build checks.
CMAKE_IMAGE = re.compile(r"\b(?:find_package|install|qt_generate_deploy\w*|FetchContent_\w+|pkg_check_modules)\s*\(", re.I)
QML_LINUX = re.compile(r"^\s*import\s+Qt|Qt\.platform\.os")


def is_windows_only(condition):
    """True when the branch can only be Windows: it names Windows, nothing else, and holds no negation or 'or'."""
    names = PLATFORM.findall(condition)
    return bool(names) and all(WINDOWS.search(n) for n in names) and not NOT.search(condition) \
        and not re.search(r"\|\||\bOR\b", condition)


def linux_lines(text, directive):
    """Line numbers (from 1) that sit in, or are, a platform condition whose branch isn't Windows only."""
    found, stack = set(), []
    for number, line in enumerate(text.splitlines(), 1):
        match = directive.match(line)
        if match:
            word, rest = match.group(1).lower(), match.group(0)
            if word in ("if", "ifdef", "ifndef"):
                stack.append([bool(PLATFORM.search(rest)), is_windows_only(rest)])
            elif word in ("elif", "elseif") and stack:
                platform = stack[-1][0] or bool(PLATFORM.search(rest))
                stack[-1] = [platform, is_windows_only(rest)]
            elif word == "else" and stack:
                stack[-1][1] = False
            if stack and stack[-1][0]:
                found.add(number)
            if word == "endif" and stack:
                stack.pop()
            continue
        if any(platform and not windows for platform, windows in stack) and \
                not any(platform and windows for platform, windows in stack):
            found.add(number)
    return found


def git(*args):
    return subprocess.run(["git", *args], check=True, capture_output=True, encoding="utf-8", errors="replace").stdout


def show(revision, path):
    result = subprocess.run(["git", "show", f"{revision}:{path}"], capture_output=True, encoding="utf-8", errors="replace")
    return result.stdout if result.returncode == 0 else ""


def changed_lines(base, head, path):
    """(removed line numbers in base, added line numbers in head)."""
    removed, added = set(), set()
    for line in git("diff", "--no-renames", "--unified=0", base, head, "--", path).splitlines():
        match = re.match(r"^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@", line)
        if match:
            start, count, start2, count2 = (int(g) if g is not None else 1 for g in match.groups())
            removed.update(range(start, start + count))
            added.update(range(start2, start2 + count2))
    return removed, added


def file_reason(path, status, before, after, removed, added):
    """Why this file needs Docker, or None."""
    if IMAGE_PATHS.match(path):
        return "the image is built from it"
    if path in SHIPPED:
        return "the Dockerfile copies it" if status == "D" else None
    if path.startswith("docs/"):
        return None
    if LINUX_NAME.search(path):
        return "a Linux file by its name"
    changed = [(before, removed), (after, added)]
    if CODE.search(path) or CMAKE.search(path):
        cmake = bool(CMAKE.search(path))
        for text, numbers in changed:
            lines = text.splitlines()
            hit = sorted(numbers & linux_lines(text, CMAKE_DIRECTIVE if cmake else CPP_DIRECTIVE))
            if hit:
                return f"line {hit[0]} is in a branch that Linux builds"
            if cmake:
                for number in sorted(numbers):
                    if number <= len(lines) and CMAKE_IMAGE.search(lines[number - 1]):
                        return f"line {number} changes a dependency or an install rule"
    if path.endswith(".qml"):
        for text, numbers in changed:
            lines = text.splitlines()
            for number in sorted(numbers):
                if number <= len(lines) and QML_LINUX.search(lines[number - 1]):
                    return f"line {number} changes a Qt import or a platform check"
    return None


def reasons(base, head):
    entries = git("diff", "--no-renames", "--name-status", "-z", base, head).split("\0")
    pairs = list(zip(entries[0::2], entries[1::2]))
    if not pairs:
        return ["the head has no changes against the base, so there is nothing to judge by"]
    found = []
    for status, path in pairs:
        reason = file_reason(path, status, show(base, path), show(head, path), *changed_lines(base, head, path))
        if reason:
            found.append(f"{path}: {reason}")
    return found


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--base", default="origin/main")
    parser.add_argument("--head", default="HEAD")
    args = parser.parse_args(argv)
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
