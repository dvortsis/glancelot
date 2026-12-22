#!/usr/bin/env python3
"""Self-test for gate_scope.py. Run: python scripts/ci/test_gate_scope.py"""
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gate_scope  # noqa: E402

SOURCE = """int a;
#ifdef Q_OS_WIN
int win;
#else
int other;
#endif
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
int both;
#endif
#ifndef Q_OS_WIN
int notwin;
#endif
#ifdef Q_OS_WIN
#if QT_VERSION > 6
int nested;
#endif
#endif
int last;
"""


def lines_with(text, *names):
    return {n for n, line in enumerate(text.splitlines(), 1) if any(f"int {x};" in line for x in names)}


class Lines(unittest.TestCase):
    def test_branches(self):
        found = gate_scope.linux_lines(SOURCE, gate_scope.CPP_DIRECTIVE)
        self.assertLessEqual(lines_with(SOURCE, "other", "both", "notwin"), found)
        self.assertFalse(found & lines_with(SOURCE, "a", "win", "nested", "last"))

    def test_cmake_branches(self):
        text = "set(A 1)\nif(WIN32)\n  set(B 1)\nelse()\n  set(C 1)\nendif()\nif(NOT WIN32)\n  set(D 1)\nendif()\nif(BUILD_TESTING)\n  set(E 1)\nendif()\n"
        found = gate_scope.linux_lines(text, gate_scope.CMAKE_DIRECTIVE)
        self.assertLessEqual({5, 8}, found)
        self.assertFalse(found & {1, 3, 11})


class Files(unittest.TestCase):
    def reason(self, path, before="", after="", status="M", removed=(), added=()):
        return gate_scope.file_reason(path, status, before, after, set(removed), set(added))

    def test_paths(self):
        for path in ("Dockerfile", ".dockerignore", "docker/start.py", "scripts/linux-bootstrap.sh",
                     "scripts/docker_build_args.py", "src/app/fs_watch_linux.cpp", "src/platform/xdg/open.cpp"):
            self.assertTrue(self.reason(path), path)
        for path in ("src/app/grid.cpp", "ui/Main.qml", "docs/DOCKER.md", "docs/verification/x-linux.txt", "README.md"):
            self.assertIsNone(self.reason(path), path)
        self.assertTrue(self.reason("README.md", status="D"))

    def test_code_by_line(self):
        line = min(lines_with(SOURCE, "other"))
        self.assertTrue(self.reason("src/a.cpp", SOURCE, SOURCE, added=[line]))
        self.assertTrue(self.reason("src/a.cpp", SOURCE, "", removed=[line]))
        self.assertIsNone(self.reason("src/a.cpp", SOURCE, SOURCE, added=lines_with(SOURCE, "a", "win", "last")))

    def test_dependencies(self):
        self.assertTrue(self.reason("CMakeLists.txt", after="find_package(Qt6 REQUIRED COMPONENTS Svg)", added=[1]))
        self.assertIsNone(self.reason("CMakeLists.txt", after="include(cmake/NewTests.cmake)", added=[1]))
        self.assertTrue(self.reason("ui/A.qml", after="import QtQuick.Effects", added=[1]))
        self.assertIsNone(self.reason("ui/A.qml", after="Item { width: 3 }", added=[1]))


class Repository(unittest.TestCase):
    def test_end_to_end(self):
        with tempfile.TemporaryDirectory() as folder:
            def run(*args):
                subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@example.invalid", "-c", "core.autocrlf=false",
                                "-c", "commit.gpgsign=false", *args], cwd=folder, check=True, capture_output=True)
            here = os.getcwd()
            os.chdir(folder)
            try:
                run("init", "-q", "-b", "main")
                Path("a.cpp").write_text(SOURCE, encoding="utf-8")
                run("add", "-A"); run("commit", "-qm", "one")
                self.assertTrue(gate_scope.reasons("HEAD", "HEAD"), "no diff must ask for Docker")
                run("checkout", "-qb", "topic")
                Path("a.cpp").write_text(SOURCE.replace("int last;", "int final;"), encoding="utf-8")
                run("commit", "-qam", "two")
                self.assertEqual(gate_scope.reasons("main", "HEAD"), [])
                Path("a.cpp").write_text(SOURCE.replace("int other;\n", ""), encoding="utf-8")
                run("commit", "-qam", "three")
                self.assertTrue(gate_scope.reasons("main", "HEAD"), "a line removed from the Linux branch counts")
                run("checkout", "-q", "main"); run("checkout", "-qb", "drop")
                Path("a.cpp").rename("b_linux.cpp")
                run("add", "-A"); run("commit", "-qm", "four")
                self.assertTrue(gate_scope.reasons("main", "HEAD"))
            finally:
                os.chdir(here)


if __name__ == "__main__":
    unittest.main()
