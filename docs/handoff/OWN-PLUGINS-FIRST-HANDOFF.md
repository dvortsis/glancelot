# OWN-PLUGINS-FIRST handoff

Written for: the lead and the fresh-context reviewer. Implementer: a Claude Code (Opus) subagent on the lead's Windows PC. It did not review this packet.

| | |
| --- | --- |
| Branch | `claude/own-plugins-first`, PR 61 |
| Base | `6249d3cda239991331b5adcc30df253eb8fde7e4`, the tip of `claude/tiff-reader-update` (PR 54). Land PR 54 first. |
| Commits | `405df82` the change and its test; then this document |
| Review diff | `git diff 6249d3c <tip>` |

## What changed

The viewer and the decoder use the image plugins that ship with the app, also when `QT_PLUGIN_PATH` names another folder.

- **Decoder** (`src/worker/main.cpp`): its plugin search list is the app's folder only.
- **Viewer** (`app/main.cpp`): the app's folder goes to the front of the list, and the variable's folder stays behind it. Plugin kinds that the app doesn't ship, such as input methods, are still found there. This runs before any other application object exists, so it covers safe mode and the other early paths.
- **Programs the viewer opens** see the variable as it was, because neither process edits it. `platform_integration.cpp` needed no change.
- **Test** `own_plugins` (`tests/own_plugins_tests.cpp`, `cmake/OwnPluginsTests.cmake`): builds a second plugin folder with an image plugin and a plugin of a kind that the app doesn't ship. It checks that the decoder and the viewer (normal and safe mode) don't use the first, and that the viewer does load the second.

## Fail-before evidence

Evidence is with the lead.

## Grant check

`git diff --name-only 6249d3c..<tip>`: `CMakeLists.txt` (one include line), `app/main.cpp`, `cmake/OwnPluginsTests.cmake`, `src/worker/main.cpp`, `tests/own_plugins_tests.cpp`, `docs/handoff/OWN-PLUGINS-FIRST-HANDOFF.md`. All are granted.

`git merge-tree` of `405df82` found no conflict with PR 57 (`9e87c93`), PR 58 (`82696e3`) or `main` (`ff56b6c`).

## Results on Windows

Targeted `ctest` on `405df82`:

```
thumbnails, animation, format, recovery_startup, recovery_process, theme_contrast, build_info,
provenance_configure, own_plugins, tiff_plugin, qt_sources, image_plugin_list
100% tests passed out of 12
```

By hand, an LZW TIFF opened in the decoder and in the viewer in every case below, without output on stderr:

| `QT_PLUGIN_PATH` | Layout |
| --- | --- |
| not set | build folder |
| another folder with image plugins | build folder, with and without `qt.conf`; installed layout with Qt not on `PATH` |
| folder that doesn't exist | build folder |

**Startup time.** Without the variable the viewer does one environment check. With it, a separate test program measured about 8 ms for the extra application object. Whole-viewer runs were single runs, too noisy to show a difference that small.

**Hosted CI on `405df82`:** all checks passed, `ci-ok` included. `own_plugins` passed in `viewer` (Windows, 69 of 69 tests) and in `linux-viewer` (68 of 68).

## Decisions taken

- **A short-lived application object in the viewer.** Before one exists, Qt ignores `qt.conf` and reports its built-in folder. Reading `qt.conf` ourselves would duplicate Qt's rules. The object is created only when the variable is set.
- **The decoder's design differs from the brief.** The brief was to clear `QT_PLUGIN_PATH`. Instead, the decoder sets its plugin list to the app's folder right after it creates its application object. It uses the same image plugins either way. This is one line that doesn't touch the start of `main`, where PR 58 adds its own, and the environment stays as it was. The decoder starts no other programs.
- **The viewer keeps the variable** instead of clearing it, for the plugin kinds above and for the programs it opens.

## Unverified

- The finished Linux package (`bin/qt.conf`) and the finished Docker image (`/opt/glancelot/qt.conf`) with the variable set. The lead put this check in the F6 packaging checks. `own_plugins` runs on Linux in the build folder only.
- That an opened program sees the original variable was concluded from the code, not tested.

## Open questions for the lead

None.
