"""The packaging steps for the TIFF plugin, the check of its source archives and the notices, on made-up files. No network."""
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock
import notices
import stage_linux
from test_artifacts import ArtifactsTests  # noqa: F401 -- so that the suite runs them too

REPO = Path(__file__).resolve().parents[2]
CMAKE = os.environ.get("GLANCELOT_CMAKE") or shutil.which("cmake")
SHIPPED = ("qgif", "qico", "qjpeg", "qtga", "qtiff", "qwbmp", "qwebp")


def run_cmake(*arguments):
    result = subprocess.run([CMAKE, *arguments], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=60)
    return result.returncode, " ".join(result.stdout.split())  # CMake wraps long messages


class Folder(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="glancelot-packaging-test-")
        self.addCleanup(temporary.cleanup)
        self.work = Path(temporary.name).resolve()

    def write(self, path, text):
        path = self.work / path
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(text.encode())
        return path


class StagingTests(Folder):
    """Qt's plugin folder holds every plugin, its own TIFF one included; the build folder holds the one that ships."""

    def setUp(self):
        super().setUp()
        for name in (*SHIPPED, "qicns"):
            self.write(f"qt/plugins/imageformats/lib{name}.so", "from Qt")
        self.write("qt/plugins/xcbglintegrations/libqxcb-glx-integration.so", "from Qt")
        self.write("build/qt/plugins/imageformats/libqtiff.so", "from this build")
        self.write("build/CMakeCache.txt", f"CMAKE_COMMAND:INTERNAL={Path(CMAKE).as_posix()}\n")

    def check_result(self, folder):
        self.assertEqual({p.name for p in folder.iterdir()}, {f"lib{name}.so" for name in SHIPPED})
        self.assertEqual((folder / "libqtiff.so").read_text(), "from this build")

    def stage(self):
        stage_linux.copy_plugins(REPO, self.work / "build", self.work / "qt", self.work / "package")

    def test_package(self):
        self.stage()
        self.check_result(self.work / "package/imageformats")
        self.assertTrue((self.work / "package/xcbglintegrations/libqxcb-glx-integration.so").is_file())

    def test_package_without_the_copy_step(self):
        with mock.patch.object(stage_linux.shutil, "copy2"), self.assertRaises(subprocess.CalledProcessError):
            self.stage()
        code, output = run_cmake(f"-DGLANCELOT_PLUGIN_DIR={self.work / 'package/imageformats'}", "-P", str(REPO / "cmake/ImagePlugins.cmake"))
        self.assertNotEqual(code, 0)
        self.assertIn("Missing: [qtiff]. Not on the list: [].", output)

    def docker_stage(self, copy):
        """Do what the qt-runtime stage of the Dockerfile does to the plugin folder, then run the list check."""
        text = (REPO / "Dockerfile").read_text(encoding="utf-8")
        steps = re.search(r"^FROM qt AS qt-runtime\n(.*?)^FROM ", text, re.M | re.S)[1].splitlines()
        folder = self.work / "qt/plugins/imageformats"
        checked = False
        for step in steps:
            words = step.split()
            if words[:2] == ["RUN", "rm"]:
                for name in words[2:]:
                    (folder / Path(name).name).unlink()
            elif copy and words[:2] == ["COPY", "--from=build"] and words[2].endswith("/libqtiff.so"):
                shutil.copyfile(self.work / words[2].lstrip("/"), folder / Path(words[3]).name)
            elif "ImagePlugins.cmake" in step and words[0] == "RUN":
                checked = True
                code, output = run_cmake(f"-DGLANCELOT_PLUGIN_DIR={folder}", "-P", str(REPO / "cmake/ImagePlugins.cmake"))
        self.assertTrue(checked, "the qt-runtime stage no longer checks the plugin list")
        return folder, code, output

    @unittest.skipUnless((REPO / "Dockerfile").is_file(), "the image's build stage has no Dockerfile")
    def test_image(self):
        folder, code, output = self.docker_stage(copy=True)
        self.assertEqual(code, 0, output)
        self.check_result(folder)

    @unittest.skipUnless((REPO / "Dockerfile").is_file(), "the image's build stage has no Dockerfile")
    def test_image_without_the_copy_step(self):
        _, code, output = self.docker_stage(copy=False)
        self.assertNotEqual(code, 0)
        self.assertIn("Missing: [qtiff]. Not on the list: [].", output)


class SourceTests(Folder):
    """cmake/TiffSources.cmake with the pin of a generated file, and a stand-in for the download."""

    GOOD = "generated archive"
    CHANGED = "Generated archive"

    def verify(self, cached, served, size=len(GOOD)):
        """The cache holds `cached`; a download delivers `served` and always reports success."""
        self.write("tools/platform/fetch_source.py", "import sys\nfrom pathlib import Path\nhere = Path(__file__).parent\n"
                   "(here / 'called').touch()\nif (here / 'served').exists():\n"
                   "    Path(sys.argv[sys.argv.index('--output') + 1]).write_bytes((here / 'served').read_bytes())\n")
        if served is not None:
            self.write("tools/platform/served", served)
        archive = self.work / "cache/archive.tar"
        archive.parent.mkdir()
        if cached is not None:
            self.write("cache/archive.tar", cached)
        script = self.write("cmake/case.cmake", f'''include("{(REPO / "cmake/TiffSources.cmake").as_posix()}")
set(GLANCELOT_TIFF_SOURCES_DIR "${{CMAKE_CURRENT_LIST_DIR}}")
set(GLANCELOT_TIFF_SOURCES made_up)
set(GLANCELOT_made_up_URL https://example.test/archive.tar)
set(GLANCELOT_made_up_SIZE {size})
set(GLANCELOT_made_up_SHA256 {hashlib.sha256(self.GOOD.encode()).hexdigest()})
glancelot_source_archive(archive made_up "${{CMAKE_CURRENT_LIST_DIR}}/../cache")
message(STATUS "accepted")
''')
        code, output = run_cmake(f"-DPython3_EXECUTABLE={Path(sys.executable).as_posix()}", "-P", str(script))
        self.assertEqual(code == 0, "accepted" in output, output)
        if code:
            self.assertIn("archive.tar could not be downloaded and verified", output)
        return code == 0, (self.work / "tools/platform/called").exists(), archive

    def test_a_matching_archive_is_used(self):
        accepted, downloaded, _ = self.verify(self.GOOD, None)
        self.assertEqual((accepted, downloaded), (True, False))

    def test_wrong_checksum_is_replaced(self):
        accepted, downloaded, archive = self.verify(self.CHANGED, self.GOOD)
        self.assertEqual((accepted, downloaded, archive.read_text()), (True, True, self.GOOD))

    def test_wrong_checksum_is_refused(self):
        self.assertEqual(len(self.CHANGED), len(self.GOOD))
        accepted, downloaded, _ = self.verify(self.CHANGED, self.CHANGED)
        self.assertEqual((accepted, downloaded), (False, True))

    def test_wrong_size_is_refused(self):  # the checksum matches, so only the size can refuse it
        accepted, downloaded, _ = self.verify(self.GOOD, self.GOOD, size=len(self.GOOD) + 1)
        self.assertEqual((accepted, downloaded), (False, True))

    def test_a_file_that_does_not_match_is_not_kept(self):
        accepted, _, archive = self.verify(self.CHANGED, None)
        self.assertEqual((accepted, archive.exists()), (False, False))


class InstallerTests(unittest.TestCase):
    """What the installer's script says twice, or says about the app. Only Inno Setup on Windows can try the rest."""

    def test_names_agree(self):
        script = (REPO / "tools/platform/installer.iss").read_text(encoding="utf-8")
        check = (REPO / "tools/platform/windows_installer_check.ps1").read_text(encoding="utf-8")
        mutex = re.search(r"^AppMutex=(\S+)$", script, re.M)[1]
        self.assertIn(f'L"{mutex}"', (REPO / "app/startup_intent.cpp").read_text(encoding="utf-8"))
        self.assertIn("{" + re.search(r'#define Id "([0-9A-F-]{36})"', script)[1] + "}_is1", check)
        self.assertIn("PrivilegesRequired=lowest\n", script)
        # Folders are only ever deleted by name, and the program's own only where Glancelot is.
        for line in re.findall(r"^Type: .*$", script, re.M):
            self.assertRegex(line, r'^Type: filesandordirs; Name: "(\{app\}\\[a-z-]+"; Check: HoldsGlancelot|\{#Settings\}\\cache")$')


class NoticeTests(Folder):
    """A package with two made-up Qt libraries. The first one has a part inside it, which has a part of its own."""

    COMMERCIAL = "LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-3.0-only"

    def setUp(self):
        super().setUp()
        self.root = self.work / "package"
        bundled, source = "SPDXRef-Package-qtbase-qt-bundled-3rdparty-module-BundledMade", "SPDXRef-Package-qtbase-qt-3rdparty-sources-Core-Attribution-up"
        self.document = {
            "packages": [
                {"SPDXID": "core", "name": "Core", "versionInfo": "6.8.3", "licenseConcluded": self.COMMERCIAL, "copyrightText": "Copyright Qt"},
                {"SPDXID": "plugin", "name": "Plugin", "versionInfo": "6.8.3", "licenseConcluded": self.COMMERCIAL, "copyrightText": "Copyright Qt"},
                {"SPDXID": bundled, "name": "BundledMade", "versionInfo": "1.2", "licenseConcluded": "BSD-3-Clause", "copyrightText": "Copyright Made Inc.\nand others"},
                {"SPDXID": source, "name": "Core_Attribution_up", "versionInfo": "unknown", "licenseConcluded": "LicenseRef-Up", "copyrightText": "Copyright Up"},
                {"SPDXID": "SPDXRef-Package-qtbase-system-3rdparty-System", "name": "System", "licenseConcluded": "NOASSERTION"}],
            "files": [{"SPDXID": "f1", "fileName": "./lib/libQt6Core.so.6.8.3"}, {"SPDXID": "f2", "fileName": "./plugins/made/up.dll"}],
            "hasExtractedLicensingInfos": [{"licenseId": "LicenseRef-Up", "extractedText": "the text of a made-up licence"},
                                           {"licenseId": "LicenseRef-Qt-Commercial", "extractedText": "not for us"}],
            "relationships": [
                {"spdxElementId": "core", "relationshipType": "CONTAINS", "relatedSpdxElement": "f1"},
                {"spdxElementId": "plugin", "relationshipType": "CONTAINS", "relatedSpdxElement": "f2"},
                {"spdxElementId": "core", "relationshipType": "DEPENDS_ON", "relatedSpdxElement": "SPDXRef-Package-qtbase-system-3rdparty-System"},
                {"spdxElementId": "core", "relationshipType": "DEPENDS_ON", "relatedSpdxElement": bundled},
                {"spdxElementId": "plugin", "relationshipType": "DEPENDS_ON", "relatedSpdxElement": "DocumentRef-qtbase:core"},
                {"spdxElementId": bundled, "relationshipType": "DEPENDS_ON", "relatedSpdxElement": "DocumentRef-qtbase:" + source}]}
        self.write("package/qt/lib/libQt6Core.so.6", "\x7fELF made up")
        self.write("package/plugins/made/up.dll", "MZ made up")
        self.write("package/bin/glancelot", "\x7fELF made up")
        self.write("package/README.md", "not a program")

    def notices(self, complete=False):
        self.write("package/qt-sbom/made-up.spdx.json", json.dumps(self.document))
        missing = notices.write(self.root, complete)
        return missing, (self.root / "licenses/COMPONENTS.md").read_text(encoding="utf-8")

    def test_every_file_and_the_parts_inside_it(self):
        missing, text = self.notices(complete=True)
        self.assertEqual(missing, [])
        for line in ("| `qt/lib/libQt6Core.so.6` | Qt | 6.8.3 | LGPL-3.0-only OR GPL-3.0-only |", "| `plugins/made/up.dll` | Qt | 6.8.3 | LGPL-3.0-only OR GPL-3.0-only |",
                     "| `bin/glancelot` | Glancelot |  | GPL-3.0-or-later |", "### Made 1.2", "    Copyright Made Inc.", "    and others", "### up", "    Copyright Up"):
            self.assertIn(line, text.splitlines())
        self.assertEqual(text.count("In: `libQt6Core.so.6`\n"), 2)
        self.assertNotIn("README", text)
        self.assertNotIn("System", text)
        self.assertEqual({path.name for path in (self.root / "licenses").iterdir()}, {"COMPONENTS.md", "BSD-3-Clause.txt", "LGPL-3.0-only.txt", "LicenseRef-Up.txt"})
        self.assertEqual((self.root / "licenses/LicenseRef-Up.txt").read_text(), "the text of a made-up licence\n")

    def test_a_program_file_without_an_entry_stops_the_package(self):
        self.write("package/bin/unheard-of.dll", "MZ made up")
        with self.assertRaisesRegex(ValueError, "no notice entry for: bin/unheard-of.dll$"):
            self.notices()
        self.assertFalse((self.root / "licenses").exists())

    def test_a_missing_text_stops_only_a_release(self):
        self.document["packages"][2]["licenseConcluded"] = "BSD-3-Clause AND Made-Up-1.0"
        with self.assertRaisesRegex(ValueError, "Made-Up-1.0"):
            self.notices(complete=True)
        missing, text = self.notices()
        self.assertEqual(missing, ["Made-Up-1.0"])
        self.assertIn("**This isn't a release: these texts are still missing:** Made-Up-1.0", text)

    def test_a_licence_that_nobody_confirmed_stops_a_release(self):
        self.write("package/bin/msvcp140.dll", "MZ made up")
        with self.assertRaisesRegex(ValueError, "NOASSERTION"):
            self.notices(complete=True)

    def test_licence_expressions(self):
        for expression, used, missing in (("A", "A", ""), ("X", "", "X"), ("X OR A", "A", ""), ("X OR Y", "", "X"), ("A AND X", "A", "X"),
                                          ("LicenseRef-Qt-Commercial OR B OR A", "B", ""), ("(X OR A) AND B", "AB", ""), ("A WITH X", "A", "X"), ("X AND A OR B", "B", "")):
            self.assertEqual(notices.licences(expression, {"A", "B"}), (set(used), set(missing)), expression)
        with self.assertRaises(ValueError):
            notices.licences("LicenseRef-Qt-Commercial", {"LicenseRef-Qt-Commercial"})


if __name__ == "__main__":
    unittest.main()
