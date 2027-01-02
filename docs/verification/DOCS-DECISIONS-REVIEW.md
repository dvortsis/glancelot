# Review: the 1.0 decisions in the documents (PR 90)

**Verdict: APPROVED** at `9724dc92a77ab4534f3528fc2228f1894ec282de` (see [Confirmation](#confirmation)). The first round, below, was CHANGES REQUIRED at `5704deb`.

- **Head:** `5704deb91bfb2f8ccd3cd173e8eeb90a78810f22`
- **Base:** `origin/main` at `03906e63a3ed10be4b44ec7eb5c38afbd370fcf1`
- **Date:** December 23, 2026. Documents and code were read; nothing was built and no container was run.

## Blocking

| # | Where | Finding |
| --- | --- | --- |
| B1 | `docs/DOCKER.md` | The details went to the lead only. |
| B2 | `docs/DOCKER.md`, `docs/SUPPORTED-CAPABILITIES.md` | The details went to the lead only. |

Both are fixed with a few words each. Neither is about a decision or a requirement row.

## Notes, not blocking

- **N1, `docs/SUPPORTED-CAPABILITIES.md`, rows F031 and F040.** The "Limits" cell is "—", but the queue row STACK-CONFIRM still lists open parts. Replacement for F031: `The timer doesn't wait for an animation to finish (E5)`. For F040: `No check yet for platforms that can't support it`. Both come from the queue, not from a run of the app.
- **N2, `docs/SUPPORTED-CAPABILITIES.md`, the sentence "Which planned items are in release 1.0".** It names only the December 17 decision. Replacement: `Which planned items are in release 1.0 and which follow in 1.x is set by the [1.0 scope decision](decisions/2026-12-17-v1-scope.md) and the [decisions of December 22, 2026](decisions/2026-12-22-open-1.0-decisions.md).`
- **N3, `docs/REQUIREMENTS.md`, PERF-05.** "with simulated storage in automated tests" is not in decision U-2 (6). It weakens nothing, so it can stay.
- **N4, after the merge.** U-10 (license and artwork) is not in this PR; the decision file leaves the notices to a later one. The row UNOWNED-CLAUSES can close, because REQUIREMENTS.md now records the move.

## What was checked

1. **Decisions.** 23 of the 96 requirement rows change, and each change follows from U-1 to U-9, U-12, U-13, UNOWNED-CLAUSES or the two lead decisions of December 23. No row is dropped. U-11 is in DOCKER.md. The only decision without a change is U-10 (N4).
2. **Paste.** `ui/TransferFlow.qml` runs a plan at once only without a collision, companion, exclusion or incomplete check. A copy into its own folder is numbered without a question. `CopyMoveService::confirmTransfer` refuses Overwrite.
3. **High contrast.** `src/app/system_contrast.hpp` and `ui/ThemePicker.qml` match the text, and the choice is saved.
4. **Colour.** The decoder converts every still photo, thumbnail and RAW preview to 8-bit sRGB (`src/worker/main.cpp`). `src/app/animation_controller.cpp` does not convert animation frames or TIFF pages, as the page says.
5. **Tests.** The counts and the `ui` list match CTest in a build of `f326ef5`. `main` has the same code. 82 of 82 on Windows twice and 81 of 81 in Docker match `docs/verification/INTEGRATE-9/`.
6. **Docker.** The port, address, variables, user, password length, desktop size and read-only mount match `compose.yaml`, `Dockerfile` and `docker/start.py`.
7. **Wording.** The added lines have no machine path or user name. All relative links and anchors in the five documents work.

## Output

```text
$ python scripts/ci/milestone_check.py --through M3
(nothing, exit 0)
$ python scripts/ci/test_milestone_check.py
Ran 9 tests in 0.001s
OK
$ python scripts/ci/check_capabilities.py
docs/SUPPORTED-CAPABILITIES.md matches tests/format-fixtures.json: 41 variants.
$ python scripts/ci/test_check_capabilities.py
Ran 6 tests in 0.005s
OK
$ python scripts/ci/pr_guard.py --base origin/main --head-ref lead/docs-1.0-decisions
pr_guard: code=False, 0 error(s)

Requirement rows, base and head: 96 and 96, the same IDs
Rows due in other records: COLOR-02 only, from M3 and M4 to M3

ctest -N -L <label>: fast 49, ui 19, budget 8, native 12, process 52, clipboard 4
ctest -N -LE budget: 74    ctest -N: 82
```

Without `--through`, `milestone_check.py` exits 1, as its description says it does until the 1.0 record exists: the M4 and 1.0 records are still missing.

## Confirmation

**APPROVED** at `9724dc92a77ab4534f3528fc2228f1894ec282de`, December 23, 2026. Only `git diff 5704deb 9724dc92` was read: two commits, `docs/DOCKER.md` and `docs/SUPPORTED-CAPABILITIES.md`.

- **B1 is fixed.** The setup example keeps the password file outside the checkout, with a lasting folder named for Unraid, and tells people with an older `.secrets/` folder to move it out. Every changed command uses the same quoted path, and `GLANCELOT_PASSWORD_FILE` is the variable `compose.yaml` reads.
- **B2 is fixed.** Both documents name Docker Engine 28.0.0 as the oldest version for which the default is reachable from the same machine only.
- **N1 and N2** have the proposed text. The proxy advice now covers the WebSocket and an address that was set earlier.

The example's commands ran in Git Bash on Windows with a throwaway home folder, except `docker compose up` and the commented `chown` lines. The checkout stayed clean, and `docker compose config` resolved the password file and the default address. No container was started, and nothing ran on Linux or Unraid.

```text
password file: <home>/.config/glancelot-docker/vnc-password, 8 bytes
docker compose config: host_ip: 127.0.0.1, published: "6080", file: <home>/.config/glancelot-docker/vnc-password
$ python scripts/ci/milestone_check.py --through M3
(nothing, exit 0)
$ python scripts/ci/check_capabilities.py
docs/SUPPORTED-CAPABILITIES.md matches tests/format-fixtures.json: 41 variants.
$ python scripts/ci/pr_guard.py --base origin/main --head-ref lead/docs-1.0-decisions
pr_guard: code=False, 0 error(s)
```
