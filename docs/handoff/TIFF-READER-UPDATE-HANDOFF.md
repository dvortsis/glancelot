# TIFF-READER-UPDATE handoff

Written for: the lead and the fresh-context reviewer. Implementer: a Claude Code (Opus) subagent on the lead's Windows PC. It did not review this packet.

| | |
| --- | --- |
| Branch | `claude/tiff-reader-update`, PR 54 |
| Base | `c434979`; `main` at `98455c1` merged in as `2bb6ebe` |
| Commits | `39c81dc` plugin list; `5385ea2` TIFF plugin; `6782788` system zlib on Linux; `2bb6ebe` merge of `main`; `ef83d8a` zlib headers for Linux builds; `ad5160e` hosted Windows tests on the build's plugin; `b3b4e9f` folder layout of the build's plugins; `13a31c7` zlib in the Linux SBOM; and docs commits |
| Review diff | `git diff origin/main...<tip>` |

## What changed

**The TIFF plugin.** Every viewer build compiles the `qtiff` plugin of Qt Image Formats 6.8.3 with libtiff 4.7.2.

- `cmake/TiffSources.cmake` holds the two pins (address, size, SHA-256). Every configure checks both archives. `tools/platform/fetch_source.py` downloads a missing one: HTTPS only, four attempts, a time limit, no file kept unless it matches. Only the Qt archive may follow a redirect, because download.qt.io hands every request to a mirror.
- `cmake/TiffPlugin.cmake` unpacks what is compiled into the build folder, builds the plugin, and puts it in `<build>/qt/plugins`, a copy of Qt's plugin folder without Qt's own `qtiff`. A `qt.conf` beside the executables points there. On Linux `<build>/qt/lib` links to the installed Qt, because Qt's plugins look for its libraries there. The app, the decoder and the tests therefore run on the file that ships, and there is no silent fallback to Qt's. The installed Qt is not changed.
- Neither source is edited. The build uses Qt's libtiff configuration headers.
- `cmake --install`, `build.ps1 -Package`, `stage_windows.py`, `stage_linux.py` and the Dockerfile take the plugin from the build. The install step fails if the package's `qt.conf` points outside the package.
- `tools/platform/qt_sbom.py` writes a corrected Qt Image Formats SBOM for the package. The other Qt SBOMs are copied unchanged.
- The Qt install action in the hosted Windows job sets `QT_PLUGIN_PATH` to Qt's own plugins, and Qt searches that before `qt.conf`. The job's Tests step clears it, so that the tests run on the plugin that ships. `pluginComesFromTheBuild` fails if this goes wrong anywhere.
- Hosted CI and the gate runner cache the archives. Core-only and fuzz builds need neither.

**The plugin list.** Packages hold exactly the plugins in `cmake/ImagePlugins.cmake`; `qicns` is left out. The build folder keeps it, because the packages are what the list describes.

**Two repairs in the package tools.** `build.ps1 -Package` clears old plugin and SBOM files from the reused `dist` folder. `collect_build.py` reads the application version from the CMake cache, because its old pattern no longer matched `app/main.cpp`.

## Origin of the archives

- Both match the pinned sizes and checksums.
- `tiff-4.7.2.tar.gz` has a good GnuPG signature by key `B1FA7D81EEB8E66399178B9733EBBFC47B3DD87D` (Even Rouault). The fingerprint was found in two places: the signer's own GitHub account (github.com/rouault.gpg) and the `validpgpkeys` of Arch Linux's libtiff package. No libtiff page that publishes it was found.
- The Qt archive has no separate signature check here; it rests on the pinned checksum.

## Fail-before evidence

Fail-before evidence for `tiff_plugin` is with the lead.

Plugin list: without the exclude option, `cmake --install` fails and names `qicns.dll`.

## Results on Windows

Targeted `ctest`, on the tree of `5385ea2`:

```
thumbnails, metadata, animation, format, build_info, provenance_configure, docker_build_args,
metadata_safety, tiff_plugin, qt_sources, image_plugin_list
100% tests passed out of 11
```

On `b3b4e9f`, after a full build, the same 11 tests and `recovery_process` passed: 12 of 12. `test_qt_sources.py` on `13a31c7`: 7 of 7.

Hosted CI on `b3b4e9f`: `viewer`, `linux-viewer`, both `core` jobs, `fuzz-smoke` and `guard` passed.

Old plugin against new, on 45 generated files (uncompressed, LZW, ZIP, PackBits, CCITT G3 and G4, 8 and 16 bits, palette, CMYK, YCbCr, multipage):

- **Pixels:** all 45 are the same. A first run reported two small CCITT files as different. Their hashes also changed between runs of the same plugin, because the comparison included the unused bits at the end of each black-and-white row. It now compares pixels only.
- **Speed, large files:** best times add up to 2781 ms with the old plugin and 2807 ms with the new (+0.9 %). Single files range from 6 % faster to 18 % slower; the slower ones are mostly uncompressed or PackBits files.
- **Speed, small files:** in that same run all of them were 17 to 37 % slower with the new plugin, by at most 0.35 ms. A second run with random order, 12 rounds and both plugins in equal folders did not show it: medians add up to 17.65 ms (old) and 17.45 ms (new). The PC was in use by other builds during both runs.

Build time: the plugin takes 7 s to compile, and its CMake file adds 0.4 s to a configure that has the archives.

Also checked:

- `build.ps1 -Package` and `stage_windows.py`: seven plugins, the `qtiff.dll` of the build (same SHA-256), the corrected SBOM.
- The packaged decoder reads a TIFF with Qt not on `PATH`.
- The app starts from the build folder and shows a TIFF (exit 0, Direct3D).
- `-DBUILD_TESTING=OFF`: configure, build and install exit 0.
- No network: with an empty cache the configure stops and names both files, addresses, sizes, checksums and the folder; with a filled cache both archives are verified and used. A changed archive is rejected.

## Results on Linux (Docker, on `b3b4e9f`, under the gate lock)

- `docker build`: `100% tests passed, 0 tests failed out of 67`, and the plugin list matches.
- Runtime image: seven plugins, the corrected SBOM, no `zlib1g-dev`. `libqtiff.so` resolves `libz.so.1` to the image's `zlib1g` package, and the image's decoder reads a TIFF with it.
- Linux package (`tools/platform/Dockerfile.package`): 67 of 67 tests; the package, dependency, smoke and archive checks passed. The audit lists `libz.so.1` as a system library and Qt's libraries as packaged. The existing "not found" checks cover the plugin in both.
- The packaged plugin's run path is `$ORIGIN/../../lib`, as in Qt's own plugins.
- Qt's Linux `libQt6Core`, `libQt6Gui` and `libqtiff` all link to `libz.so.1` (`readelf -d`).
- WSL has no Docker access on this PC, so the package was built from Windows with the arguments of `linux_package.sh`, not through that script. The toolchain image was the Dockerfile's `qt` stage plus `xvfb` and `libgl1-mesa-dri`, which the tests need.
- `13a31c7` came after these builds. It changes only `qt_sbom.py` and its test. The new script was run in the `qt` stage on Qt's real Linux documents.

## Decisions taken


- **Build the plugin in every build.** Alternatives: replace the file inside each installed Qt (every machine and image would need the same change, and the shared Qt on the lead's PC must not change), or commit a prebuilt binary (nobody could check it against its source).
- **zlib: the one that Qt was built with.** On Windows that is the copy inside Qt 6.8.3 (zlib 1.3.1), which changes only with Qt. On Linux it is the system's `libz.so.1`, because Qt's Linux binaries use it too; the distribution updates it (Ubuntu 24.04 in the Docker image, the user's own for the Linux package). `zlib1g-dev` is a build-time package only.
- **One corrected JSON SBOM** instead of Qt's three documents for that module.

## Grant check

`git diff --name-only origin/main...HEAD`: every file is in the packet's grant (packaging parts of the root `CMakeLists.txt`, `cmake/*`, `scripts/build.ps1`, `scripts/linux-bootstrap.sh`, `tools/platform/*`, `Dockerfile`, the two workflows, notices, `BUILDING.md`, `docs/SUPPORTED-CAPABILITIES.md`, new tests, this file). The packet named one new `cmake/*.cmake` file; the lead approved three. The workflow changes cache the source archives, set their folder and clear `QT_PLUGIN_PATH` for one Tests step; they need the `lead-grant` label, which the PR has.

## Open

- `-DGLANCELOT_FUZZ=ON` was run only by hosted `fuzz-smoke` (passed on `b3b4e9f`), because it needs clang.
- Not run: a Debug build on Windows (its plugin should be named `qtiffd.dll`), and `linux_package.sh` itself.
- Not measured: speed on Linux, and speed on a PC with no other load.
