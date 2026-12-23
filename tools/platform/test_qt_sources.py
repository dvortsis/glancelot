"""The source download and the corrected Qt SBOM, on stubs and generated files. No network."""
import contextlib
import hashlib
import io
import json
import tempfile
import unittest
import urllib.request
from pathlib import Path
from unittest import mock
import fetch_source
import qt_sbom


class FetchTests(unittest.TestCase):
    DATA = b"generated archive bytes"

    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="glancelot-fetch-test-")
        self.addCleanup(temporary.cleanup)
        self.output = Path(temporary.name) / "cache" / "archive.tar"

    def fetch(self, *answers, data=DATA):
        """Each answer is the bytes that one attempt receives, or the error that it raises. Returns the attempts made."""
        answers = list(answers)
        made = []

        class Opener:
            def open(self, request, timeout):
                made.append(request.full_url)
                answer = answers.pop(0)
                if isinstance(answer, Exception):
                    raise answer
                stream = io.BytesIO(answer)
                stream.geturl = lambda: request.full_url
                return stream

        with mock.patch.object(urllib.request, "build_opener", lambda *handlers: Opener()), contextlib.redirect_stderr(io.StringIO()):
            fetch_source.fetch("https://example.test/archive.tar", self.output, len(data), hashlib.sha256(data).hexdigest(), wait=0)
        return len(made)

    def test_a_matching_file_is_kept(self):
        self.assertEqual(self.fetch(self.DATA), 1)
        self.assertEqual(self.output.read_bytes(), self.DATA)
        self.assertEqual([p.name for p in self.output.parent.iterdir()], ["archive.tar"])

    def test_errors_are_retried(self):
        self.assertEqual(self.fetch(OSError("down"), self.DATA[:-1], self.DATA), 3)
        self.assertEqual(self.output.read_bytes(), self.DATA)

    def test_nothing_unchecked_is_kept(self):
        for name, wrong in (("changed", b"X" + self.DATA[1:]), ("short", self.DATA[:-1]), ("long", self.DATA + b"X"), ("empty", b"")):
            with self.subTest(name), self.assertRaises(SystemExit):
                self.fetch(*[wrong] * fetch_source.ATTEMPTS)
            self.assertEqual(list(self.output.parent.iterdir()), [])

    def test_only_https_and_only_allowed_redirects(self):
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            fetch_source.fetch("http://example.test/a", self.output, 1, "0" * 64, wait=0)
        request = urllib.request.Request("https://example.test/a")
        redirect = lambda allowed, url: fetch_source.Redirects(allowed).redirect_request(request, None, 302, "Found", {}, url)
        self.assertEqual(redirect(True, "https://mirror.test/a").full_url, "https://mirror.test/a")
        for allowed, url in ((True, "http://mirror.test/a"), (True, "ftp://mirror.test/a"), (False, "https://mirror.test/a")):
            with self.subTest(url=url, allowed=allowed), self.assertRaises(ValueError):
                redirect(allowed, url)


ZLIB_IN_QT = "DocumentRef-qtbase:SPDXRef-Package-qtbase-qt-bundled-3rdparty-module-ZlibPrivate"


def generated_sbom():
    """The parts of Qt's document that the correction depends on."""
    def package(key, version="6.8.3"):
        return {"SPDXID": key, "name": key, "versionInfo": version, "supplier": "Organization: TheQtCompany", "copyrightText": "c",
                "licenseConcluded": "L", "downloadLocation": "git://x"}
    prefix = "SPDXRef-Package-qtimageformats"
    packages = [package(prefix), package(qt_sbom.PLUGIN), package(qt_sbom.LIBTIFF, "4.7.0"),
                package(prefix + "-qt-plugin-QICNSPlugin"), package(prefix + "-qt-plugin-QTgaPlugin")]
    files, relationships = [], []
    for plugin, name in (("QTiffPlugin", "qtiff"), ("QICNSPlugin", "qicns"), ("QTgaPlugin", "qtga")):
        key = f"SPDXRef-PackagedFile-qt-plugin-{plugin}-RelWithDebInfo"
        files.append({"SPDXID": key, "fileName": f"./plugins/imageformats/{name}.dll",
                      "checksums": [{"algorithm": "SHA1", "checksumValue": hashlib.sha1(name.encode()).hexdigest()}]})
        relationships += [{"spdxElementId": prefix, "relationshipType": "CONTAINS", "relatedSpdxElement": f"{prefix}-qt-plugin-{plugin}"},
                          {"spdxElementId": f"{prefix}-qt-plugin-{plugin}", "relationshipType": "CONTAINS", "relatedSpdxElement": key}]
    relationships.append({"spdxElementId": qt_sbom.PLUGIN, "relationshipType": "DEPENDS_ON", "relatedSpdxElement": ZLIB_IN_QT})
    return {"name": "qtimageformats", "documentNamespace": "https://qt.io/spdxdocs/qtimageformats-6.8.3",
            "creationInfo": {"creators": ["Organization: TheQtCompany"], "comment": ""},
            "packages": packages, "files": files, "relationships": relationships}


class SbomTests(unittest.TestCase):
    SOURCES = {"qtimageformats": {"version": "6.8.3", "url": "https://q.test/q.tar.xz", "sha256": "1" * 64},
               "libtiff": {"version": "9.9.9", "url": "https://t.test/t.tar.gz", "sha256": "2" * 64}, "zlib": "qt"}

    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="glancelot-sbom-test-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.qt = self.root / "qt"
        self.qt.mkdir()
        self.plugin = self.root / "qtiff.dll"
        self.plugin.write_bytes(b"rebuilt plugin")
        for name in ("qtbase-6.8.3.spdx.json", "qtimageformats-6.8.3.spdx", "qtimageformats-6.8.3.source.spdx"):
            (self.qt / name).write_bytes(b"as published\n")
        (self.qt / "qtimageformats-6.8.3.spdx.json").write_text(json.dumps(generated_sbom()), encoding="utf-8")

    def test_only_the_corrected_document_describes_the_module(self):
        qt_sbom.write(self.qt, self.plugin, self.SOURCES, self.root / "out")
        self.assertEqual(sorted(p.name for p in (self.root / "out").iterdir()),
                         ["qtbase-6.8.3.spdx.json", "qtimageformats-6.8.3-glancelot.spdx.json"])
        self.assertEqual((self.root / "out/qtbase-6.8.3.spdx.json").read_bytes(), b"as published\n")
        text = (self.root / "out/qtimageformats-6.8.3-glancelot.spdx.json").read_text(encoding="utf-8")
        document = json.loads(text)
        packages = {p["SPDXID"]: p for p in document["packages"]}
        libtiff = packages[qt_sbom.LIBTIFF]
        self.assertEqual((libtiff["versionInfo"], libtiff["downloadLocation"]), ("9.9.9", "https://t.test/t.tar.gz"))
        self.assertNotIn("4.7.0", text)
        self.assertFalse(any("QICNSPlugin" in key for key in packages))
        self.assertNotIn("qicns", text)
        files = {f["fileName"]: f for f in document["files"]}
        self.assertEqual(sorted(files), ["./plugins/imageformats/qtga.dll", "./plugins/imageformats/qtiff.dll"])
        digests = {c["algorithm"]: c["checksumValue"] for c in files["./plugins/imageformats/qtiff.dll"]["checksums"]}
        self.assertEqual(digests, {"SHA1": hashlib.sha1(b"rebuilt plugin").hexdigest(), "SHA256": hashlib.sha256(b"rebuilt plugin").hexdigest()})
        known = {ZLIB_IN_QT} | set(packages) | {f["SPDXID"] for f in document["files"]}
        for relationship in document["relationships"]:
            self.assertLessEqual({relationship["spdxElementId"], relationship["relatedSpdxElement"]}, known)
        self.assertNotEqual(document["documentNamespace"], generated_sbom()["documentNamespace"])

    def test_the_systems_zlib_has_no_stated_version(self):
        document = generated_sbom()
        document["packages"].append({"SPDXID": qt_sbom.SYSTEM_ZLIB, "name": "WrapZLIB", "versionInfo": "0.0.1"})
        corrected = qt_sbom.correct(document, self.plugin, {**self.SOURCES, "zlib": "system"})
        entry, = [p for p in corrected["packages"] if p["SPDXID"] == qt_sbom.SYSTEM_ZLIB]
        self.assertEqual(entry["name"], "zlib")
        self.assertNotIn("versionInfo", entry)
        with self.assertRaises(ValueError): qt_sbom.correct(generated_sbom(), self.plugin, {**self.SOURCES, "zlib": "system"})

    def test_refusals(self):
        with self.assertRaises(ValueError): qt_sbom.correct(generated_sbom(), self.plugin, {**self.SOURCES, "zlib": "other"})
        (self.root / "exists").mkdir()
        with self.assertRaises(ValueError): qt_sbom.write(self.qt, self.plugin, self.SOURCES, self.root / "exists")
        (self.qt / "qtimageformats-6.8.3.spdx.json").write_text('{"packages": [], "files": []}', encoding="utf-8")
        with self.assertRaises(ValueError): qt_sbom.write(self.qt, self.plugin, self.SOURCES, self.root / "out")
        (self.qt / "qtimageformats-6.8.3.spdx.json").unlink()
        with self.assertRaises(ValueError): qt_sbom.write(self.qt, self.plugin, self.SOURCES, self.root / "out")
        self.assertFalse((self.root / "out").exists())


if __name__ == "__main__":
    unittest.main()
