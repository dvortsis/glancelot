"""Independently resolve packaged ELF dependencies with development Qt unavailable.

Nothing helps the package: LD_LIBRARY_PATH isn't set, and then it names a folder with other libraries of the same names."""
import argparse
import os
import re
import subprocess
import tempfile
from pathlib import Path
from artifacts import digest_file, encoded, require, verify_tree


def other_libraries(package, folder):
    """A stand-in for a person's own LD_LIBRARY_PATH with another Qt: empty files, so a program that takes one of them can't start."""
    folder.mkdir()
    for path in (package / "qt/lib").iterdir():
        (folder / path.name).touch()
    return str(folder)


def resolve(package, path, library_path):
    """What the loader finds for a file, or None after printing what is wrong."""
    env = {**os.environ, "PATH": "/usr/bin:/bin"}
    env.pop("LD_LIBRARY_PATH", None)
    if library_path: env["LD_LIBRARY_PATH"] = library_path

    def found(command, **more):
        process = subprocess.run(command, env={**env, **more}, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=30)
        return process.returncode == 0 and "not found" not in process.stdout, process.stdout

    passed, text = found(["ldd", str(path)])
    if not passed and path.parent != package / "bin":
        # A library without a run path of its own uses the program's. So let the program load it.
        loaded, listed = found([str(package / "bin/glancelot")], LD_TRACE_LOADED_OBJECTS="1", LD_PRELOAD=str(path))
        if loaded and str(path) in listed and "cannot be preloaded" not in listed: return listed
    if passed: return text
    print("Unresolved packaged ELF:", path.relative_to(package).as_posix(), "with another LD_LIBRARY_PATH" if library_path else "without LD_LIBRARY_PATH", flush=True)
    for line in text.splitlines():
        if "not found" in line or "error" in line: print(line.strip(), flush=True)
    return None


def audit(package, output):
    package, output = Path(package).resolve(), Path(output).resolve()
    manifest = verify_tree(package)
    require(not output.exists(), "dependency report already exists")
    with tempfile.TemporaryDirectory(prefix="glancelot-audit-") as temporary:
        reports = resolve_all(package, manifest, other_libraries(package, Path(temporary) / "other"))
    require(reports and (package / "bin/glancelot").is_file(), "no packaged ELF executables")
    output.write_bytes(encoded({"schema": 1, "passed": True, "target": manifest["target"], "elf_files": reports}))
    print("PASS independent ELF dependency closure; Qt/ICU resolve exclusively inside package, whatever LD_LIBRARY_PATH says")


def resolve_all(package, manifest, others):
    seen, reports = set(), []
    for row in manifest["files"]:
        path = package / row["path"]
        with path.open("rb") as source:
            if source.read(4) != b"\x7fELF": continue
        if row["sha256"] in seen: continue
        seen.add(row["sha256"])
        texts = [resolve(package, path, library_path) for library_path in (None, others)]
        require(None not in texts, "packaged ELF dependency missing")
        dependencies = []
        for line in "".join(texts).splitlines():
            match = re.match(r"\s*(\S+) => (/\S+) \(", line)
            if not match: continue
            name, resolved = match[1], Path(match[2]).resolve()
            require("/" not in name and "\\" not in name, "unsafe SONAME")
            inside = resolved.is_relative_to(package)
            if name.startswith(("libQt6", "libicu")):
                require(inside, "Qt/ICU resolved outside package")
            dependency = {"soname": name, "origin": "package" if inside else "system"}
            if dependency not in dependencies: dependencies.append(dependency)
        reports.append({"path": row["path"], "sha256": digest_file(path), "dependencies": dependencies})
    return reports


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path); parser.add_argument("output", type=Path)
    args = parser.parse_args(); audit(args.package, args.output)
