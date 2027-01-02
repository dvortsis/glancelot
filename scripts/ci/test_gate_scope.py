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
        found = gate_scope.linux_lines(SOURCE, False)[0]
        self.assertLessEqual(lines_with(SOURCE, "other", "both", "notwin"), found)
        self.assertFalse(found & lines_with(SOURCE, "a", "win", "nested", "last"))

    def test_cmake_branches(self):
        text = "set(A 1)\nif(WIN32)\n  set(B 1)\nelse()\n  set(C 1)\nendif()\nif(NOT WIN32)\n  set(D 1)\nendif()\nif(BUILD_TESTING)\n  set(E 1)\nendif()\n"
        found = gate_scope.linux_lines(text, True)[0]
        self.assertLessEqual({5, 8}, found)
        self.assertFalse(found & {1, 3, 11})


class Files(unittest.TestCase):
    def reason(self, path, before="", after="", status="M", removed=(), added=()):
        return gate_scope.file_reason(path, status, before, after, set(removed), set(added))

    def test_paths(self):
        for path in ("Dockerfile", ".dockerignore", "docker/start.py", "scripts/linux-bootstrap.sh",
                     "scripts/docker_build_args.py", "src/app/fs_watch_linux.cpp", "src/platform/xdg/open.cpp",
                     "tools/platform/qt_sbom.py", "tools/platform/fetch_source.py", "cmake/TiffSources.cmake",
                     "cmake/ImagePlugins.cmake", "tools/platform/artifacts.py", "tools/platform/collect_build.py",
                     "tools/platform/stage_linux.py"):
            self.assertTrue(self.reason(path), path)
        for path in ("src/app/grid.cpp", "ui/Main.qml", "docs/DOCKER.md", "docs/verification/x-linux.txt", "README.md",
                     "tools/platform/stage_windows.py", "tools/platform/test_artifacts.py", "cmake/NewTests.cmake"):
            self.assertIsNone(self.reason(path), path)
        self.assertTrue(self.reason("README.md", status="D"))
        for path in ("THIRD_PARTY_NOTICES.md", "LICENSE"):  # part of the program, so every change counts
            for status in "AMD":
                self.assertTrue(self.reason(path, status=status), f"{status} {path}")

    def test_the_lists_of_documents(self):
        for path in ("third_party_notices.MD", "License"):
            self.assertTrue(self.reason(path), path)
        for path in ("readme.md", "tools/platform/LINUX-PACKAGE.md"):
            self.assertTrue(self.reason(path, status="D"), path)
        self.assertTrue(self.reason("tools/platform/LINUX-PACKAGE.md"), "a Linux file by its name")
        self.assertIsNone(self.reason("docs/RELEASING.md"), "the image's build stage doesn't have it")
        for path in ("THIRD_PARTY_NOTICES.md", "third_party_notices.md", "docs/RELEASING.md", "docs/Releasing.md"):
            self.assertFalse(gate_scope.is_docs_only(path), path)
        for path in ("NOTES~1.md", "docs/a~b.txt", "docs/a~b/c.md", ".claude/skills/a~1/SKILL.md"):
            self.assertFalse(gate_scope.is_docs_only(path), path)
        for path in ("README.md", "Readme.md", "tools/platform/LINUX-PACKAGE.md", "tools/platform/linux-package.md"):
            self.assertTrue(gate_scope.is_docs_only(path), path)
            for status in ("D", "removed"):
                self.assertFalse(gate_scope.is_docs_only(path, status), path)

    def test_every_listed_document_exists(self):
        files = set(gate_scope.git("ls-files").split("\n"))
        self.assertEqual(set(), (gate_scope.COMPILED_IN | gate_scope.READ_BY_TESTS | gate_scope.SHIPPED) - files)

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

    def hit(self, path, text, *needles):
        added = [n for n, line in enumerate(text.split("\n"), 1) if any(x in line for x in needles)]
        self.assertTrue(added)
        return self.reason(path, after=text, added=added)

    def test_what_it_cannot_read_counts_as_linux(self):
        for text in ("#ifdef GLANCELOT_CONTRAST_GSETTINGS\nint x;\n#endif\n",
                     "#if __has_include(<sys/inotify.h>)\nint x;\n#endif\n",
                     "#if defined(Q_OS_WIN) \\\n  || defined(Q_OS_LINUX)\nint x;\n#endif\n",
                     "#if !defined(Q_OS_WIN)\nint x;\n#endif\n",
                     "\f\n#ifdef Q_OS_WIN\n#else\nint x;\n#endif\n"):
            self.assertTrue(self.hit("src/a.cpp", text, "int x;"), text)
        for text in ("if(WIN32\n  OR UNIX)\n  set(x 1)\nendif()\n", "if(WIN32)\n  return()\nendif()\nset(x 1)\n",
                     "if(CMAKE_CXX_COMPILER_ID STREQUAL GNU)\n  set(x 1)\nendif()\n",
                     "find_package(Qt6 REQUIRED COMPONENTS\n  Core\n  set(x 1)\n)\n",
                     "target_compile_definitions(a PRIVATE $<$<PLATFORM_ID:Linux>:set(x 1)>)\n",
                     "target_link_libraries(a PRIVATE\n  Qt6::Core\n  asound) # set(x 1)\n"):
            self.assertTrue(self.hit("cmake/A.cmake", text, "set(x 1)"), text)

    def test_quotes_and_comments_do_not_hide_code(self):
        start = 'foreach(line IN LISTS lines)\n  if(line MATCHES "^#include \\\\(")\n  endif()\nendforeach()\n'
        for text in ("if(UNIX)\n  set(x 1)\nendif()\n", "find_package(Foo) # set(x 1)\n",
                     "target_link_libraries(a PRIVATE \"asound\") # set(x 1)\n",
                     "target_compile_definitions(a PRIVATE \"$<$<PLATFORM_ID:Linux>:A>\") # set(x 1)\n",
                     "#[[ (((\n]]\nif(UNIX)\n  set(x 1)\nendif()\n", "set(y [[ \" ( ]])\nif(UNIX)\n  set(x 1)\nendif()\n"):
            self.assertTrue(self.hit("cmake/A.cmake", start + text, "set(x 1)"), text)
        self.assertIsNone(self.hit("cmake/A.cmake", start + "set(x 1)\n", "set(x 1)"))
        for text in ("/* #ifdef Q_OS_WIN */\n#ifdef Q_OS_LINUX\nint x;\n#endif\n",
                     "auto s = R\"(\n#endif\n)\";\n#ifndef Q_OS_WIN\nint x;\n#endif\n", "#if _MSC_VER < 1930\nint x;\n#endif\n",
                     "#ifdef GLANCELOT_LINUX_TESTING\nint x;\n#endif\n", "#ifdef HAVE_SYS_INOTIFY_H\nint x;\n#endif\n"):
            self.assertTrue(self.hit("src/a.cpp", text, "int x;"), text)
        self.assertIsNone(self.hit("src/a.cpp", "int n = 1'000'000; // (\nint x;\n", "int x;"))

    def test_a_file_it_cannot_follow_counts(self):
        for path, text in (("cmake/A.cmake", "set(x 1)\nset(y (\n"), ("cmake/A.cmake", "set(x 1)\nendif()\n"),
                           ("cmake/A.cmake", "set(x 1)\nif(BUILD_TESTING)\n"), ("src/a.cpp", "int set(x 1);\n#endif\n")):
            self.assertTrue(self.hit(path, text, "set(x 1)"), text)

    def test_every_file_in_this_repository_can_be_followed(self):
        names = gate_scope.git("ls-files", "CMakeLists.txt", "cmake", "src", "app", "include", "tests").split("\n")
        checked = 0
        for name in names:
            cmake = bool(gate_scope.CMAKE.search(name))
            if not cmake and not gate_scope.CODE.search(name):
                continue
            text = Path(gate_scope.ROOT, name).read_text(encoding="utf-8")
            found, _ = gate_scope.linux_lines(text, cmake)
            self.assertLess(len(found), len(gate_scope.split(text)), name)
            checked += 1
        self.assertGreater(checked, 50)

    def test_known_neutral_code_does_not_ask(self):
        for text in ("#ifdef GLANCELOT_FS_WATCH_TESTING\nint x;\n#endif\n", "#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)\nint x;\n#endif\n",
                     "#ifndef NOMINMAX // int x;\n#define NOMINMAX\n#endif\n"):
            self.assertIsNone(self.hit("src/a.cpp", text, "int x;"), text)
        text = "if(GLANCELOT_BUILD_VIEWER)\n  if(BUILD_TESTING)\n    target_link_libraries(a PRIVATE Qt6::Test glancelot_core)\n  endif()\nendif()\n"
        self.assertIsNone(self.hit("CMakeLists.txt", text, "target_link"))

    def test_windows_block(self):
        text = "int a;\n#ifdef Q_OS_WIN\nint win;\n#endif\n"
        self.assertIsNone(self.reason("src/a.cpp", after=text, added=[2, 3, 4]), "a new Windows-only block")
        self.assertTrue(self.reason("src/a.cpp", after=text, added=[2, 4]), "code that Linux used to build")

    def test_new_places_and_names(self):
        for path in ("thirdparty/a.cpp", "config.json", "src/LinuxWatcher.cpp"):
            self.assertTrue(self.reason(path, status="A"), path)
        for path in ("src/new.cpp", "NOTES.md", "docs/a.json"):
            self.assertIsNone(self.reason(path, status="A"), path)
        self.assertTrue(self.reason("scripts/ci/gate_scope.py"))
        self.assertIsNone(gate_scope.file_reason("ui/A.qml", "A", "", "import QtQuick", set(), {1}, {"QtQuick"}))


class Repository(unittest.TestCase):
    def test_end_to_end(self):
        with tempfile.TemporaryDirectory() as folder:
            def run(*args):
                subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@example.invalid", "-c", "core.autocrlf=false",
                                "-c", "commit.gpgsign=false", *args], cwd=folder, check=True, capture_output=True)
            here, gate_scope.ROOT = os.getcwd(), None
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
                run("config", "color.ui", "always")
                Path("sub").mkdir(); os.chdir("sub"); gate_scope.ROOT = None
                self.assertTrue(gate_scope.reasons("main", "HEAD"), "from a subfolder, with colours always on")
                os.chdir(".."); run("checkout", "-q", "main"); run("checkout", "-qb", "drop")
                Path("a.cpp").rename("b_linux.cpp")
                run("add", "-A"); run("commit", "-qm", "four")
                self.assertTrue(gate_scope.reasons("main", "HEAD"))
            finally:
                os.chdir(here); gate_scope.ROOT = None


if __name__ == "__main__":
    unittest.main()
