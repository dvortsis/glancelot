"""Write the notices of a package from the program files that it really holds.

Every program file (PE or ELF) must be known, from Qt's SBOM documents in the package or from OTHER below. The folder `licenses` of the
package gets COMPONENTS.md, with the versions, copyright lines and licences of each file and of the parts inside it, and the licence texts.
"""
import argparse
import json
import re
import shutil
from pathlib import Path

TEXTS = Path(__file__).resolve().parent / "licenses"
GPL = {"GPL-3.0-only", "GPL-3.0-or-later", "GPL-2.0-or-later"}  # the package's own LICENSE
NOT_OURS = {"LicenseRef-Qt-Commercial"}  # the alternative that we don't use
# Program files that Qt's documents don't describe: (path, component, licence, copyright). A licence that nobody has confirmed yet is
# NOASSERTION, which a release and a release candidate refuse.
OTHER = (
    (r"bin/glancelot(-decoder)?(\.exe)?", "Glancelot", "GPL-3.0-or-later", "The Glancelot project"),
    (r"bin/(concrt|msvcp|vccorlib|vcruntime)140[a-z0-9_]*\.dll", "Microsoft Visual C++ runtime", "NOASSERTION", "Microsoft Corporation"),
    (r"qt/lib/libicu(data|i18n|uc)\.so\.\d+", "ICU, as it comes with Qt's Linux libraries", "NOASSERTION", "NOASSERTION"),
)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def program_files(root):
    found = []
    for path in sorted(Path(root).rglob("*")):
        if path.is_file():
            with path.open("rb") as source:
                start = source.read(4)
            if start[:2] == b"MZ" or start == b"\x7fELF":
                found.append(path.relative_to(root).as_posix())
    return found


def key(path):
    """The same key for a file in a package and in Qt's documents: lib/libQt6Core.so.6 and ./lib/libQt6Core.so.6.8.3 are one file."""
    return re.sub(r"\.so(\.\d+)*$", ".so", path.removeprefix("./").removeprefix("qt/").lower())


class Sbom:
    def __init__(self, folder):
        self.packages, self.files, self.needs, self.texts = {}, {}, {}, {}
        for path in sorted(Path(folder).glob("*.spdx.json")):
            document = json.loads(path.read_text(encoding="utf-8"))
            names = {f["SPDXID"]: f["fileName"] for f in document.get("files", [])}
            self.packages.update({package["SPDXID"]: package for package in document["packages"]})
            self.texts.update({row["licenseId"]: row["extractedText"] for row in document.get("hasExtractedLicensingInfos", [])})
            for row in document["relationships"]:
                subject, other = row["spdxElementId"], row["relatedSpdxElement"].rpartition(":")[2]
                if row["relationshipType"] == "CONTAINS" and other in names:
                    self.files[key(names[other])] = subject
                elif row["relationshipType"] == "DEPENDS_ON":
                    self.needs.setdefault(subject, set()).add(other)

    def parts(self, package):
        """What is compiled into a file. Other Qt modules are files of their own, and the system's libraries aren't shipped."""
        found, queue = set(), [package]
        while queue:
            for other in self.needs.get(queue.pop(), ()):
                if other not in found and ("-qt-bundled-3rdparty-" in other or "-qt-3rdparty-sources-" in other):
                    found.add(other)
                    queue.append(other)
        return found


def licences(expression, known):
    """(identifiers whose texts go along, identifiers without a text) for an SPDX expression. Of alternatives, the first complete one."""
    def split(text, word):
        depth, pieces = 0, [[]]
        for token in re.findall(r"[()]|[^\s()]+", text):
            depth += (token == "(") - (token == ")")
            if token == word and depth == 0:
                pieces.append([])
            else:
                pieces[-1].append(token)
        return [" ".join(piece) for piece in pieces]

    expression = expression.strip()
    options = [option for option in split(expression, "OR") if option not in NOT_OURS]
    if len(options) != 1 or options[0] != expression:
        require(options, f"no usable licence in {expression!r}")
        results = [licences(option, known) for option in options]
        return next((result for result in results if not result[1]), results[0])
    for word in ("AND", "WITH"):
        pieces = split(expression, word)
        if len(pieces) > 1:
            results = [licences(piece, known) for piece in pieces]
            return set().union(*(r[0] for r in results)), set().union(*(r[1] for r in results))
    if expression.startswith("(") and expression.endswith(")"):
        return licences(expression[1:-1], known)
    return ({expression}, set()) if expression in known else (set(), {expression})


def label(package):
    name = package["name"].rpartition("_Attribution_")[2].removeprefix("Bundled").removesuffix("Private")
    version = package.get("versionInfo", "")
    return name, "" if version in ("", "unknown") else version


def for_people(cache):
    """Whether the build with these CMake cache values is a release or a release candidate. The suffix alone can make a candidate."""
    return cache.get("GLANCELOT_BUILD_KIND") in ("release", "rc") or cache.get("GLANCELOT_VERSION_SUFFIX", "").startswith("-rc.")


def write(root, complete=False):
    """Returns the licences without a text. With `complete`, as for a release or a release candidate, there may be none."""
    root = Path(root)
    output = root / "licenses"
    require(not output.exists(), "the package has notices already")
    sbom = Sbom(root / "qt-sbom")
    files = program_files(root)
    require(files, "no program files in the package")
    rows, parts, unknown = [], {}, []
    for name in files:
        package = sbom.files.get(key(name))
        other = next((row for row in OTHER if re.fullmatch(row[0], name, re.IGNORECASE)), None)
        if other:
            rows.append((name, other[1], "", other[2], other[3]))
        elif package:
            data = sbom.packages[package]
            rows.append((name, "Qt", label(data)[1], data["licenseConcluded"].removeprefix("LicenseRef-Qt-Commercial OR "), data.get("copyrightText", "NOASSERTION")))
            for part in sbom.parts(package):
                data = sbom.packages[part]
                value = (*label(data), data["licenseConcluded"], data.get("copyrightText", "NOASSERTION"))
                parts.setdefault(value, set()).add(name)
        else:
            unknown.append(name)
    require(not unknown, "no notice entry for: " + ", ".join(unknown))

    texts = {path.stem for path in TEXTS.glob("*.txt")}
    known = GPL | texts | (set(sbom.texts) - NOT_OURS)
    used, missing = set(), set()
    for expression in {row[3] for row in rows} | {value[2] for value in parts}:
        found, absent = licences(expression, known)
        used |= found
        missing |= absent
    require(not (complete and missing), "a release or a release candidate needs the texts of these licences (tools/platform/licenses): " + ", ".join(sorted(missing)))

    lines = ["# The software in this package", "", "`tools/platform/notices.py` wrote this list from the files in the package and from Qt's own lists in `qt-sbom`.",
             "THIRD_PARTY_NOTICES.md says where the sources are. Of several licences joined by OR, the first one whose text is here applies.",
             "", "## Program files", "", "| File | Part of | Version | Licence |", "| --- | --- | --- | --- |"]
    lines += [f"| `{name}` | {component} | {version} | {licence} |" for name, component, version, licence, _ in rows]
    holders = sorted({(component, line.strip()) for _, component, _, _, text in rows for line in text.splitlines() if line.strip()})
    lines += ["", "Copyright:", "", *(f"- {component}: {line}" for component, line in holders if line != "NOASSERTION")]
    lines += ["", "## Inside those files", ""]
    for (name, version, licence, holder), inside in sorted(parts.items()):
        lines += [f"### {name} {version}".rstrip(), "", "In: " + ", ".join(f"`{Path(path).name}`" for path in sorted(inside)), "", f"Licence: {licence}", "",
                  *("    " + line for line in holder.splitlines()), ""]
    lines += ["## Licence texts", "", "The GPL is the file LICENSE. The others are in this folder:", ""]
    output.mkdir()
    for name in sorted(used - GPL):
        if name in texts:
            shutil.copyfile(TEXTS / f"{name}.txt", output / f"{name}.txt")
        else:
            (output / f"{name}.txt").write_text(sbom.texts[name] + "\n", encoding="utf-8", newline="\n")
        lines.append(f"- [{name}]({name}.txt)")
    if missing:
        lines += ["", "**This package isn't for publishing: these texts are still missing:** " + ", ".join(sorted(missing))]
    (output / "COMPONENTS.md").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    return sorted(missing)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path, help="the folder of a package that isn't sealed yet")
    parser.add_argument("--complete", action="store_true", help="fail when the text of a licence is missing, as for a release or a release candidate")
    args = parser.parse_args()
    missing = write(args.package, args.complete)
    print("PASS every program file has a notice" + ("; not for publishing, texts missing: " + ", ".join(missing) if missing else ""))


if __name__ == "__main__":
    main()
