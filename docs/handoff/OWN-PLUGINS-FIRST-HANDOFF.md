# OWN-PLUGINS-FIRST handoff

Written for: the lead and the fresh-context reviewer. Implementer: a Claude Code (Opus) subagent on the lead's Windows PC. It did not review this packet.

| | |
| --- | --- |
| Branch | `claude/own-plugins-first`, PR 61 |
| Base | `6249d3cda239991331b5adcc30df253eb8fde7e4`, the tip of `claude/tiff-reader-update` (PR 54). Land PR 54 first. |
| Commits | `405df82` the change and its test; `1f45be6` this document; `46af3a2`, `653952b`, `9095b66`, `1df13a7` the fix for the review and its tests; then this update |
| Review diff | `git diff 6249d3c <tip>`; the fix alone: `git diff 1f45be6 <tip>` |

## What changed

The viewer and the decoder use the image plugins that ship with the app, also when `QT_PLUGIN_PATH` names another folder.

- **Decoder** (`src/worker/main.cpp`): its plugin search list is the app's folder only.
- **Viewer** (`app/main.cpp`): during startup, the app's folder comes first and the variable's folder stays behind it. Input methods, which the app doesn't ship, are found there. This is set before any other application object exists, so it covers safe mode and the other early paths. Once the application object exists, the viewer searches the app's folder only.
- **Programs the viewer opens** see the variable as it was, because neither process edits it. `platform_integration.cpp` needed no change.
- **Test** `own_plugins` (`tests/own_plugins_tests.cpp`, `cmake/OwnPluginsTests.cmake`): builds a second plugin folder with three image plugins, an input method and a generic plugin.
  - The decoder and the viewer open a TIFF, a PNG and a BMP file, the viewer in normal and safe mode. No image plugin of that folder is used. The input method and the generic plugin load.
  - The viewer starts with the app's own folder first.
  - With a file dialog open and the screen-reader interface on, nothing is looked up in the other folder after startup.
  - On Linux the viewer also runs on the `xcb` platform, on the test's own Xvfb. Without Xvfb these cases are skipped. No test shows a window on the user's screen.

## Fail-before evidence

Evidence is with the lead.

## Grant check

`git diff --name-only 6249d3c..<tip>`: `CMakeLists.txt` (one include line), `app/main.cpp`, `cmake/OwnPluginsTests.cmake`, `src/worker/main.cpp`, `tests/own_plugins_tests.cpp`, `docs/handoff/OWN-PLUGINS-FIRST-HANDOFF.md`. All are granted.

`git merge-tree` of `1df13a7` found no conflict with the current heads of PR 57, PR 58, `lead/integrate-5` or `main`.

## Results on Windows

Targeted `ctest` on `1df13a7`:

```
thumbnails, animation, format, recovery_startup, recovery_process, theme_contrast, build_info, own_plugins, tiff_plugin
100% tests passed out of 9
own_plugins: 13 passed, 0 failed, 0 skipped
```

On `405df82`, `provenance_configure`, `qt_sources` and `image_plugin_list` passed as well.

The real viewer with Windows' own platform plugin, on a desktop that isn't shown: the native Open dialog appeared, and nothing was looked up in the other folder after startup.

By hand on `405df82`, an LZW TIFF opened in the decoder and in the viewer in every case below, without output on stderr:

| `QT_PLUGIN_PATH` | Layout |
| --- | --- |
| not set | build folder |
| another folder with image plugins | build folder, with and without `qt.conf`; installed layout with Qt not on `PATH` |
| folder that doesn't exist | build folder |

**Startup time.** Without the variable the viewer does one environment check. With it, a separate test program measured about 8 ms for the extra application object. Whole-viewer runs were single runs, too noisy to show a difference that small.

**Hosted CI on `1df13a7`:** `viewer` (Windows) passed 69 of 69 tests and `linux-viewer` 68 of 68, `own_plugins` included in both, with the `xcb` cases on Linux. `guard`, both `core` jobs and `fuzz-smoke` passed.

## Decisions taken

- **A short-lived application object in the viewer.** Before one exists, Qt ignores `qt.conf` and reports its built-in folder. Reading `qt.conf` ourselves would duplicate Qt's rules. The object is created only when the variable is set.
- **The decoder's design differs from the brief.** The brief was to clear `QT_PLUGIN_PATH`. Instead, the decoder sets its plugin list to the app's folder right after it creates its application object. It uses the same image plugins either way. This is one line that doesn't touch the start of `main`, where PR 58 adds its own, and the environment stays as it was. The decoder starts no other programs.
- **The viewer keeps the variable** instead of clearing it, for add-ons that load at startup and for the programs it opens.
- After startup the app looks for add-ons in its own folder only. Platform, theme and input-method add-ons from `QT_PLUGIN_PATH` still load at startup. Wayland decorations and parts of a desktop theme that load later are not looked up there; Wayland isn't supported yet.

## Unverified

- The finished Linux package (`bin/qt.conf`) and the finished Docker image (`/opt/glancelot/qt.conf`) with the variable set. The lead put this check in the F6 packaging checks. `own_plugins` runs on Linux in the build folder only.

## Open questions for the lead

None.
