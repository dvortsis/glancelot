"""REL-01: scripts/docker_build_args.py prints build args the Dockerfile accepts, with one instant for the build time
and the created label, and refuses bad input. Run: python3 -I tests/provenance/docker_build_args_test.py <checkout>"""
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
            self.assertEqual(tags, [f"viewer:{args['GLANCELOT_VERSION']}"])

    @unittest.skipUnless(shutil.which("git"), "Git not found")
    def test_revision_and_sha_tag_follow_git(self):
        with tempfile.TemporaryDirectory(prefix="rel01 args ") as temp:
            root = Path(temp) / "src"
            script = scratch_checkout(root)

            def git(*args):
                identity = ["-c", "user.name=Provenance Test", "-c", "user.email=provenance@example.invalid",
                            "-c", "commit.gpgsign=false", "-c", "core.autocrlf=false"]
                return subprocess.run(["git", *identity, "-C", str(root), *args], capture_output=True, text=True, check=True).stdout

            git("init", "-q")
            git("add", ".")
            git("commit", "-q", "-m", "first")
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


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]], verbosity=2)
