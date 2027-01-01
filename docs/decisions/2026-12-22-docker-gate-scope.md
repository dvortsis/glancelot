# The Docker part of the gate runs only where it is needed

Written for: the lead, the tester and reviewers.

**Decision (user, December 22, 2026):** the full gate runs its Docker part for a release, and when a change touches Linux-specific code. Every other gate is the Windows part alone. The lead added two cases: a change to what the image is built from, and any doubt.

**Why:** a gate stops every other build on the PC. The Docker part took 23 of the last gate's 59 minutes. Since December the hosted `linux-viewer` job builds the app and runs the whole test suite on Linux for each pull request, which it didn't do when the rule was made.

**How it is decided:** `python scripts/ci/gate_scope.py --base origin/main --head <sha>` reads the diff. It asks for Docker when the change touches:

- the Dockerfile, `docker/`, `.dockerignore`, `scripts/linux-bootstrap.sh` or `scripts/docker_build_args.py`, and the files in `tools/platform` that the image build reads (the script lists them);
- a file with a Linux name (`linux`, `posix`, `unix`, `xdg`, `x11`, `xcb`, `wayland`, `inotify`);
- a line of C++ or CMake inside a condition, unless the branch is Windows only or the condition is on the script's short list of neutral ones;
- a dependency, a linked library, an install rule, a QML import that is new to the app, or a `Qt.platform` check;
- a new file outside the folders that the image copies or the build never reads;
- a document that the image copies, when it is deleted;
  - Amended December 31, 2026: also any change to `LICENSE` or `THIRD_PARTY_NOTICES.md`, because the program is built from them;
- the script itself.

It also asks for Docker when there is nothing to compare or it fails. One known limit: a test that starts to read a file outside the copied folders isn't noticed. The lead may always run Docker (`-f docker=always`).

**Conditions without Docker:** `linux-viewer` is green on the exact head, and the `ci-known-red` label can't excuse it. `scripts/lead-merge.ps1` checks this, unless the `local-gate` description says "Docker passed". The evidence page says whether Docker ran.

**For a release,** Docker runs on the merged release commit, before the tag (docs/RELEASING.md).

**How much it saves:** of the last seven merges with product code, two would have skipped Docker. Batches will mostly need it.

**Cost:** three things are no longer checked at every merge: that the image builds and every library loads in it, that the Linux suite passes without a retry (the hosted job allows one), and that Linux timing budgets hold (the hosted job only warns). A problem there shows up at the next gate that runs Docker, at the latest before a release.

**What this doesn't change:** the Windows gate, the reviews and `ci-ok`.
