# F4: soak, fuzzing and sanitizers

The thresholds below are **proposals** until the long runs have been measured. No long run has been made yet; the lead starts them and adds their numbers and links here.

## Thresholds

| Run | Passes when | State |
| --- | --- | --- |
| Soak, 30 minutes, Linux and Windows | The viewer's memory rises by at most 1 MiB in ten minutes over the last 20 minutes (least-squares line, one sample every 10 s); its largest memory stays within its limit for photos plus what the window takes before the first photo; every source file has the same SHA-256 afterwards | Proposed, not measured |
| Each fuzz target, 30 minutes | No sanitizer report and no broken promise, with `-max_len=262144` | Proposed, not measured |
| Viewer tests with ASan and UBSan | Every test that can run there passes, and no process, the decoder included, writes a report | Proposed, not measured |

## Commands

**Soak.** [tools/perf/README.md](../../../tools/perf/README.md) says what it does and how to read it. With Qt on `CMAKE_PREFIX_PATH`:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target glancelot glancelot-decoder glancelot_soak_driver glancelot-perf-fixtures
python3 tools/perf/soak.py --exe build/glancelot --driver build/soak --fixtures-tool build/glancelot-perf-fixtures --output soak.json
```

Run it twice on Linux: offscreen, and with `--xvfb`, which also draws the photos through textures. In a container, give `docker run` a limit such as `--memory=3g`, or the largest memory is compared with 40 % of a large machine.

**Fuzzing.** Clang only. [tests/fuzz/corpus/README.md](../../../tests/fuzz/corpus/README.md) has the build command. For each target and its corpus folders (`metadata_fuzz`: `seeds regressions`, `xmp_fuzz`: `xmp`, `ipc_fuzz`: `ipc`, `settings_fuzz`: `settings`):

```sh
export QT_HASH_SEED=0 ASAN_OPTIONS=detect_leaks=0 TMPDIR=/dev/shm
mkdir -p work && build-fuzz/ipc_fuzz -max_len=262144 -max_total_time=1800 -timeout=120 -rss_limit_mb=4096 work tests/fuzz/corpus/ipc
```

**Sanitizers.** Linux, GCC or Clang:

```sh
cmake -S . -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DBUILD_TESTING=ON \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer"
cmake --build build-asan --parallel
mkdir -p "$PWD/reports"
export ASAN_OPTIONS="detect_leaks=0:allocator_may_return_null=1:handle_segv=2:handle_sigbus=2:log_path=$PWD/reports/asan"
export UBSAN_OPTIONS="print_stacktrace=1:log_path=$PWD/reports/ubsan"
ctest --test-dir build-asan --output-on-failure -LE budget -E '^(build_hardening|diagnostics)$'
test -z "$(ls -A reports)"
```

The last line matters. The viewer sends its decoder's error output to the null device, so without `log_path` a report from the decoder is lost, and a test that expects a decoder to fail could pass because of it. `handle_segv=2` and `handle_sigbus=2` keep the app's own crash handler from taking ASan's place; otherwise a plain crash writes no report.

Left out, with the reason:

| Test | Reason |
| --- | --- |
| Label `budget` (`cache`, `folder_grid`, `fs_watch`, `fs_watch_budget`, `input_ui`, `meta_roles`, `perf_enum`, `recovery_controller`, `window_slots`) | They measure time or memory, which the sanitizers multiply |
| `build_hardening` | Hardening is off in a sanitizer build (`cmake/BuildHardening.cmake`), so there is nothing to check |
| `diagnostics` | It crashes on purpose and checks the app's own crash record and the size of the decoder. ASan takes the same signals, and its library makes the decoder larger |

Other tests have deadlines for a normal build. One that only times out there says nothing about memory: give it more time or name it here.

## What this doesn't see

- **Qt isn't instrumented.** ASan replaces `malloc` and `free` for it too, so our use of freed or too small heap blocks is found in our code and in calls such as `memcpy`. A wrong read or write in Qt's own code, in its image plugins or in its stack and global variables isn't found, and UBSan doesn't check Qt at all, apart from what its headers compile into our files.
- **Leaks aren't reported** (`detect_leaks=0`), because Qt and the font libraries keep memory until the end. The soak is the check for memory that grows.
- **The fuzz targets run one process.** They don't check the decoder's own reading of requests, which come from the viewer, nor the codecs. `ipc_fuzz` leaves out the JSON around a sidecar answer that `src/app/sidecar_service.cpp` checks privately.
- **The soak without a graphics card** draws with Qt's software renderer or Mesa. Memory in a graphics driver isn't measured.

## Results

To be added by the lead: run links, the soak's output and the figures that confirm or change the thresholds.
