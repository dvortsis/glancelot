# OWN-PLUGINS-FIRST review, round 2

**Verdict: APPROVED**

Reviewer: the same Claude Opus session as in round 1 (`OWN-PLUGINS-FIRST-REVIEW.md`). It did not write this change. The lead asked it to confirm the change list from round 1.

| | |
| --- | --- |
| Pull request | 61, `claude/own-plugins-first` |
| Round 1 head | `1f45be6e65edc4a82beafe930cfc4864c878c1fa` |
| Reviewed head | `ccd69971d15a7219ea4643e3bf6e91c6aa9e3b36` (only the handoff changes after `1df13a7`) |

## Round 1 findings

- **B-1: fixed.** After startup the viewer looks for plugins only in the app's folder (`app/main.cpp:195`). The test now has three image plugins and an input method in the other folder.
- **N-1: fixed.** The test fails when the app's folder is looked up without the short-lived application object.

No new findings.

## What was checked

| Check | Result |
| --- | --- |
| The two lines between `QGuiApplication` and the new call | They set names and a settings path. Neither reads an image, also after a merge with PR 58 |
| `own_plugins` on the reviewed head, Windows | 13 passed, 0 failed, 0 skipped |
| Hosted checks on the reviewed head | All green, `ci-ok` included |
| `xcb` cases on hosted Linux | `own_plugins` passed there. They are skipped only without Xvfb, and configuring the Linux build with tests requires it |
| Merge with PR 58 (`7064fc9`) | No conflict. `thumbnails`, `animation`, `own_plugins` and `tiff_plugin` pass on the merge |
| Finished Windows package, built from that merge, without Qt on `PATH` | 3 other image plugins, 11 files, decoder in both of its modes, viewer in normal and safe mode: only the shipped image plugins were used. Nothing on standard error |
| Looked up during startup | `platforms`, `platformthemes`, `platforminputcontexts`, `generic` |
| Looked up later, in the real viewer | `iconengines`, `imageformats`, `accessible`, `accessiblebridge`, all in the app's folder only. The same as in the author's test |
| A text field in Settings focused and typed into, normal and safe mode, build folder and package | The same list, nothing looked up in the other folder. The input method from that folder loaded |
| Startup time, `--version`, 60 paired runs | Without the variable 36.2 ms (control +0.1 ms); with it +9.0 ms, for the short-lived object. Not measured: the new call, which this path doesn't reach |

The viewer runs used the `offscreen` platform. For the package, its plugin was copied into the reviewer's own copy.

Each part changed on its own, then `own_plugins`:

| Change | Failing cases, of 13 |
| --- | --- |
| No call after startup (the round 1 code) | 7 |
| Only the app's folder from the start | 7 |
| No early call | 6 |
| App's folder last instead of first | 6 |
| Folder looked up without the short-lived object | 6 |
| Call after startup left out in safe mode | 3 |
| Decoder line removed | 10 |
| Decoder keeps the variable's folder behind its own | 7 |

## Accepted by the lead

- Wayland decorations and parts of a desktop theme that load late are no longer found through the variable.
- A theme plugin from the variable's folder that reads an image during startup.

## Unverified

- The finished Linux package and Docker image with the variable set.
