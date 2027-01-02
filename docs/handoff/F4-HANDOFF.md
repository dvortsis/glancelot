# F4 handoff

- **Branch:** `claude/f4-soak`, PR [dvortsis/glancelot#209](https://github.com/dvortsis/glancelot/pull/209), draft
- **Base:** `lead/integrate-27` at `df2f4d5955`
- **Code commit that the queued runs use:** `18a6e05d0c`. Later commits only touch documents.
- **The app doesn't change.** Nothing here is built by default, installed or run by `ctest`.

Nothing was built or run when this was written. The queue decides; see "Runs".

## What is there

1. **Soak** (`tools/perf/soak.py`). One script for Linux and Windows. It runs the app as it ships for 30 minutes: stepping through the photos of 12 to 60 megapixels, comparing two and four, scrolling grids of 1,000 and 10,000 entries, playing a generated 100-frame GIF and stepping through its frames. Every two minutes it ends one decoder, only ever a child of the viewer it started, and not while the GIF is open. It samples the viewer and its decoders every 10 s, hashes the source files before and after, and prints the reason for each failure.
2. **How it drives the app.** Qt loads a small plugin (`tools/perf/soak_driver.cpp`) into the unchanged app through `QT_QPA_GENERIC_PLUGINS`. The plugin runs `soak_driver.qml` in the app's QML engine, which calls what `ui/Main.qml` calls. The script removes `QV4_*`, so the app sets its own values for the interpreter and the collector.
3. **Trial and fault.** `--trial` takes a minute with tiny photos and says itself that it proves nothing. `--fault leak` loses memory at four times the allowed rate and must fail with `slope`.
4. **Fuzz targets.** `ipc_fuzz` covers what a decoder process says to the viewer: photos, thumbnails, animations and the values of a sidecar answer. `settings_fuzz` covers `settings.json`, an imported file and the recovery's merge. Both stop on a broken promise too, for example when a damaged settings file is written to. Their inputs come from `generate.py`, which takes the protocol versions from the source.
5. **Sanitizers.** The command, the tests that can't run there and what the result leaves out are in `docs/verification/F4/README.md`.

## What was looked at first

| Option | Used? |
| --- | --- |
| `tools/perf` (`replay.py`, `perf_replay.hpp`, the fixture generator and its check) | The generator and the check are used. The replay drivers stop after 5 and 15 minutes, and they need `--perf-report`, whose recorder takes memory that the shipped app doesn't |
| `metadata_fuzz`, `xmp_fuzz`, the `fuzz-smoke` job | The new targets follow them and use the same flags |
| libFuzzer | Yes, for the real targets. The Linux machine's image has no clang |
| Qt Test, Qt's `-qmljsdebugger`, Squish-like drivers | No: Qt Test drives a test program and not the app; the debugger changes how the engine runs |
| heaptrack, Massif | No: not installed, a download, and they change the memory that is measured. Good for finding the cause once the soak is red |
| `/proc` and the Windows process functions through `ctypes` | Yes; `psutil` would be a new dependency |

## Runs

Queued on the Linux machine, not waited for. Patches are outside the repository, because these tests shouldn't cost every gate some minutes.

| Run | Must be |
| --- | --- |
| `f4_verdict`, `f4_soak_trial`, `f4_soak_xvfb`, `qml_memory_start` | Green. Each soak prints `PASSED, but a trial proves nothing` |
| `f4_soak_leak` | **Red**, with `FAILED slope:` as the only `FAILED` line |
| `f4_ipc`, `f4_settings` | Green: every committed input, then a minute of random changes. GCC's sanitizers and a small driver stand in for libFuzzer, so no coverage guides them |
| `f4_fault_1` to `f4_fault_7` | **Red**, each within seconds. Each has one check or promise broken in the app's code. This is the fail-before evidence, and it shows that the committed inputs get as far as the results |
| Ten test programs built with ASan and UBSan, then `f4_reports` | Green; `f4_reports` fails if any process wrote a report |
| `thumbnails` with a decoder that writes to address 0 on purpose | `f4_reports` **red** with `SEGV`. Shows that a decoder's report isn't lost, neither to the null device nor to the app's own crash handler |

The seven faults: half of a photo's rows (1), a thumbnail that is too wide (2), a delay of 0 (3), nine stars (4), a damaged settings file that is written to (5), an unknown setting that gets lost (6), a merge that gives something else the second time (7).

## Grant check

`git diff --name-only df2f4d59..HEAD` gives `cmake/SafetyTests.cmake`, `tests/fuzz/**`, `tools/perf/**`, this file and `docs/verification/F4/README.md`. All are in the grant. The include line in `CMakeLists.txt` wasn't needed.

## Decisions taken

- **A plugin in place of a driver in `src/app`.** The app stays as it ships. What it costs: the script can't read the app's resource ledger, so it works out the limit from outside with the same rule.
- **The largest memory is the system's own high-water mark**, not the largest of the samples, which would miss a short peak.
- **Rounds are all the same and end at the same photo.** One photo of 60 megapixels takes 240 MB, so a line through mixed moments can be steep by chance. The verdict uses the queue row's rule; the slope at the end of each round is printed beside it.
- **A photo whose decoder was ended is opened once more** and must come then. More failed photos than the ended decoders explain are a failure.
- **The GIF's decoder is never ended.** An animation that loses it stops and stays stopped, so the run would count that as a failure.
- **Grids of 100,000 entries are left out**: listing them would take up most of a round.
- **The fixture tool and the plugin are in `cmake/SafetyTests.cmake`, excluded from a normal build.** The standalone project in `tools/perf` stays as it is.
- **`ipc_fuzz` is compiled with `-fno-access-control`** and hands the bytes to the readers' private functions. The other way would have been a test hook in three app files.

## Text for `build.yml` (the lead applies it; not run)

Everything stays on GitHub's own runners, and nothing here gets a `pull_request` path to the gate machines.

1. In `workflow_dispatch.inputs`, add the target. A run without it does what it does today:

   ```yaml
         target:
           description: Which fuzz target the minutes are for
           type: choice
           options: [metadata_fuzz, xmp_fuzz, ipc_fuzz, settings_fuzz]
           default: metadata_fuzz
         sanitizers:
           description: Run the tests with ASan and UBSan instead of the long fuzz
           type: boolean
           default: false
   ```

2. In `guard`, so that a sanitizer run isn't a fuzz run as well: add `SANITIZERS: ${{ inputs.sanitizers }}` to the step's `env` and `&& [ "$SANITIZERS" != true ]` to its first `if`. Add these paths to the `git diff` list:

   ```
   'src/app/decode_client.*' src/app/thumbnail_service.cpp src/app/animation_stream.hpp 'src/worker/*_protocol.hpp' \
   'src/app/settings_*' include/glancelot/settings_file.hpp include/glancelot/settings_recovery.hpp \
   ```

3. In `fuzz-smoke`, build `metadata_fuzz xmp_fuzz ipc_fuzz settings_fuzz`. In the replay step, add `tests/fuzz/corpus/ipc/*.bin tests/fuzz/corpus/settings/*.bin` to the list and choose by folder:

   ```bash
   case "$input" in */xmp/*) target=xmp_fuzz;; */ipc/*) target=ipc_fuzz;; */settings/*) target=settings_fuzz;; *) target=metadata_fuzz;; esac
   ```

4. In the `Fuzz` step, add `TMPDIR: /dev/shm` and `TARGET: ${{ inputs.target }}` to `env`, and replace the last `if` with this. The message below it stays:

   ```bash
   declare -A folders=([metadata_fuzz]="tests/fuzz/corpus/seeds tests/fuzz/corpus/regressions" [xmp_fuzz]=tests/fuzz/corpus/xmp
                       [ipc_fuzz]=tests/fuzz/corpus/ipc [settings_fuzz]=tests/fuzz/corpus/settings)
   ok=true
   if [ -n "$MINUTES" ]; then
     [ -n "${folders[$TARGET]:-}" ] || { echo "::error::unknown target"; exit 1; }
     fuzz "$TARGET" ${folders[$TARGET]} -- "${options[@]}" || ok=false
   else
     short=(-seed=1 -runs=20000 -max_total_time=60 -max_len=8192 -timeout=25 -rss_limit_mb=2048)
     fuzz metadata_fuzz ${folders[metadata_fuzz]} -- "${options[@]}" || ok=false
     fuzz xmp_fuzz ${folders[xmp_fuzz]} -- "${xmp_options[@]}" || ok=false
     fuzz ipc_fuzz ${folders[ipc_fuzz]} -- "${short[@]}" || ok=false
     fuzz settings_fuzz ${folders[settings_fuzz]} -- "${short[@]}" || ok=false
   fi
   if [ "$ok" = false ]; then
   ```

5. A new job. Its log is public, so it names the failed tests and withholds every report:

   ```yaml
     sanitizers:
       if: ${{ github.event_name == 'workflow_dispatch' && inputs.sanitizers }}
       runs-on: ubuntu-24.04
       timeout-minutes: 350
       permissions:
         contents: read
       steps:
         - uses: actions/checkout@11d5960a326750d5838078e36cf38b85af677262 # v4.4.0
           with:
             persist-credentials: false
         - run: scripts/linux-bootstrap.sh --qt-only
         - name: Build
           run: |
             cmake -S . -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DBUILD_TESTING=ON -DCMAKE_PREFIX_PATH="$HOME/Qt/6.8.3/gcc_64" \
               -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer"
             cmake --build build-asan --parallel 4
         - name: Test
           run: |
             mkdir "$RUNNER_TEMP/reports"
             export ASAN_OPTIONS="detect_leaks=0:allocator_may_return_null=1:handle_segv=2:handle_sigbus=2:log_path=$RUNNER_TEMP/reports/asan"
             export UBSAN_OPTIONS="print_stacktrace=1:log_path=$RUNNER_TEMP/reports/ubsan"
             failed=0
             ctest --test-dir build-asan -j 2 -LE budget -E '^(build_hardening|diagnostics)$' > "$RUNNER_TEMP/ctest.log" 2>&1 || failed=1
             grep -E 'tests passed|\((Failed|Timeout|SEGFAULT|Subprocess aborted|Not Run)\)' "$RUNNER_TEMP/ctest.log" || true
             reports=$(ls "$RUNNER_TEMP/reports" | wc -l)
             echo "$reports processes wrote a report. Details are withheld, because this log is public."
             [ "$failed" = 0 ] && [ "$reports" = 0 ]
   ```

   `linux-bootstrap.sh --qt-only` also installs Xvfb and Mesa, which the configure step needs.

The 30-minute soak isn't in this text: another program on a shared runner can move its figures. It belongs on the gate machines, started by the lead.

## Unverified

- Everything under "Runs" until the logs are there, and every threshold.
- The build of the two targets with clang and libFuzzer. The hosted `fuzz-smoke` job of this PR configures them, but builds only the two older ones until `build.yml` changes.
- The whole soak on Windows. It needs the Windows machine; the plan is with the lead.
- How long all tests take with the sanitizers, and which of them only run out of time.
- The soak with photos of full size. The trial's photos are 64 x 48 and always read whole; large ones are shown scaled first. By reading, the driver waits for the whole photo, also when the decoder of that second step was ended.
- `--fault leak` at the rate of the long run.
- The soak with a real graphics card.

## Open questions for the lead

1. **Clang for the Linux machine, yes or no?** The 30-minute fuzz runs need `clang-18` and `libclang-rt-18-dev`, which is a download. The other way is the hosted job with the text above.
2. **Which slope decides?** The row's rule takes all samples, and one photo more or less is up to 240 MB. An estimate: if the memory swings by 100 MiB within a round, 120 samples give a line that is uncertain by about 1.5 MiB a minute, and the limit is 0.1. A good run could fail by chance, and a small leak pass. Recommended: judge the samples at the end of each round, where the same photo is shown. The script prints that slope already, but the row's rule is the verdict until the lead decides. Please also start one 30-minute run with `--fault leak`; it shows whether the rule finds 4 MiB in ten minutes at all.
3. **The limit for the largest memory says little on a large machine.** Proposed: the Linux run that counts gets `docker run --memory=3g`.

UI skills: not used, because no part of the interface changes.
