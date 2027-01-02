"""REL-01: scripts/docker_build_args.py prints build args the Dockerfile accepts, with one instant for the build time
and the created label, tags only what may carry a release's name, and refuses bad input. The commands documented in
docs/RELEASING.md run against a stand-in for docker. Run: python3 -I tests/provenance/docker_build_args_test.py <checkout>"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(sys.argv[1] if len(sys.argv) > 1 else Path(__file__).resolve().parents[2])
SCRIPT = ROOT / "scripts" / "docker_build_args.py"


def run(*args, script=SCRIPT, env=None):
    return subprocess.run([sys.executable, "-I", str(script), *args], capture_output=True, text=True, env=env)


def scratch_checkout(root):
    """The script and the CMakeLists.txt it reads, in a directory of their own; returns the script's path."""
    (root / "scripts").mkdir(parents=True)
    shutil.copy(ROOT / "CMakeLists.txt", root)
    return shutil.copy(SCRIPT, root / "scripts")


def scratch_repository(root):
    """scratch_checkout() with one commit; returns the script's path and a git(*args) function."""
    script = scratch_checkout(root)

    def git(*args):
        identity = ["-c", "user.name=Provenance Test", "-c", "user.email=provenance@example.invalid",
                    "-c", "commit.gpgsign=false", "-c", "core.autocrlf=false"]
        return subprocess.run(["git", *identity, "-C", str(root), *args], capture_output=True, text=True, check=True).stdout

    git("init", "-q")
    git("add", ".")
    git("commit", "-q", "-m", "first")
    return script, git


def documented_command(language):
    """The ```language block in docs/RELEASING.md that runs docker_build_args.py."""
    text = (ROOT / "docs" / "RELEASING.md").read_text(encoding="utf-8")
    blocks = [b for b in re.findall(rf"(?ms)^```{language}\n(.*?)^```", text) if "docker_build_args.py" in b]
    assert len(blocks) == 1, f"{len(blocks)} {language} blocks run docker_build_args.py"
    return blocks[0]


def stand_ins(folder):
    """docker, which records its arguments in docker.log, and python and python3, which are this interpreter."""
    folder.mkdir()
    log = folder / "docker.log"
    for name, sh, cmd in (("docker", f"printf '%s\\n' \"$*\" >> '{log.as_posix()}'", f'@echo %*>>"{log}"'),
                          ("python", f"exec '{Path(sys.executable).as_posix()}' \"$@\"", f'@"{sys.executable}" %*')):
        for alias in ((name,) if name == "docker" else ("python", "python3")):
            path = folder / alias
            path.write_text(f"#!/bin/sh\n{sh}\n", newline="\n")
            path.chmod(0o755)
            if os.name == "nt":
                path.with_suffix(".cmd").write_text(cmd + "\n")
    return log


def pairs(stdout):
    tokens = stdout.splitlines()
    out = {}
    tags = []
    for flag, value in zip(tokens[::2], tokens[1::2]):
        if flag == "--build-arg":
            name, _, val = value.partition("=")
            out[name] = val
        elif flag == "-t":
            tags.append(value)
        else:
            raise AssertionError(f"unexpected token {flag!r}")
    return out, tags


class DockerBuildArgs(unittest.TestCase):
    def test_version_comes_from_project(self):
        version = re.search(r"project\(Glancelot VERSION (\d+\.\d+\.\d+)", (ROOT / "CMakeLists.txt").read_text()).group(1)
        result = run("--suffix=-dev.2", "--epoch", "86400")
        self.assertEqual(result.returncode, 0, result.stderr)
        args, tags = pairs(result.stdout)
        self.assertEqual(args["GLANCELOT_VERSION"], version + "-dev.2")
        self.assertEqual(args["GLANCELOT_VERSION_SUFFIX"], "-dev.2")
        self.assertEqual(args["GLANCELOT_BUILD_KIND"], "")
        self.assertEqual(tags, [])

    def test_one_instant_for_build_time_and_label(self):
        args, _ = pairs(run("--epoch", "172861").stdout)
        self.assertEqual(args["SOURCE_DATE_EPOCH"], "172861")
        self.assertEqual(args["GLANCELOT_CREATED"], "1970-01-03T00:01:01Z")

    # The Docker build stage runs this suite without a copy of the Dockerfile; every other run checks it.
    @unittest.skipUnless((ROOT / "Dockerfile").exists(), "no Dockerfile in this tree")
    def test_every_arg_is_declared_in_the_dockerfile(self):
        dockerfile = (ROOT / "Dockerfile").read_text()
        args, _ = pairs(run("--epoch", "0").stdout)
        for name in args:
            self.assertRegex(dockerfile, rf"(?m)^ARG {name}\b")
        for label in ("version", "revision", "created"):
            self.assertIn(f"org.opencontainers.image.{label}=", dockerfile)

    def test_bad_suffix_is_refused(self):
        result = run("--suffix=-rc.01")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("-rc.N", result.stderr)

    def test_without_git_only_a_local_image_has_no_revision(self):
        # A source archive, or the Docker build stage: no .git, and Git itself may be missing.
        with tempfile.TemporaryDirectory(prefix="rel01 args ") as temp:
            script = scratch_checkout(Path(temp) / "src")
            no_git = {**os.environ, "PATH": temp}
            for kind in (["--kind", "release"], ["--suffix=-rc.1"]):
                result = run(*kind, script=script, env=no_git)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("Git SHA", result.stderr)
            result = run("--image", "viewer", script=script, env=no_git)
            self.assertEqual(result.returncode, 0, result.stderr)
            args, tags = pairs(result.stdout)
            self.assertEqual(args["GLANCELOT_REVISION"], "")
            self.assertEqual(tags, [f"viewer:{args['GLANCELOT_VERSION']}-local"])

    @unittest.skipUnless(shutil.which("git"), "Git not found")
    def test_revision_and_sha_tag_follow_git(self):
        with tempfile.TemporaryDirectory(prefix="rel01 args ") as temp:
            root = Path(temp) / "src"
            script, git = scratch_repository(root)
            sha = git("rev-parse", "HEAD").strip()
            (root / "untracked.txt").write_text("notes")
            release = ("--kind", "release", "--image", "viewer", "--epoch", "0")
            result = run(*release, script=script)
            self.assertEqual(result.returncode, 0, result.stderr)
            args, tags = pairs(result.stdout)
            self.assertEqual(args["GLANCELOT_REVISION"], sha)
            self.assertEqual(args["GLANCELOT_BUILD_KIND"], "release")
            self.assertEqual(tags, [f"viewer:{args['GLANCELOT_VERSION']}", f"viewer:sha-{sha}"])

            # A changed tracked file: HEAD no longer describes the image.
            with (root / "CMakeLists.txt").open("a") as file:
                file.write("# changed\n")
            for kind in (release, ("--suffix=-rc.1",)):
                result = run(*kind, script=script)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("clean tree", result.stderr)
                self.assertIn("CMakeLists.txt", result.stderr)
                self.assertEqual(result.stdout, "")
            result = run("--suffix=-dev.1", script=script)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("differ from HEAD", result.stderr)

    def test_lines_end_in_lf_only(self):
        # Git Bash keeps the CR of a CR LF, so each argument would end in one. Only Windows can fail this.
        result = subprocess.run([sys.executable, "-I", str(SCRIPT), "--epoch", "0"], capture_output=True, check=True)
        self.assertNotIn(b"\r", result.stdout)

    def test_shipped_paths_match_cmake(self):
        cmake = (ROOT / "cmake" / "ProvenanceGenerate.cmake").read_text(encoding="utf-8")
        listed = re.search(r"(?m)^set\(GLANCELOT_PROVENANCE_SHIPPED_PATHS (.*)\)$", cmake).group(1)
        script = re.search(r"(?m)^SHIPPED_PATHS = \[(.*)\]$", SCRIPT.read_text(encoding="utf-8")).group(1)
        self.assertEqual(listed.replace('"', "").split(), script.replace('"', "").split(", "))

    @unittest.skipUnless(shutil.which("git"), "Git not found")
    def test_only_a_clean_named_build_gets_release_tags(self):
        with tempfile.TemporaryDirectory(prefix="rel01 args ") as temp:
            root = Path(temp) / "src"
            script, git = scratch_repository(root)
            sha = git("rev-parse", "HEAD").strip()

            def tags_of(*args):
                result = run(*args, "--image", "viewer", script=script)
                self.assertEqual(result.returncode, 0, result.stderr)
                values, tags = pairs(result.stdout)
                return values["GLANCELOT_VERSION"], tags, result.stderr

            version, tags, warning = tags_of("--suffix=-dev.1")
            self.assertEqual(tags, [f"viewer:{version}", f"viewer:sha-{sha}"])
            self.assertEqual(warning, "")
            version, tags, warning = tags_of()
            self.assertEqual(tags, [f"viewer:{version}-local"])
            self.assertIn(f"only the tag viewer:{version}-local", warning)

            with (root / "scripts" / "docker_build_args.py").open("a") as file:
                file.write("# changed\n")
            version, tags, warning = tags_of()
            self.assertEqual(tags, [f"viewer:{version}-local-modified"])
            self.assertIn("scripts/docker_build_args.py", warning)
            version, tags, warning = tags_of("--suffix=-dev.1")
            self.assertEqual(tags, [f"viewer:{version}-modified"])
            self.assertIn(f"only the tag viewer:{version}-modified", warning)

    @unittest.skipUnless(shutil.which("git"), "Git not found")
    def test_untracked_files_that_would_ship_are_refused(self):
        with tempfile.TemporaryDirectory(prefix="rel01 args ") as temp:
            root = Path(temp) / "src"
            script, git = scratch_repository(root)
            (root / ".git" / "info" / "exclude").write_text("ignored.png\n")
            for name in ("notes.md", "docs/plan.md", "tests/new_tests.cpp", "scripts/try.py", "translations/notes.txt"):
                (root / name).parent.mkdir(exist_ok=True)
                (root / name).write_text("x")
            result = run("--kind", "release", script=script)
            self.assertEqual(result.returncode, 0, result.stderr)
            for name in ("translations/glancelot_zz.ts", "src/forgotten.hpp", "assets/ignored.png"):
                path = root / name
                path.parent.mkdir(exist_ok=True)
                path.write_text("x")
                for kind in (("--kind", "release"), ("--suffix=-rc.1",)):
                    result = run(*kind, script=script)
                    self.assertNotEqual(result.returncode, 0, name)
                    self.assertIn("clean tree", result.stderr)
                    self.assertIn(name, result.stderr)
                    self.assertEqual(result.stdout, "")
                result = run("--suffix=-dev.1", "--image", "viewer", script=script)
                self.assertEqual(pairs(result.stdout)[1], ["viewer:" + pairs(result.stdout)[0]["GLANCELOT_VERSION"] + "-modified"])
                self.assertIn(name, result.stderr)
                path.unlink()

    @unittest.skipUnless(shutil.which("git"), "Git not found")
    def test_files_that_git_was_told_not_to_check_are_refused(self):
        with tempfile.TemporaryDirectory(prefix="rel01 args ") as temp:
            root = Path(temp) / "src"
            script, git = scratch_repository(root)
            for mark in ("assume-unchanged", "skip-worktree"):
                git("update-index", "--" + mark, "CMakeLists.txt")
                self.assertEqual(git("status", "--porcelain"), "")
                result = run("--kind", "release", script=script)
                self.assertNotEqual(result.returncode, 0, mark)
                self.assertIn("CMakeLists.txt (Git was told not to check it)", result.stderr)
                self.assertEqual(result.stdout, "")
                git("update-index", "--no-" + mark, "CMakeLists.txt")
            self.assertEqual(run("--kind", "release", script=script).returncode, 0)

    def check_documented_command(self, language, shell):
        """The documented command builds when the script succeeds, and never reaches docker when it refuses."""
        with tempfile.TemporaryDirectory(prefix="rel01 args ") as temp:
            root = Path(temp) / "src"
            _, git = scratch_repository(root)
            sha = git("rev-parse", "HEAD").strip()
            log = stand_ins(Path(temp) / "bin")
            env = {**os.environ, "PATH": str(log.parent) + os.pathsep + os.environ["PATH"]}
            command = [*shell, documented_command(language)]
            result = subprocess.run(command, cwd=root, env=env, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            calls = log.read_text().splitlines()
            self.assertEqual(len(calls), 1, calls)
            self.assertRegex(calls[0], rf"^build --build-arg GLANCELOT_VERSION=.* -t \S+:sha-{sha} \.\s*$")
            log.unlink()

            with (root / "CMakeLists.txt").open("a") as file:
                file.write("# changed\n")
            result = subprocess.run(command, cwd=root, env=env, capture_output=True, text=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("clean tree", result.stderr)
            self.assertFalse(log.exists(), "docker ran although the script refused")

    # The Docker build stage has neither docs/ nor Git.
    @unittest.skipUnless((ROOT / "docs" / "RELEASING.md").exists() and shutil.which("git") and shutil.which("sh"),
                         "needs docs/RELEASING.md, Git and sh")
    def test_documented_sh_command(self):
        self.check_documented_command("sh", [shutil.which("sh"), "-c"])

    @unittest.skipUnless((ROOT / "docs" / "RELEASING.md").exists() and shutil.which("git") and shutil.which("pwsh"),
                         "needs docs/RELEASING.md, Git and PowerShell")
    def test_documented_powershell_command(self):
        self.check_documented_command("powershell", [shutil.which("pwsh"), "-NoProfile", "-NonInteractive", "-Command"])


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]], verbosity=2)
