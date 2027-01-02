# Fuzz corpus

Inputs for `tests/fuzz/metadata_fuzz.cpp`. The `fuzz-smoke` job in `.github/workflows/build.yml` replays each file, then fuzzes from them, on pull requests that touch the metadata parser.

Every byte is synthetic and written by `generate.py`: no photo, camera or person is behind any of it. To change the corpus, edit the script and run it. The job runs `generate.py --check`, which fails if a file differs from the script.

```
python tests/fuzz/corpus/generate.py
python tests/fuzz/corpus/generate.py --check
```

## Files

`seeds/` holds nineteen small valid files: a TIFF in each byte order, a JPEG with Exif, XMP, IPTC and ICC segments, a PNG with text and Exif chunks, a WebP with Exif and XMP chunks, and the headers of a CR3, a RAF, an ORF and an RW2 file with a date taken. The other ten are for the list of all details (META-01-FULL): a TIFF with every block and value type, a TIFF with its directory behind the picture, a JPEG with Photoshop resources, a PNG with XMP and a profile, a WebP with its details behind the picture, two TIFFs whose entries name one block again and again, a JPEG with an IPTC value that has a long length and goes on in the next segment, and a CR3 and an RW2 with XMP.

`regressions/` holds one input for each defect fixed by SAFETY-01, taken from `tests/metadata_safety_tests.cpp`:

| Input | Before the fix |
|---|---|
| `first-ifd-offset-int-max.bin` | `int` overflow in the bounds check |
| `sub-ifd-pointer-int-max.bin` | `int` overflow in the bounds check |
| `ascii-value-offset-near-int-max.bin` | `int` overflow in the bounds check |
| `count-times-size-wrap.bin` | A wrong value is reported. The fuzzer can't see that; the `metadata_safety` test does |
| `png-chunk-length-wrap.bin` | Endless loop |
| `webp-chunk-length-wrap.bin` | Endless loop |
| `webp-xmp-length-wrap.bin` | About 4 GB copied from past the end of the buffer; the fuzzer stops at the allocation |
| `exposure-time-beyond-int.bin` | Out-of-range conversion to `int` |
| `gps-degrees-beyond-int.bin` | Out-of-range conversion to `int` |

`ipc/` holds what a decoder process might answer, for `tests/fuzz/ipc_fuzz.cpp`. The first byte chooses the reader (photo, thumbnail, animation or sidecar) and the request, the second how many bytes arrive at a time. `generate.py` takes the protocol versions from `src/worker`, so after a new version `--check` fails until the script has run again: answers of an old version are refused at once and would test nothing.

`settings/` holds settings files for `tests/fuzz/settings_fuzz.cpp`: what the app has, a zero byte, and the file that is imported. Without a zero byte both are the same.

`xmp/` has a README of its own.

## Run it locally

On Ubuntu 24.04 with `clang-18` and `libclang-rt-18-dev`:

```
scripts/linux-bootstrap.sh --qt-only
cmake -S . -B build-fuzz -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_PREFIX_PATH=$HOME/Qt/6.8.3/gcc_64 \
  -DCMAKE_C_COMPILER=clang-18 -DCMAKE_CXX_COMPILER=clang++-18 -DGLANCELOT_FUZZ=ON -DBUILD_TESTING=OFF
cmake --build build-fuzz --target metadata_fuzz xmp_fuzz ipc_fuzz settings_fuzz
```

Set `QT_HASH_SEED=0` and `ASAN_OPTIONS=detect_leaks=0`, then run the command that the job's Fuzz step printed, with an empty folder in the place it shows. The fuzzer writes a failing input to the current folder.

`settings_fuzz` writes small files all the time; `TMPDIR=/dev/shm` keeps them in memory.

## A new finding

The repository and its CI logs are public. Don't commit, upload or describe a failing input before its fix is on `main`: report it to the lead privately. The input is added here, through `generate.py`, once the fix has merged.
