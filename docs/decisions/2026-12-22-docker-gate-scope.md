# The Docker part of the gate runs only where it is needed

Written for: the lead, the tester and reviewers.

**Decision (user, December 22, 2026):** the full gate runs its Docker part for a release, and when a change touches Linux-specific code. Every other gate is the Windows part alone.

**Why:** a gate stops every other build on the PC. The Docker part took 23 of the last gate's 59 minutes. Since December the hosted `linux-viewer` job builds the app and runs the whole test suite on Linux for each pull request, which it didn't do when the rule was made.

**How it is decided:** `python scripts/ci/gate_scope.py --base origin/main --head <sha>` reads the diff. It asks for Docker when the change touches:

- the Dockerfile, `docker/`, `.dockerignore`, `scripts/linux-bootstrap.sh` or `scripts/docker_build_args.py`;
- a file with a Linux name (`linux`, `posix`, `unix`, `xdg`, `x11`, `wayland`, `inotify`);
- a line of C++ or CMake inside a platform condition whose branch isn't Windows only;
- a dependency, an install rule, a Qt import in QML or a `Qt.platform.os` check;
- a document that the image copies, when it is deleted.

It also asks for Docker when there is nothing to compare or it fails. The lead may always run Docker (`-f docker=always`).

**Conditions without Docker:** `linux-viewer` is green on the exact head, and the `ci-known-red` label can't excuse it. The evidence page says that Docker was not run.

**Cost:** three things are no longer checked at every merge: that the image builds and every library loads in it, that the Linux suite passes without a retry (the hosted job allows one), and that Linux timing budgets hold (the hosted job only warns). A problem there shows up at the next gate that runs Docker, at the latest before a release.

**What this doesn't change:** the Windows gate, the reviews and `ci-ok`.
