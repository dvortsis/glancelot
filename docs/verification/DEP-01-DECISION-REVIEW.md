# DEP-01-DECISION review (PR 46)

**Verdict: APPROVED.** No blocking findings.

- Reviewed: `git diff origin/main...a6ffe53400916cd6c1966672e94bfedc5d5f876d`, base `abf09e97fcd4c36e165b79c866474310cc86c216`, December 22, 2026.
- Reviewer: a fresh session that wrote none of it.

## Does it record what was decided?

| Statement in the decision file | Source | Result |
| --- | --- | --- |
| Own XMP engine, infoset level, read and rewrite in a worker mode | Queue row `DEP-01-DECISION`; `docs/DEP-DECISIONS.md`, DEP-01 | Matches |
| Qt 6.8.3 for 1.0 | Queue row | Matches. The row gives this as the content to record; the December 21 roadmap itself says only "the Qt line" |
| DEP-16 deferred to the first 1.x codec packet; libjpeg-turbo experiment to 1.1 planning; no 1.0 packet adds a library | Queue row; December 21 roadmap, lines 21 and 285 | Matches |
| Rules under "Security-patch posture" | Nobody decided them before this file | New text. The file, the handoff and the PR all say so, and that merging accepts them |
| A fallback to Exiv2 needs a new decision | Follows from "no 1.0 packet adds a third-party library" | Fair, and listed in the handoff |

F-014 asked for three decisions (DEP-16, DEP-01, the Qt posture). All three are covered. The row's acceptance holds: DEP-01 is marked decided and linked, the roadmap note is there, and a script over the queue finds DEP-16 in the `depends` or `outcome` of one row only, this one.

## Qt statements, checked on December 22, 2026

| Statement | Result |
| --- | --- |
| 6.8.4 (July 2026), 6.8.5 (October 2026) and 6.8.6 (December 2026) exist | Confirmed: `download.qt.io/archive/qt/6.8/` dates them July 9, October 16 and December 16, 2026 |
| Published as open-source source archives, without prebuilt packages | Confirmed for all three: `single/` holds only `qt-everywhere-opensource-src-*` archives and checksums. |
| The online repository has 6.8.0 to 6.8.3 for Windows and Linux | Confirmed: `qt6_680` to `qt6_683` and no later 6.8 folder in `windows_x86/desktop` and `linux_x64/desktop` |
| That page lists separate 6.8 security patches, some for `qtbase` and `qtdeclarative` | Confirmed |
| The four modules are the ones installed | Confirmed: `.tools/Qt/6.8.3/msvc2022_64/sbom` holds exactly these four, and the `aqt` lines in `BUILDING.md` and `windows-gate.yml` name them. No `Qt6Svg`, so the `qtsvg` patches do not apply |

**Not confirmed:** what Qt's support policy promises for open-source 6.8 releases. The file makes no claim about it. Which patches matter to Glancelot is not assessed, as the file says.

## Non-blocking

1. `docs/decisions/2026-12-22-xmp-engine-and-qt-line.md`, second bullet under "Checked on December 22": it names `qtbase` and `qtdeclarative`, but the page also lists one for `qtimageformats` (June 2025), which we ship and which reads untrusted files. The rules cover the module; the sentence understates it.
2. Same file, "The feed": the Linux image also installs Qt's `icu` archive (`Dockerfile:7`). That page does not list ICU advisories, so ICU needs its own feed or a line saying it is out of scope.
3. No queue row owns the patch review that the rules require before the release. The handoff asks this (question 2). F6 is the natural place; without a row the rule can be missed.
4. The third rule is stricter than the second: every patch needs a result, not only High ones. The list is long, and one "fixed" means a Qt source build on both platforms. Accept it knowingly.

## Disclosure

Nothing in the diff describes the open safety work beyond what the queue on `main` says.

## Run

```text
$ python scripts/ci/pr_guard.py --base origin/main --head-ref lead/dep-01-decision
pr_guard: code=False, 0 error(s)
```

Hosted CI on this head: `guard` and `ci-ok` pass, the builds are skipped (docs only).
