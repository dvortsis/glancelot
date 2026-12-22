"""Copy Qt's SBOM folder for a package and correct the part about the image formats.

Glancelot ships Qt Image Formats 6.8.3 with two differences: the TIFF plugin is rebuilt with a newer libtiff
(cmake/TiffPlugin.cmake) and the ICNS plugin is left out. Qt describes that module in three documents. This writes one
corrected JSON document instead, with its own namespace; the other modules' documents are copied unchanged.
"""
import argparse
import hashlib
import json
import shutil
import uuid
from pathlib import Path

MODULE = "qtimageformats-6.8.3"
PLUGIN = "SPDXRef-Package-qtimageformats-qt-plugin-QTiffPlugin"
LIBTIFF = "SPDXRef-Package-qtimageformats-qt-3rdparty-sources-QTiffPlugin-Attribution-libtiff"
SYSTEM_ZLIB = "SPDXRef-Package-glancelot-system-zlib"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def verification_code(files):
    """SPDX 2.3, 7.9: SHA-1 over the sorted SHA-1 values of a package's files."""
    values = sorted(c["checksumValue"] for f in files for c in f["checksums"] if c["algorithm"] == "SHA1")
    return {"packageVerificationCodeValue": hashlib.sha1("".join(values).encode()).hexdigest()}


def correct(document, plugin, sources):
    """The module's document for the shipped plugin file. sources: {"qtimageformats"|"libtiff": {version, url, sha256}, "zlib": "qt"|"system"}."""
    packages = {package["SPDXID"]: package for package in document["packages"]}
    require({PLUGIN, LIBTIFF, "SPDXRef-Package-qtimageformats"} <= set(packages), "unexpected Qt Image Formats SBOM")
    data = plugin.read_bytes()
    shipped = {"SPDXID": "SPDXRef-PackagedFile-glancelot-QTiffPlugin", "fileName": f"./plugins/imageformats/{plugin.name}",
               "checksums": [{"algorithm": name, "checksumValue": hashlib.new(name, data).hexdigest()} for name in ("SHA1", "SHA256")],
               "copyrightText": packages[PLUGIN]["copyrightText"], "fileTypes": ["BINARY"],
               "licenseConcluded": packages[PLUGIN]["licenseConcluded"], "licenseInfoInFiles": ["NOASSERTION"]}
    # Qt's ICNS plugin and Qt's own build of the TIFF plugin aren't shipped.
    gone = {key for key in packages if "QICNSPlugin" in key}
    gone |= {f["SPDXID"] for f in document["files"] if "QICNSPlugin" in f["SPDXID"] or "QTiffPlugin" in f["SPDXID"]}
    require(any("QICNSPlugin" in key for key in gone) and any("QTiffPlugin" in key for key in gone), "expected plugin files absent")
    document["packages"] = [package for package in document["packages"] if package["SPDXID"] not in gone]
    document["files"] = [f for f in document["files"] if f["SPDXID"] not in gone] + [shipped]
    document["relationships"] = [r for r in document["relationships"]
                                 if r["spdxElementId"] not in gone and r["relatedSpdxElement"] not in gone]
    document["relationships"] += [
        {"spdxElementId": PLUGIN, "relationshipType": "CONTAINS", "relatedSpdxElement": shipped["SPDXID"]},
        {"spdxElementId": shipped["SPDXID"], "relationshipType": "GENERATED_FROM", "relatedSpdxElement": LIBTIFF}]
    for key, name in ((PLUGIN, "qtimageformats"), (LIBTIFF, "libtiff")):
        packages[key].update(versionInfo=sources[name]["version"], downloadLocation=sources[name]["url"],
                             supplier="NOASSERTION", checksums=[{"algorithm": "SHA256", "checksumValue": sources[name]["sha256"]}])
    packages[PLUGIN]["comment"] = "Built by Glancelot from the unmodified source archives at downloadLocation (cmake/TiffPlugin.cmake)."
    packages[LIBTIFF]["comment"] = "Compiled into the QTiffPlugin file."
    packages[LIBTIFF]["externalRefs"] = [
        {"referenceCategory": "SECURITY", "referenceType": "cpe23Type",
         "referenceLocator": f"cpe:2.3:a:libtiff:libtiff:{sources['libtiff']['version']}:*:*:*:*:*:*:*"}]
    require(sources["zlib"] in ("qt", "system"), "unknown origin of zlib")
    if sources["zlib"] == "system":  # Qt's Linux binaries: not in the package, so no version can be stated
        document["relationships"] = [r for r in document["relationships"]
                                     if not (r["spdxElementId"] == PLUGIN and "zlib" in r["relatedSpdxElement"].lower())]
        document["packages"].append({"SPDXID": SYSTEM_ZLIB, "name": "zlib", "downloadLocation": "NOASSERTION", "filesAnalyzed": False,
            "supplier": "NOASSERTION", "copyrightText": "NOASSERTION", "licenseConcluded": "Zlib", "licenseDeclared": "Zlib",
            "comment": "The system's libz.so.1, loaded at run time. The Linux distribution supplies and updates it."})
        document["relationships"].append({"spdxElementId": PLUGIN, "relationshipType": "DEPENDS_ON", "relatedSpdxElement": SYSTEM_ZLIB})
    packages[PLUGIN]["packageVerificationCode"] = verification_code([shipped])
    packages["SPDXRef-Package-qtimageformats"]["packageVerificationCode"] = verification_code(document["files"])
    document["name"] = f"{MODULE}-glancelot"
    content = json.dumps([document["packages"], document["files"]], sort_keys=True)
    document["documentNamespace"] += "-glancelot-" + str(uuid.uuid5(uuid.NAMESPACE_URL, content))
    document["creationInfo"]["creators"].append("Tool: glancelot-tools/platform/qt_sbom.py")
    document["creationInfo"]["comment"] = ("Derived from Qt's own document for this module: the TIFF plugin is rebuilt and "
        "the ICNS plugin is left out. Everything else is as Qt published it.")
    return document


def write(source, plugin, sources, output):
    source, plugin, output = Path(source), Path(plugin), Path(output)
    require(not output.exists(), "SBOM output must be new")
    original = source / f"{MODULE}.spdx.json"
    require(original.is_file(), "Qt Image Formats SBOM absent")
    corrected = correct(json.loads(original.read_text(encoding="utf-8")), plugin, sources)
    shutil.copytree(source, output, ignore=lambda folder, names: [name for name in names if name.startswith("qtimageformats-")])
    (output / f"{MODULE}-glancelot.spdx.json").write_text(json.dumps(corrected, indent=2) + "\n", encoding="utf-8", newline="\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qt-sbom", type=Path, required=True)
    parser.add_argument("--plugin", type=Path, required=True, help="the qtiff plugin that the package holds")
    parser.add_argument("--sources", type=Path, required=True, help="tiff-sources.json from the build folder")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    write(args.qt_sbom, args.plugin, json.loads(args.sources.read_text(encoding="utf-8")), args.output)


if __name__ == "__main__":
    main()
