#!/usr/bin/env python3
"""REL-01: print the `docker build` provenance arguments for this checkout, one token per line.

The Docker context has no .git, so the image learns its commit, version and build time from build args
(docs/RELEASING.md "Build provenance"). This prints them from the root CMakeLists.txt project() version, the
given pre-release suffix, `git rev-parse HEAD` and one UTC instant, which is passed both as SOURCE_DATE_EPOCH (the
binary's build time) and as the created label, so the two agree. The Dockerfile checks the labels against the binary.

docs/RELEASING.md has the commands. Run this first and `docker build` only if it succeeds: inside
`docker build $(...)` a refusal would leave a plain `docker build .`, which works and looks like a release.

--image NAME adds `-t NAME:<version>` and `-t NAME:sha-<full SHA>` tags. A local build, or one from a modified tree,
gets the single tag NAME:<version>-local, -modified or -local-modified instead, and a warning.
"""
from __future__ import annotations

import argparse
import datetime
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SUFFIX = re.compile(r"^-(rc|dev)\.(0|[1-9][0-9]*)$")
FULL_SHA = re.compile(r"^([0-9a-f]{40}|[0-9a-f]{64})$")


# The files a build reads, as Git pathspecs: GLANCELOT_PROVENANCE_SHIPPED_PATHS in cmake/ProvenanceGenerate.cmake.
SHIPPED_PATHS = ["app", "assets", "cmake", "include", "src", "ui", ":(glob,icase)translations/glancelot_*.ts"]


def project_version(cmakelists: Path) -> str:
    match = re.search(r"project\(\s*Glancelot\s+VERSION\s+(\d+\.\d+\.\d+)\b", cmakelists.read_text(encoding="utf-8"))
    if not match:
        raise SystemExit(f"{cmakelists}: no project(Glancelot VERSION X.Y.Z)")
    return match.group(1)


def head_sha(root: Path) -> str | None:
    try:
        top = subprocess.run(["git", "-C", str(root), "rev-parse", "--show-toplevel"], capture_output=True, text=True, check=True)
        if Path(top.stdout.strip()).resolve() != root.resolve():
            return None
        head = subprocess.run(["git", "-C", str(root), "rev-parse", "--verify", "HEAD^{commit}"], capture_output=True, text=True, check=True)
    except (OSError, subprocess.CalledProcessError):
        return None
    sha = head.stdout.strip().lower()
    return sha if FULL_SHA.match(sha) else None


def tree_changes(root: Path) -> str:
    """Tracked files that differ from HEAD, and untracked (or ignored) files that can end up in the build. The image is
    built from the files, so HEAD would not describe it."""
    git = ["git", "--no-optional-locks", "-C", str(root)]
    status = subprocess.run([*git, "status", "--porcelain", "--untracked-files=no"], capture_output=True, text=True, check=True)
    others = subprocess.run([*git, "ls-files", "--others", "--", *SHIPPED_PATHS], capture_output=True, text=True, check=True)
    # Git reports no change in a file that is marked assume-unchanged (a small letter) or skip-worktree (S).
    marked = subprocess.run([*git, "ls-files", "-v"], capture_output=True, text=True, check=True)
    return "\n".join([*status.stdout.splitlines(), *(f"?? {name}" for name in others.stdout.splitlines()),
                      *(f"{line} (Git was told not to check it)" for line in marked.stdout.splitlines() if re.match("[a-zS] ", line))])


def image_tags(image: str, version: str, kind: str, sha: str | None, modified: bool) -> list[str]:
    """The version and commit tags, or one tag that says why this image must not carry them."""
    marks = ("-local" if kind == "local" else "") + ("-modified" if modified else "")
    if marks:
        return [f"{image}:{version}{marks}"]
    return [f"{image}:{version}", *([f"{image}:sha-{sha}"] if sha else [])]


def build_args(suffix: str, kind: str, epoch: int, sha: str | None, version: str) -> list[tuple[str, str]]:
    created = datetime.datetime.fromtimestamp(epoch, tz=datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    return [
        ("GLANCELOT_VERSION", version + suffix),
        ("GLANCELOT_VERSION_SUFFIX", suffix),
        ("GLANCELOT_BUILD_KIND", kind),
        ("GLANCELOT_REVISION", sha or ""),
        ("GLANCELOT_CREATED", created),
        ("SOURCE_DATE_EPOCH", str(epoch)),
    ]


def main(argv: list[str]) -> int:
    # LF on Windows too: Git Bash keeps the CR of a CR LF, and every argument would end in one.
    sys.stdout.reconfigure(newline="\n")
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--suffix", default="", help="empty, -rc.N or -dev.N; write it as --suffix=-rc.N")
    parser.add_argument("--kind", default="", choices=["", "release", "rc", "dev", "local"], help="empty infers it from the suffix")
    parser.add_argument("--epoch", type=int, help="build time in seconds since 1970 UTC (default: SOURCE_DATE_EPOCH, else now)")
    parser.add_argument("--image", help="also print -t NAME:<version> and -t NAME:sha-<full SHA>; "
                        "a local or modified build gets NAME:<version>-local and/or -modified instead")
    args = parser.parse_args(argv)
    if args.suffix and not SUFFIX.match(args.suffix):
        parser.error(f"--suffix {args.suffix!r} must be empty, -rc.N or -dev.N")
    kind = args.kind or ("rc" if args.suffix.startswith("-rc.") else "dev" if args.suffix.startswith("-dev.") else "local")
    sha = head_sha(ROOT)
    if kind in ("release", "rc") and not sha:
        parser.error(f"this {kind} image needs this checkout's Git SHA, and git rev-parse HEAD failed")
    changes = tree_changes(ROOT) if sha else ""
    if changes and kind in ("release", "rc"):
        parser.error(f"this {kind} image needs a clean tree; these files differ from HEAD or are not in it:\n{changes}")
    if changes and (kind == "dev" or args.image):
        print(f"warning: this {kind} image is built from files that differ from HEAD or are not in it:\n{changes}", file=sys.stderr)
    epoch = args.epoch
    if epoch is None:
        env = os.environ.get("SOURCE_DATE_EPOCH", "")
        epoch = int(env) if env.isdigit() else int(datetime.datetime.now(datetime.timezone.utc).timestamp())
    values = build_args(args.suffix, args.kind, epoch, sha, project_version(ROOT / "CMakeLists.txt"))
    for name, value in values:
        print("--build-arg")
        print(f"{name}={value}")
    if args.image:
        tags = image_tags(args.image, values[0][1], kind, sha, bool(changes))
        if kind == "local" or changes:
            print(f"warning: not a release image, so it gets only the tag {tags[0]}", file=sys.stderr)
        for tag in tags:
            print("-t")
            print(tag)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
