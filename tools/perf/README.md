# Local performance measurement tools

This is PERF-MEASURE-01 tooling. Candidate 8e2b1fd has independent Claude review
approval; integration and checks on the integrated commit remain required.
Nothing uploads data or changes the viewer cache/scheduler policy.

## Build and generate fixtures

Windows, from this lane worktree:

```powershell
./tools/perf/build_tools.ps1
$env:PATH = "C:/src/Github/Glancelot/.tools/Qt/6.8.3/msvc2022_64/bin;" + $env:PATH
./build-codex-perf-measure/perf-tools/glancelot-perf-fixtures.exe tools/perf/fixtures-v1.json .cache/new-fixtures --smoke
python tools/perf/verify_fixtures.py .cache/new-fixtures
```

Linux, with the pinned Qt 6.8.3 toolchain on PATH/CMAKE_PREFIX_PATH:

```sh
sh tools/perf/build_tools.sh
build-codex-perf-measure/perf-tools/glancelot-perf-fixtures tools/perf/fixtures-v1.json .cache/new-fixtures --smoke
python3 tools/perf/verify_fixtures.py .cache/new-fixtures
```

The Windows wrapper reuses scripts/build.ps1 to import MSVC and the shared .tools
Qt environment; it compiles the viewer but does not rerun unrelated UI tests.
The standalone tools CMake project adds no generator/encoder dependency to the viewer.

Omit --smoke for the full matrix: JPEG and PNG at 12/24/45/60 MP, mixed folders
with exactly 1,000/10,000/100,000 entries, and a six-level binary nested tree.
The generator writes only into a new or empty directory, leaves a generated-root
marker, and refuses to overwrite an existing output. It never removes files.
Use a distinct ignored directory for another run, including after an interrupted run.

Smoke mode explicitly identifies itself with an id ending in -smoke and profile
smoke. Its images are 64x48, mixed directories are capped at 100 entries each, and
its tree depth is two. It is correctness evidence only, never a large-image benchmark.

fixture-index.json records the source manifest hash, Qt version, actual relative
paths, encoded SHA256 hashes and actual image dimensions. The verifier independently
parses JPEG/PNG headers, hashes every file and counts mixed-folder entries.
For comparable reports, use the fixture id plus the index SHA256 as the fixture
identifier. Do not assume encoded bytes match across different Qt/codec builds;
verify the hashes. No user images are required.

## Reports and checks

The viewer's --perf-report option writes schema-1 JSON atomically on quit. It opts
into tracing; GLANCELOT_PERF_TRACE=1 can also enable instrumentation. Set
GLANCELOT_PERF_FIXTURE_ID to the public generated-fixture identifier and
GLANCELOT_PERF_BUILD to the measured version/commit. Unspecified/unversioned metadata
is explicit and cannot pass comparison. No path or EXIF field is accepted in the
performance report context. The older --report option is separate and contains paths.

report.schema.json defines the structural schema. validate_report.py additionally
checks percentile order and split totals. When raw spans are present it independently
recomputes every metric and flag split, rejecting raw/summary disagreements. All durations
are nanoseconds on a process-relative steady clock. A generation is stage-local:
worker/navigation request generation or rendered QImage revision. Worker clock origins
must not be subtracted from parent timestamps.

CPU upload/render submission spans do not measure GPU completion, compositor or
physical display latency. Startup ends at a Qt image frame-swap notification, not
proof of calibrated/physically correct presentation. A hidden/unexposed window may
successfully decode without any upload or frame-swap spans. Cold currently denotes
process-first full decode/startup, not a cold filesystem/server/shader cache.

The current cache_lookup stage mixes two operations: ThumbnailService performs
real memory-cache lookups, while explicit full-image opens only stat the source
and build a revision key inside that span. The viewer never reads its retained
image cache on this path. Only real thumbnail hits set CacheHit, but the miss
split includes viewer key preparation as well as real thumbnail misses. Therefore
the combined count, miss count, percentiles and totals cannot establish a cache
hit rate or pure cache-lookup latency. Interpret existing baseline cache_lookup
tables with this limitation; do not use them to claim cache effectiveness.
This caveat changes no cache policy (CACHE-01 remains Gemini-owned).

```powershell
./build-codex-perf-measure/perf_trace_tests.exe
python tools/perf/test_report.py build-codex-perf-measure/perf_trace_tests.exe
python tools/perf/test_fixture_integrity.py .cache/perf-fixtures-smoke-a
python tools/perf/test_compare.py build-codex-perf-measure/perf_trace_tests.exe
python tools/perf/validate_report.py .cache/report.json
python tools/perf/compare.py .cache/baseline.json .cache/changed.json --percent 10 --min-samples 50 --split useful
```

Comparison requires matching fixture, platform/backend, measured conditions, equal
sample counts and zero dropped spans. It compares each measured stage's p95 with
an optional JSON --thresholds object, for example {"decode": 5, "upload": 10}.
--noise-floor-ns supplies an explicit absolute tolerance. --split selects a flag
condition such as hit, miss, cold, warm or useful. Useful excludes failed, cancelled
and stale spans. The other conditions can overlap; never sum stage p95 values and
call that end-to-end p95.

Exit codes are 0 (passes thresholds), 1 (regression) and 2 (incomparable/inadequate
evidence). The default 50-sample minimum deliberately refuses a one-open smoke
report as broad benchmark evidence. No-sample stages are reported explicitly.
Thresholds never turn a missing, truncated or mismatched workload into a pass.

## Replay and repeated captures

```powershell
./tools/perf/replay.ps1 -Exe ./build-codex-perf-measure/glancelot.exe -Fixtures .cache/new-fixtures -Output .cache/new-replay -Python python -Runs 1 -Steps 5 -Cycles 2 -RequireRender
```

```sh
sh tools/perf/replay.sh --exe ./build-codex-perf-measure/glancelot --fixtures .cache/new-fixtures --output .cache/new-replay --runs 1 --steps 5 --cycles 2 --require-render
```

Use a new or empty output directory outside the source fixtures. Both wrappers use
replay.py, which verifies all source hashes before and after. The app's bounded,
explicit standard-v1 test driver exercises open, next N, reverse N, folder jumps,
scrolling, combined cursor preview, a real thumbnail cache miss/hit pair, rapid-open
cancellation, corrupt-file failure and recovery. It requires --perf-report and
--no-resume; normal launches do not construct it. No QML/keyboard bindings, decoder
policy or original media are changed. An independent correctness verdict and the
trace assertions must both pass.

Each capture fixes Slate & Ice dark and 1180x780, isolates preferences, records actual
executable SHA256 and source commit, and incorporates the dataset index hash and
steps/cycles into the fixture identifier. For a packaged/container runtime without
Git, replay.py accepts --source-commit with 40 hex digits, explicitly labeling it as
declared provenance while still measuring the binary hash. Logs stay local.

--runs supports 1..50 fresh processes. aggregate.json recomputes percentiles from
raw duration samples, preserves condition splits and omits a fictitious combined
process timeline. aggregate.aggregation.json records input report hashes and capture
count. The tool caps aggregation at 200 captures, 64 MiB per input and two million
spans. It never averages p95 values. A one-run smoke remains inadequate for broad
performance qualification. Startup, filesystem-cache state and native physical
presentation remain distinct concepts.

## How soon an opened photo is there, with and without a change

first_picture.py compares two builds of one commit: as it is, and without a change that a patch takes back (`git diff <tip> <tip
without the change> -- app include src`). One call builds both, generates photos of 24, 45 and 67 megapixels, measures in turns and
prints one table. It needs about 7 minutes after the builds and 1 GB in the work folder, and deletes the photos at the end.

```sh
python3 tools/perf/first_picture.py --work build/first-picture --without without.patch
```

--build-only and --measure-only do one half each. On Windows the second half needs the desktop, because only a window in front keeps a
decoder waiting; the script stops if the window isn't in front. On Linux it runs without a screen, so its pauses are not those of a
drawn window.

The paced-v1 driver in the app steps with Next, by default 1.5 seconds after each picture. The photos are copies that were neither read
ahead nor cached. The view (2048 or 3840) is set by the driver, whatever the screen.

| In the table | Meaning |
| --- | --- |
| picture | from the start of the photo's first decode_queue to the end of its first decode that made a picture |
| start | that decode_queue alone: what starting a decoder takes |
| pause | the longest pause of the interface thread in the second after the picture, seen by a timer of 1 ms |
| gain, growth | the median without the change minus the one with it; for pauses the other way round |

Before it measures, it looks for a waiting `glancelot-decoder --ahead` in both builds, prints the memory of that process, and stops if
the build with the change has none or the other has one. The first photo of each process isn't counted.

## Remaining packet work

Final full viewer Docker checks, owner-controlled baseline failures, worker phase boundary
review, independent Claude review and integration remain open. Hardware/SMB/high-refresh
claims require separate measured evidence.


For an isolated Docker software-GL display, container_replay.sh accepts EXE FIXTURES
NEW_OUTPUT SOURCE_COMMIT [RUNS]. Run it in an ephemeral container with --network none,
no published ports, read-only source/fixture mounts and a writable results mount.
It creates a private authenticated localhost VNC display, refuses existing display 99
endpoints, and terminates only its own server. It does not use the production browser
entrypoint. Native and Linux 50-capture evidence is in the verification record; it is a smoke
workload under uncontrolled hardware conditions, not a hardware qualification result.

The verifier derives every expected image, mixed-folder entry and nested-tree path
from the versioned manifest. It rejects incomplete indexes, dimensions inconsistent
with the manifest, unexpected files/directories and mismatched Qt provenance.
test_fixture_integrity.py uses only a temporary copy of generated smoke fixtures
and checks these failures both normally and under Python -O.

## Soak (F4)

`soak.py` runs the app as it ships for half an hour: it steps through the full-size photos, compares two and four of them, scrolls grids of
1,000 and 10,000 entries, plays a generated 100-frame GIF and steps through its frames, and ends one decoder every two minutes, though never the one of the GIF. A small Qt
plugin, `soak_driver.cpp`, runs `soak_driver.qml` inside the app; Qt loads it because of `QT_QPA_GENERIC_PLUGINS`, so the app itself has no
code for this. The script takes `QV4_*` out of the environment, so that the QML engine runs as it does for a person.

```sh
cmake --build build --target glancelot glancelot-decoder glancelot_soak_driver glancelot-perf-fixtures
python3 tools/perf/soak.py --exe build/glancelot --driver build/soak --fixtures-tool build/glancelot-perf-fixtures --output soak.json
```

On Windows the two programs end in `.exe`, and Qt's `bin` folder is on `PATH`, as for the tests. On Linux it draws offscreen when there is no
display; `--xvfb` draws through Mesa on an X server of its own, which is the only way without a graphics card that reaches the photo canvas's textures.

The run fails, with the reason, when

- the viewer's resident memory (its working set on Windows) rises by more than 1 MiB in ten minutes, as the least-squares line through the last
  two thirds of the run (20 of 30 minutes) says;
- its largest memory is above the app's own limit for photos plus what the window took before the first photo. The script works the limit out
  as the app does: 40 % of the free memory, or the container's limit, less 64 MiB. On a computer with much free memory this can hardly
  fail, so give a container a limit: `docker run --memory=3g`;
- a source file is gone, new or changed (SHA-256 of every one before and after);
- something was never done, a step took more than 30 s, or a photo whose decoder was ended didn't come back.

It also prints the slope of the private memory, of the decoders, and of the samples at the end of each round, where every round shows the same photo.

`--trial` takes a minute with tiny photos and **proves nothing** about memory; it shows that the run works. `--fault leak` has the app lose memory
four times as fast as allowed, and must fail with `slope`. `python tools/perf/test_soak.py` checks the verdict on made-up runs.
