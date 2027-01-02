# TIFF-READER-UPDATE review: PR 54

**Verdict: APPROVED** at `6249d3cda239991331b5adcc30df253eb8fde7e4`. Nothing blocks.

- **Reviewer:** a fresh-context local Opus subagent on the lead's Windows PC. I implemented none of this packet.
- **Reviewed:** `git diff origin/main...b3b4e9f697379930d48075881948190f062d56fa`, then `git diff b3b4e9f 6249d3c` (`qt_sbom.py`, its test, and the handoff).
- **Environment:** detached worktree, Windows 11, MSVC 2022, Qt 6.8.3, Release, offscreen, in a build slot. I compiled at `b3b4e9f` and ran the package steps and mutations at `6249d3c`; the commits between them change no compiled file.

## Findings

None blocks. N-1 and N-2 are worth a small follow-up.

- **N-1: two packaging paths would not notice a lost copy step.** `tools/platform/stage_linux.py:89-91` and the `qt-runtime` stage of the `Dockerfile` start from Qt's plugin folder and then copy this build's `qtiff` over Qt's. The plugin list compares names only, so if a later edit lost the copy line, Qt's file would ship and the SBOM would still say libtiff 4.7.2. Today the copy is there, and a missing source file stops the build. Fix: leave out `libqtiff.so` together with `libqicns.so` in both places. Then the list check reports it missing. Windows already works this way: both are excluded, and removing the install line makes the install fail.
- **N-2: `scripts/ci/gate_scope.py` doesn't know the new inputs of the image.** It still lists `tools` as a folder the build never reads. In trial commits that changed only `qt_sbom.py`, only `fetch_source.py`, only a pin, or only the plugin list, it answered `docker=false`. The hosted `linux-viewer` job covers a wrong pin and the download, but nothing before a release would run the image's own SBOM and list steps. The script belongs to the lead, and this PR itself gets `docker=true`.
- **N-3: no test covers the checksum comparison in `cmake/TiffSources.cmake:32`.** The same check in `fetch_source.py` is tested. I checked the CMake one by hand (below).
- **N-4:** `docs/handoff/TIFF-READER-UPDATE-HANDOFF.md` has a doubled empty line under "Decisions taken".

## What I checked

| Question | Result |
| --- | --- |
| Pins | Both archives in the PC's cache match the SHA-256 in `TiffSources.cmake`. Only two addresses, both HTTPS; only the Qt one may be redirected, and only to HTTPS |
| Checked before use | Every configure compares size and checksum before unpacking. An archive with one changed byte was deleted, and with no network the build stopped after four attempts (40 s) with both addresses, sizes, checksums and the folder. Nothing unchecked stayed in the cache |
| CI caches | The key holds the hash of `TiffSources.cmake`, and the same check runs on what the cache returns. The added actions are pinned by commit |
| Offline | With a filled cache and no network: configure, build and install pass, also with `BUILD_TESTING=OFF` |
| Source and settings | The compiled files are the ones in Qt's own `CMakeLists.txt` for the plugin. The settings are Qt's two headers, unchanged. libtiff 4.7.2 has no new setting that these files use |
| Compression types | The same set as before: none, CCITT, LZW, deflate, PackBits, PixarLog, SGI LogL and LogLuv, ThunderScan, NeXT. JPEG, LZMA, WebP and ZSTD were not in Qt's build and are not in this one |
| Old and new plugin | 2,029 generated files, each read in a separate process that names the plugin file it loaded: 14 compression types, 1 to 64 bits, integer and floating point, strips and tiles, planar, both byte orders, BigTIFF, CMYK, YCbCr with nine subsamplings, palette, ICC, eight orientations, multipage, and ordinary files with missing, wrong or unusual tags. **No file that opened before fails now.** Pages, sizes, orientation, resolution and colour profile are the same. The lead has the details |
| Speed | 12 large files, 15 rounds in changing order, performance cores, under the gate lock. The medians add up to 1,894 ms (old), 1,982 ms (new) and 1,923 ms (a second copy of the old one). For every file the spread between rounds is larger than the difference, so I see no clear change |
| Shared Qt folder | No file in it was changed by the configure, build, install and package runs |
| Compile settings | The same security settings as the application's own programs. The plugin exports only Qt's two entry points |
| Windows package | `stage_windows.py` passes. Exactly the seven listed plugins; `qtiff.dll` is this build's file by hash; `qt.conf` holds only `Prefix = ..`. The packaged decoder, with no Qt on `PATH`, read a TIFF with the package's own `qtiff.dll` |
| Docker image | I inspected the author's image of `b3b4e9f`: seven plugins, no `zlib1g-dev`, `libz.so.1` from `zlib1g`, libtiff 4.7.2 in the plugin, its checksum in the SBOM, and the decoder reads a TIFF. The build log shows 67 of 67 tests |
| SBOM | Run on Qt's real Windows documents: no reference without a target, no mention of the replaced version or of the plugin left out. No other Qt document that ships in JSON form refers to the replaced one |
| Hosted jobs | On `b3b4e9f`, `viewer` and `linux-viewer` ran `tiff_plugin`, `qt_sources` and `image_plugin_list`, and all tests passed. On `6249d3c` every job passes, `viewer` and `linux-viewer` included |
| Gate rules | `gate_scope.py` asks for Docker on this PR. The step "Does this gate need Docker?" is unchanged. `lead-merge.ps1` treats the PR as code |

Local tests: `tiff_plugin`, `qt_sources`, `image_plugin_list`, `animation`, `thumbnails`, `format`, `metadata`:

```
100% tests passed out of 7
```

## Mutations

One change at a time, restored afterwards.

| Change | Result |
| --- | --- |
| Download: checksum not compared | `qt_sources` fails |
| Download: redirect away from HTTPS allowed | `qt_sources` fails |
| Download: redirect allowed for every file | `qt_sources` fails |
| Download: file over the pinned size read on | no test fails; the size and checksum at the end still refuse it |
| SBOM: the plugin left out stays listed | `qt_sources` fails |
| SBOM: libtiff version not corrected | `qt_sources` fails |
| SBOM: system zlib not corrected | `qt_sources` fails |
| Plugin list: extra files allowed | `image_plugin_list` fails |
| Plugin list: one name dropped | `image_plugin_list` fails |
| CMake compares only the size | **no test fails** (N-3) |
| ZIP support left out | `tiff_plugin` fails |
| LZW support left out | `tiff_plugin` fails |
| `qicns` no longer excluded | `cmake --install` fails |
| Rebuilt plugin not installed | `cmake --install` fails |

## Unverified

- The Docker image and the Linux package at `6249d3c`. The author built both at `b3b4e9f`, before the last change to `qt_sbom.py`. For Linux that change was only read and unit-tested here; the gate runs Docker on it.
- `scripts/build.ps1 -Package` was read, not run; its steps are the install and `qt_sbom.py` that `stage_windows.py` runs too.
- A Windows Debug build, `linux_package.sh` itself, and speed on Linux.
- TIFF files from other programs. All files here are generated.
