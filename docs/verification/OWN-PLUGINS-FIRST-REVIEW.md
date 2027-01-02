# OWN-PLUGINS-FIRST review

**Verdict: CHANGES REQUIRED**

Reviewer: a fresh-context Claude Opus session that did not write this change. Reviewed on the lead's Windows PC.

| | |
| --- | --- |
| Pull request | 61, `claude/own-plugins-first` |
| Base | `6249d3cda239991331b5adcc30df253eb8fde7e4` |
| Reviewed code | `405df822d97c71883b3fc9d7d1ad2334f12f22a0` |
| Reviewed head | `1f45be6e65edc4a82beafe930cfc4864c878c1fa` (adds only the handoff; no other file differs) |

## Blocking

**B-1. Image plugins from another folder can still be used for some formats; the test doesn't cover formats without a shipped plugin.** `app/main.cpp:157` (viewer), `cmake/OwnPluginsTests.cmake:5` (test). Details are with the lead.

## Not blocking

- **N-1.** The test passes when the app's folder is looked up without the short-lived application object (`app/main.cpp:161`), so nothing guards that part in the build folder.
- **N-2.** Two entries under the handoff's "Unverified" are now partly covered: see the opened-program and PR 58 rows below.

## What was checked

| Check | Result |
| --- | --- |
| Decoder, 11 test files, in both of its modes | Used the shipped plugins only |
| Viewer, formats with a shipped plugin, normal and safe mode | Used the shipped plugins only |
| Order of the plugin folders, with a small program that contains the viewer's own function: `qt.conf` as in the build folder, as in the Windows package, and missing; several folders in the variable; the app's own folder listed in it; a relative entry; an entry that doesn't exist | The app's folder is first in every case |
| Theme and input method plugins found through the variable | Load |
| A platform plugin of the same name in the variable's folder | The shipped one is used |
| Environment of processes started by the viewer, normal and safe mode (a stand-in for the decoder that writes down what it gets) | `QT_PLUGIN_PATH` unchanged |
| Restart and second windows | The app has no code that starts itself again. `startDetached` is used only in `platform_integration.cpp` |
| Console output | None on standard error in any viewer run |
| `git merge-tree` with PR 58 (`82696e3`) and `lead/integrate-5` (`35ddffe`) | No conflicts. The order of the lines at the start of both `main` functions is right |
| Local merge with PR 58: `thumbnails`, `animation`, `recovery_startup`, `recovery_process`, `theme_contrast`, `own_plugins`, `tiff_plugin` | 7 of 7 passed |
| Hosted run of `405df82` | `own_plugins` ran and passed on Windows (69 of 69 tests) and Linux (68 of 68) |

Targeted tests on `405df82`:

```
thumbnails ....... Passed    8.63 sec
animation ........ Passed    0.63 sec
recovery_process . Passed   49.71 sec
own_plugins ...... Passed   10.40 sec
tiff_plugin ...... Passed    0.38 sec
100% tests passed, 0 tests failed out of 5
```

Each part changed on its own, then `own_plugins`:

| Change | Result |
| --- | --- |
| Decoder line removed | Fails |
| Viewer call removed | Fails |
| App's folder last instead of first | Fails |
| Viewer without the variable's folders from the start | Fails |
| Viewer call after the application object | Fails |
| Viewer call left out in safe mode | Fails |
| Folder looked up without the short-lived object | Passes (N-1) |
| Decoder keeps the variable's folders behind its own | Passes (part of B-1) |

## Unverified

- The finished Linux package and Docker image with the variable set. Linux was checked only through the hosted test run.
- The finished Windows package with the variable set. Its folder layout was checked as described above.
- Startup time was not measured again. The handoff's figure is the author's.
