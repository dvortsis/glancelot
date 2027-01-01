# Test the current application

On Windows, double-click **Test Glancelot.cmd** in the checkout root. It builds this checkout, runs the full automated suite, packages the viewer and decoder, and opens the native app. The first build takes longer; later builds are incremental. Visual Studio 2022 C++ Build Tools and the local Qt/tools setup in [BUILDING.md](../BUILDING.md) are required. No dependencies are downloaded by the launcher.

After that, **Open Last Test Build.cmd** opens the last successful test package immediately. It does not rebuild or include later source changes. Use **Test Glancelot.cmd** after pulling or changing code. Close the test app before rebuilding. Build/test failures stop the launch and stay visible in the console.

The console stays open so you can read the result; pressing a key closes the launcher window while the app keeps running. It shows the branch, full commit, whether there were local changes, and the time tests passed. This record is also in `dist/Glancelot/test-build.json`. The fast launcher checks the viewer and decoder hashes so an overwritten package cannot silently impersonate the tested build. These checks identify local builds, not signed releases.

Use Ctrl+O or drop a supported image into the window ([formats per platform](SUPPORTED-CAPABILITIES.md#image-formats)). Ctrl+, opens Settings; Ctrl+Shift+P opens the command palette. Test settings and window resume state are kept separately in `.cache/manual-testing/config` and reused across launches, leaving normal application preferences alone. Photos opened for viewing are not changed; only explicit delete, rename, new-folder or copy/move commands change files (paste asks only when there is something to decide, such as a name that is already taken), so test those on disposable copies. The launcher does not reset settings or copy your photo library.

PowerShell equivalents (run from the checkout root):

```powershell
./scripts/test-app.ps1
./scripts/test-app.ps1 -NoBuild
./scripts/test-app.ps1 -Path 'C:\Photos\Example image.png'
./scripts/test-app.ps1 -NoLaunch  # build, test and package without opening a window
```

Each checkout/worktree builds and packages its own current branch under `build-manual-testing` and `dist/Glancelot`. The root shortcuts test the integrated checkout; experimental branches require running their own launcher from their assigned worktree. To test default preferences, close this checkout's test windows and rename `.cache/manual-testing/config` before reopening.

For portable sharing, extract `dist/Glancelot.zip` and run `bin/glancelot.exe`; keep all bundled files together. The test-build record is local and is created after packaging, so it is not included in this ZIP. For the Linux browser desktop, use the [Docker instructions](DOCKER.md); this launcher does not rebuild or update a running Docker deployment.

Useful manual checks: open a generated/disposable photo folder, navigate with arrows, toggle folders (Ctrl+B) and the filmstrip (T), exercise grid/preview and pane layouts, switch themes, then close and reopen to check window resume. Hardware-dependent display/color behavior still requires native testing on the target hardware; see the unverified list in [current capabilities](SUPPORTED-CAPABILITIES.md#unverified-on-physical-hardware).

On Linux, the same full suite runs offscreen inside `docker build` (see [DOCKER.md](DOCKER.md)). Since EN-02 the image includes Qt's `qtimageformats` module, so WebP/TIFF/TGA decode there as on Windows and `testMultipageTiffNavigation` runs instead of skipping.

## Run part of the automated suite

Every CTest test carries one or more labels. The counts are those of the Windows suite of 82 tests on December 23, 2026; `ctest -N -L <label>` lists the current tests.
- Tests declare `ui`, `budget`, `native`, `process` and `clipboard` with `glancelot_test_labels()` from `cmake/TestLabels.cmake`.
- Configure computes `fast` at the end of the root `CMakeLists.txt`, so a test with no declaration is `fast`.
- Configure fails only if a declaration names a test that is not registered, or uses an unknown label or lock.

Run these commands from a configured build directory; on Linux, set `QT_QPA_PLATFORM=offscreen` first.

| Label | Meaning | Tests |
| --- | --- | --- |
| `fast` | The quick loop, computed: every test without `ui`, `budget` or `native` | 49 tests |
| `ui` | Loads the shipped QML (`ui/Main.qml`) in a `QQuickWindow` | `folder_grid`, `input_ui`, `pathbar_ui`, `fs_watch_ui`, `monitor_customization_ui`, `translation_coverage_ui`, `layout_presets_ui`, `command_routing`, `command_handlers_ui`, `perf_enum_ui`, `reference_pin`, `reference_pin_native`, `asset_group_ui`, `export_ui`, `high_contrast_ui`, `stack_confirm_ui`, `build_info`, `literal_text_ui`, `failed_open_ui` |
| `budget` | Asserts wall-clock budgets and can fail under machine load | `fs_watch_budget`, `fs_watch`, `folder_grid`, `cache`, `window_slots`, `recovery_controller`, `input_ui`, `perf_enum` |
| `native` | Touches the real OS: desktop shell integration, the trash, `subst`, `cmd` `mklink`, or a window on the real platform plugin (not forced offscreen) | `platform_integration`, `file_operation_service`, `recovery_process`, `folder_grid`, `window_slots`, `fs_watch`, `file_operations`, `directory_listing`, `selection_export`, `copy_safety`, `operation_journal`, `reference_pin_native` |
| `process` | Starts any child process, directly or through product code: `glancelot-decoder` (through `ViewerController::open` or `ThumbnailService`), a test helper, the app, Python, `cmd` or `subst`. Does not remove a test from `fast` | 52 tests |
| `clipboard` | Reaches the system clipboard, directly or through product code | `folder_grid`, `input_ui`, `metadata`, `command_handlers_ui` |

Common commands:

```sh
ctest -L fast --output-on-failure        # quick loop while you work
ctest -LE budget --output-on-failure     # everything except the timing-budget tests (74 tests)
ctest -L ui --output-on-failure          # the real-QML tests only
ctest -N -L budget                       # list the tests a label selects, without running them
```

`-L` and `-LE` take a regular expression; use `-L '^ui$'` if a future label could contain `ui`.

- **On a hybrid Windows PC, run UI and budget tests on the performance cores.** Windows can keep programs without a visible window on the efficiency cores. On the gate PC five `folder_grid` functions then took 57 s instead of 11 s, and some failed. `scripts/build.ps1 -Test` selects the performance cores itself. For a targeted run, use `scripts/performance-cores.ps1 -Run { ctest ... }`. So the gate tests one kind of hardware: programs see only the performance cores (12 processors instead of 20 on the gate PC), thread pools are smaller, and a passed budget says nothing about efficiency cores. That is right for a viewer with a visible window.
- **Every test has its own settings and cache folder,** `test-home/<test>` in the build directory, set through CTest. Configure empties them; a plain `ctest` keeps them between runs. A test program started by hand doesn't get them: set `GLANCELOT_CONFIG_DIR` and `QML_DISK_CACHE_PATH` yourself, or it writes to your account's folders.
- **For a run like the gate's, use the same runner:** `python scripts/ci/ctest_report.py run --build-dir <build> -- -R <tests>`. It adds a TEMP folder of its own, which it deletes afterwards, and a report of failures and skips. `--jobs 1` before the `--` runs one test at a time. `--retry-failed` runs the failed tests once more and keeps the first attempt's result files. [CI-GATE-RUNNER.md](CI-GATE-RUNNER.md) has the details and the required opt-in tests.
- **Timing budgets have a self-test.** `budget_selftest_strict` misses two budgets on purpose and is registered as expected to fail; `budget_selftest_advisory` misses the same ones with `GLANCELOT_BUDGET_ADVISORY=1` and must pass with a warning.
- **Several tests run at a time:** `ctest -j 3`, or the runner above, which takes 3 by default (`--jobs N`). Budget tests start one by one after all others, and two tests with the same lock never run together. Budget tests still compete with other programs on the machine, so run them with nothing heavy alongside.
- **These subsets do not replace the full suite.** The PR's hosted `viewer` job and the full gate on the merge head run everything; AGENTS.md (pre-handoff checklist) says who runs what.
- **When a packet adds a test,** label it in the packet's own `cmake/<Feature>Tests.cmake`, right after its `add_test`. Do not edit `cmake/TestLabels.cmake`.

  ```cmake
  add_test(NAME reference_pin COMMAND reference_pin_tests ...)
  glancelot_test_labels(reference_pin LABELS process clipboard)
  ```

  Add each label that applies:
  - `ui` if it loads `ui/Main.qml`;
  - `budget` if it asserts timing. It then runs alone, after all tests that aren't budget tests;
  - `native` if it touches the real shell, trash, `subst`, `mklink` or a window that is not forced offscreen;
  - `process` if it starts any child process, including the decoder through `ViewerController::open` or `ThumbnailService`;
  - `clipboard` if it reaches the system clipboard, including through product code such as the viewer's or metadata model's copy functions. This also adds `RESOURCE_LOCK clipboard`.

  Never declare `fast`: a test with none of `ui`, `budget` or `native` gets it automatically, and that includes a test with no `glancelot_test_labels` call at all.
- **When a new test needs a lock or a higher limit.** Two other tests may run beside it. Ask again when a test grows.

  | If the test | Then |
  | --- | --- |
  | Maps a free drive letter, or needs one that stays free | `LOCKS drive-letters` |
  | Opens a window on the real desktop, or starts an X server | `LOCKS desktop` |
  | Holds more than about 1 GB, such as photos of 48 megapixels in several copies | `LOCKS large-photos` |
  | Measures speed | The label `budget` |
  | Is short, and has a limit of a few seconds that a busy machine could miss | `ALONE`: it runs like a budget test |
  | Is long, and has such a limit | More room in that limit, or a program of its own for that part |
  | Takes 20 s or more | `COST <seconds>` in `set_tests_properties`, so that it starts early |
  | Takes more than a third of its `TIMEOUT` | A higher `TIMEOUT`: at least three times the usual time |
  | Takes about 200 s | Split it. One long test at the end holds up the whole run |

  The times are those on the Windows gate machine, one test at a time. Starting the decoder, or many short processes, needs no lock. Neither does anything with a name of its own, so give every pipe, port and folder one. One thing to avoid: `stack_confirm_ui` counts the machine's shared memory segments of 2000 × 1500 and 2000 × 1400 pixels, so no other test lets the decoder make one of 12,000,000 or 11,200,000 bytes.

  ```cmake
  set_tests_properties(my_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 240 COST 62)
  glancelot_test_labels(my_test LABELS process LOCKS large-photos)
  ```
