# Current supported capabilities

What the current alpha on `main` does, per platform, and what is still unverified. It describes delivered behaviour, not the full requirement inventory in [REQUIREMENTS.md](REQUIREMENTS.md). Every row names the code or the verification record it rests on. When this page and the code disagree, the code wins; please report the mismatch.

Last checked in full against `main` at `f325ef6` (October 22, 2026). The test results, the image formats, the "Colour" row, "File operations", and the F053, F054 and F015 rows of "Also delivered" were checked at `03906e6` (December 23, 2026).

## Platforms at a glance

| Platform | Status | How it is tested | Evidence |
| --- | --- | --- | --- |
| **Windows 11 x64** | Primary platform. Native C++20 / Qt 6.8.3 Quick app with a GPU canvas, plus a portable ZIP. | Full suite through `scripts/build.ps1 -Test` on the gate machine: 82 of 82 on `f326ef5` (December 23, 2026), twice in a row. A clean-machine install has not been qualified. | `docs/verification/INTEGRATE-9/README.md`; `BUILDING.md` |
| **Linux, Docker browser desktop** (amd64) | Supported. The same Qt app runs on a Linux server and is streamed to a browser through TigerVNC/noVNC. | `docker build` compiles the app and runs the full suite offscreen: 81 of 81 on `f326ef5` (December 23, 2026). | `Dockerfile`; `docs/DOCKER.md`; `docs/verification/DOCKER-BROWSER.md`; `docs/verification/INTEGRATE-9/README.md` |
| **Linux, native desktop** | Experimental. A local X11/XWayland package for Ubuntu 24.04 x86_64 exists. No native Wayland plugin. | Package built and smoke-tested in a separate Ubuntu runtime with software OpenGL: PNG and JPEG decode and real screenshot colours. No test on a physical desktop. | `tools/platform/LINUX-PACKAGE.md`; `docs/verification/PLATFORM-01.md` |
| macOS | Not supported. | None. | — |

The core library (navigation, sorting, file planning) also builds and runs its tests without Qt on GitHub's `ubuntu-24.04` and `windows-2022` runners (`.github/workflows/build.yml`, job `core`).

## Image formats

Decoding happens in a separate `glancelot-decoder` process. It sniffs the file content, checks it against an allowlist, limits their size (see "Large images" below), and converts the pixels to 8-bit sRGB (`src/worker/main.cpp`). Folder browsing only lists files whose extension is on the navigation allowlist (`imageCategory` in `src/core/navigation.cpp`).

Each format needs a Qt image plugin:

- **Windows.** Local Windows builds and the `build.yml` Windows job install Qt's `qtimageformats` module (`BUILDING.md`, `.github/workflows/build.yml`). The portable package gets its plugins through Qt's deploy script (`CMakeLists.txt`, `qt_generate_deploy_qml_app_script`), and the install fails unless they are exactly the ones listed in `cmake/ImagePlugins.cmake`. The authoritative self-hosted gate job uses the main checkout's local Qt, which includes these plugins.
- **Hosted advisory Windows job.** The hosted job in `windows-gate.yml` installs `qtimageformats` too (EN-01, with EN-02's integration).
- **Docker.** Since EN-02 the image installs `qtimageformats` with `qtbase`, `qtdeclarative`, `qtshadertools` and ICU (`Dockerfile`, `qt` stage), the `qt-runtime` stage checks the plugins against the same list, and the runtime stage checks that their libraries are present. `AnimationTests::testMultipageTiffNavigation` passes in the Docker build stage (`docs/verification/EN-02-REVIEW.md` on `claude/review-en-02`).

The two tables below hold for Windows and for the Docker browser desktop alike, unless a row names one of them.

### Formats and variants

Every row is tested. A file name is a fixture that `scripts/generate-fixture.py --formats` writes. `tests/format_fixture_tests.cpp` decodes it in the decoder process, as a photo and as a thumbnail, and checks its size and pixels. It also checks every frame, delay and page the way the viewer plays them. The other names are tests in `tests/`. `scripts/ci/check_capabilities.py` compares both tables with `tests/format-fixtures.json` on every pull request.

| Format | Extensions | Variant | Fixture or test |
| --- | --- | --- | --- |
| JPEG | `.jpg` `.jpeg` | Grey | `jpeg-grey.jpg` |
| JPEG | `.jpg` `.jpeg` | Colour, full and half colour resolution | `jpeg-colour.jpg`, `jpeg-colour-420.jpeg` |
| JPEG | `.jpg` `.jpeg` | Progressive | `jpeg-progressive.jpg` |
| JPEG | `.jpg` `.jpeg` | ICC profile, converted to sRGB | `jpeg-icc.jpg` |
| JPEG | `.jpg` `.jpeg` | EXIF orientation | `AcceptanceTests::jpegOrientationApplied` |
| JPEG | `.jpg` `.jpeg` | CMYK, converted to sRGB by its ICC profile if it has one | `jpeg-cmyk.jpg`, `jpeg-cmyk-plain.jpg`, `jpeg-ycck.jpg`, `jpeg-cmyk-icc.jpg` |
| PNG | `.png` | Grey: 1, 2, 4, 8 and 16 bits | `png-grey-1.png`, `png-grey-2.png`, `png-grey-4.png`, `png-grey-8.png`, `png-grey-16.png` |
| PNG | `.png` | Colour: 8 and 16 bits | `png-colour-8.png`, `png-colour-16.png` |
| PNG | `.png` | Palette: 1, 2, 4 and 8 bits | `png-palette-1.png`, `png-palette-2.png`, `png-palette-4.png`, `png-palette-8.png` |
| PNG | `.png` | Alpha channel: grey and colour, 8 and 16 bits | `png-alpha-8.png`, `png-alpha-16.png`, `png-grey-alpha-8.png`, `png-grey-alpha-16.png` |
| PNG | `.png` | Transparent colours without an alpha channel | `png-transparent-palette.png`, `png-transparent-grey.png`, `png-transparent-colour.png` |
| PNG | `.png` | Interlaced | `png-interlaced.png` |
| PNG | `.png` | ICC profile, converted to sRGB | `png-icc.png` |
| PNG | `.png` | EXIF orientation | `png-turned.png`, `png-turned-at-end.png` |
| BMP | `.bmp` | Palette: 1, 4 and 8 bits | `bmp-palette-1.bmp`, `bmp-palette-4.bmp`, `bmp-palette-8.bmp` |
| BMP | `.bmp` | Run-length: 8 bits | `bmp-run-length.bmp` |
| BMP | `.bmp` | Colour: 16, 24 and 32 bits | `bmp-colour-16.bmp`, `bmp-colour-565.bmp`, `bmp-colour-24.bmp`, `bmp-colour-32.bmp` |
| BMP | `.bmp` | Alpha channel | `bmp-alpha.bmp` |
| BMP | `.bmp` | Top row first | `bmp-top-down.bmp` |
| GIF | `.gif` | Still, with and without interlacing | `gif-still.gif`, `gif-interlaced.gif` |
| GIF | `.gif` | Transparent colour | `gif-transparent.gif` |
| GIF | `.gif` | Animated | `gif-animated.gif` |
| WebP | `.webp` | Lossless, with and without alpha | `webp-lossless.webp`, `webp-lossless-alpha.webp` |
| WebP | `.webp` | Lossy, with and without alpha | `webp-lossy.webp`, `webp-lossy-alpha.webp` |
| WebP | `.webp` | Animated | `webp-animated.webp` |
| APNG | `.apng` | First picture only, as a still | `apng-first-picture.apng` |
| TIFF | `.tif` `.tiff` | Uncompressed, LZW, ZIP and PackBits | `tiff-uncompressed.tif`, `tiff-lzw.tif`, `tiff-lzw-predictor.tif`, `tiff-zip.tif`, `tiff-packbits.tif` |
| TIFF | `.tif` `.tiff` | Tiles, 8-bit colour | `tiff-tiles.tif` |
| TIFF | `.tif` `.tiff` | Grey: 8 and 16 bits | `tiff-grey-8.tif`, `tiff-grey-16-little-endian.tif`, `tiff-grey-16-big-endian.tif` |
| TIFF | `.tif` `.tiff` | Colour: 16 bits | `tiff-colour-16-little-endian.tif`, `tiff-colour-16-big-endian.tif` |
| TIFF | `.tif` `.tiff` | Palette: 8 bits | `tiff-palette.tif` |
| TIFF | `.tif` `.tiff` | Black and white | `tiff-black-is-zero.tif`, `tiff-white-is-zero.tif` |
| TIFF | `.tif` `.tiff` | Alpha channel | `tiff-alpha.tif` |
| TIFF | `.tif` `.tiff` | Orientation | `tiff-turned.tif` |
| TIFF | `.tif` `.tiff` | CMYK: 8 bits, converted to sRGB by its ICC profile if it has one | `tiff-cmyk.tif`, `tiff-cmyk-icc.tif`, `tiff-cmyk-pages.tif` |
| TIFF | `.tif` `.tiff` | 8-bit colour, each colour in a plane of its own | `tiff-planes-8.tif` |
| TIFF | `.tif` `.tiff` | Several pages | `tiff-pages.tiff` |
| TGA | `.tga` | Uncompressed colour: 16, 24 and 32 bits, version 2 | `FormatTests::testTgaPictures` |
| ICO | `.ico` | Palette of 1, 4 and 8 bits, colour of 24 and 32 bits, PNG | `FormatTests::testIconPictures` |
| ICO | `.ico` | Several pictures: the largest one | `FormatTests::testIconShowsLargestPicture` |
| RAW | `.dng` `.cr2` `.cr3` `.nef` `.nrw` `.arw` `.sr2` `.raf` `.orf` `.rw2` `.pef` `.iiq` | Largest embedded JPEG preview | `raw-preview.dng`, `raw-preview.cr2`, `raw-preview.cr3`, `raw-preview.nef`, `raw-preview.nrw`, `raw-preview.arw`, `raw-preview.sr2`, `raw-preview.raf`, `raw-preview.orf`, `raw-preview.rw2`, `raw-preview.pef`, `raw-preview.iiq`, `raw-one-linked-directory.nef`, `raw-odd-position.raf` |
| RAW | `.dng` `.cr2` `.cr3` `.nef` `.nrw` `.arw` `.sr2` `.raf` `.orf` `.rw2` `.pef` `.iiq` | EXIF orientation of the preview | `raw-preview-turned.arw` |

### Known gaps

These files have a fixture too, and the test expects them to fail until the gap is closed.

| Format | Variant | What happens | Fixture |
| --- | --- | --- | --- |
| APNG | Animated | Only the first picture is shown | `apng-animated.apng` |
| TIFF | CMYK or 16-bit colour, each colour in a plane of its own | Does not open | `tiff-planes-16.tif`, `tiff-planes-cmyk.tif` |
| TIFF | Uncompressed 8-bit colour tiles whose size is not a multiple of 1,024 bytes | Does not open on Windows | `tiff-tiles-of-768-bytes.tif` |

More about these formats:

- **All fixtures are generated.** No real camera files are tested, so no camera model is named here. Files from any camera model may work if they hold a JPEG preview that Glancelot can find. When real files have been tested, this page will name their camera models, and others may still work (FMT-06).
- **CMYK without a profile:** the colours are those of ideal inks on white paper, so print colours look brighter than on paper. The profile of a TIFF file is used if it has just the four inks. JPEG files with the marker of Adobe's programs hold ink upside down, others as it is.
- **Known limits that stay for now:** animated APNG, and on Windows the TIFF tiles in the table above.
- **RAW:** Glancelot shows an embedded JPEG preview, not the developed RAW data (`src/app/raw_preview.cpp`). A file without a preview gives an error (`FormatTests::testRawAbsentPreview`).
- **TIFF:** read by Qt's plugin, built with libtiff 4.7.2 (`cmake/TiffPlugin.cmake`). JPEG-compressed TIFF is not supported. Pages have no invented timing (`AnimationTests::testMultipageTiffNavigation`).
- **TGA:** the file needs the version 2 footer. RLE, grey, colour-mapped, right-to-left, interleaved and premultiplied files, and files with an image ID, are refused (`FormatTests::testTgaRefused`).
- **Playback:** speed from 0.1x to 4x, loop and frame stepping (`tests/animation_tests.cpp`).
- **ICO:** the viewer, the thumbnail and the information panel all use the largest picture in the file. If that picture is damaged, or one of the pictures doesn't say how large it is, the file doesn't open (`FormatTests::testDamagedIcon`, `FormatTests::testCutShortIcon`). A PNG picture with a damaged header doesn't matter if the file lists it as smaller than the largest whole one (`FormatTests::testIconWithDamagedSmallerPicture`). A picture is never turned by EXIF data. Not supported: a largest picture with 16 bits per pixel, more than 1,024 pictures, and a picture that takes more than 16 MB in the file.
- **WBMP and CUR** (`.wbmp`, `.cur`) are not supported: they do not appear in folders, the grid or the filmstrip.
- **HEIC, AVIF, JPEG XL, QOI, EXR, PSD, archives and video** are not implemented (FMT-04, FMT-05 and later rows in REQUIREMENTS.md).

Known format limits:

- **Large images:** an image is shown in full detail up to 256 MiB of pixels (67 megapixels). A larger JPEG photo is shown scaled to the window, and the status says so: up to 268 megapixels, or 134 if it is progressive or has its colours in separate scans. Other formats over 67 megapixels, and images with a side over 32,768 pixels, are refused with a message (`tests/decode_tier_tests.cpp`).
- **Damaged files:** a file that starts like a JPEG, PNG, GIF, WebP, TIFF or BMP file but can't be read is reported as damaged. For other files Glancelot can't always tell a damaged file from one that isn't a photo. The message then says that the file may be damaged or may have the wrong extension (`workerReason` in `src/app/viewer_controller.cpp`).
- **Animations and multipage TIFF files:** the decoder process reads them, one picture at a time. The viewer keeps the pictures around the shown one, 64 to 256 MB depending on the memory of the PC, and up to 512 MB if a whole animation fits in it (`tests/animation_stream_tests.cpp`).

## Viewing

| Feature | Windows | Docker | Evidence |
| --- | --- | --- | --- |
| Fit modes (shrink-only, fit, fill, width, height), pan, cursor-anchored zoom, rotate view, background cycle | Yes | Yes | `tests/canvas_tests.cpp` (CTest `viewport`); CANVAS-UI (state `integration`, physical qualification open) |
| Actual size (one image pixel per physical display pixel) and hold-to-loupe | Formula tested | Not meaningful (fixed virtual desktop scaled by noVNC) | `tests/canvas_tests.cpp` (CTest `viewport`). Physical 1:1 at fractional DPI is **unverified**. |
| Metadata inspector (EXIF, IPTC, XMP; key **I**) | Yes | Yes | `docs/verification/META-HUD-01.md` |
| Folder grid, filmstrip, lazy folder tree, path bar, favorites, back/forward history, filter (**Ctrl+F**) | Yes | Yes | `docs/verification/FILE-GRID-01.md`, `TREE-01.md`, `PATH-BAR-01.md`, `FAVORITES-01.md`, `FOLDER-HISTORY-01.md`, `FILTER-01.md` |
| File order: name, date taken, modified, size, dimensions, seeded shuffle; folder order independent of file order | Yes | Yes | SORT-01; `tests/navigation_tests.cpp`. Date taken and dimensions (NAV-06, chosen in Settings) come from the first 64 KiB of a JPEG, PNG, WebP, TIFF or TIFF-based RAW file, and dimensions also from GIF and BMP. Of a CR3, RAF, ORF or RW2 file only the date taken is read, so far tested with made-up files only (`tests/raw_dates_tests.cpp`). Other files, and files without the value, go last in name order. The first order shows after at most 4 s or 20,000 photos, with the rest last; the rest is read in the background and the order then changes once more. `tests/meta_roles_tests.cpp`, `tests/meta_roles_ui_tests.cpp` |
| Live folder updates and explicit refresh (**F5**) | Yes | Yes | `docs/verification/FS-WATCH-01.md` (FS-WATCH-01, state `done`) |
| Per-window resume of the last photo, by window opening order | Yes | Each window's last folder and photo are stored in the `glancelot-config` volume; resume after recreating the container is **unverified** | WINDOW-RESUME-01; `docs/verification/DOCKER-BROWSER.md` (its "not verified" list) |
| Remappable commands, command palette (**Ctrl+Shift+P**), shortcut cheat sheet (**F1**), scoped keyboard/mouse/wheel input, chords and holds | Yes | Yes; keyboard input through noVNC is unverified (DOCKER-BROWSER-01) | `docs/verification/INPUT-02.md`, `SHORTCUTS-HELP-01.md` |
| 80 built-in themes (40 families, light and dark) | Yes | Yes | `docs/verification/THEMES.md` |
| Colour | Photos are converted to 8-bit sRGB. A wide-gamut photo (Adobe RGB, Display P3, ProPhoto) is shown within sRGB, so its most saturated colours are reduced. A photo without a profile counts as sRGB. Animation frames and the pages of a multipage TIFF are converted in the same way. On Windows each photo is then shown in the colours of the monitor it is on, by the monitor's ICC profile: in the main window, a comparison, the reference window and a presentation. Where Windows converts the colours itself (HDR, automatic colour management), Glancelot doesn't do it again. Without a usable profile, and in a remote desktop session, photos are shown in sRGB, and **Settings → Capabilities** says so. Thumbnails, copied photos and exported photos stay in sRGB. The canvas is SDR. | Photos are converted to sRGB in the same way. The monitor's profile isn't used, because the system doesn't give it to Glancelot; the capability page says so | `src/worker/srgb_pixels.hpp`, `src/render/monitor_colour.hpp`, `tests/output_colour_tests.cpp` with generated displays. Not checked on a real monitor. Release 1.0 stays in sRGB ([decision](decisions/2026-12-22-open-1.0-decisions.md)); COLOR-04 is open |

### Also delivered

These features came with the October 2026 stack. Their corrections are done and reviewed. The rows for high contrast (F053), localization (F054) and tabs (F015) were checked in the code on December 23, 2026. The other rows rest on that review (`docs/verification/STACK-CONFIRM-REVIEW-R5.md`) and the work queue.

| Feature | What exists | Limits |
| --- | --- | --- |
| Breadcrumbs and path completion (F002) | Path bar breadcrumbs, cancellable completion | — |
| Zoom presets, zoom lock, navigator (F037) | 50/200/400% presets, keep zoom across photos | — |
| Slideshow (F031) | Start/stop, faster/slower | The timer doesn't wait for an animation to finish (E5) |
| Reference window (F040) | Pin a photo in a separate window. Where the display system can't show a second window, Glancelot says so and pins nothing (`tests/capability_ui_tests.cpp`) | Wayland is **unverified** |
| What is supported here (F043) | **Settings → Capabilities** shows what this installation, this computer and the open folder support: photo formats, colours, display and source. What Glancelot can't tell is shown as Unknown (`docs/contracts/CAPABILITY.md`) | The bit depth of a photo isn't read yet. Whether a monitor shows the right colours needs a measurement |
| Focus mode and named layout presets (F049) | Hide bars and panels; cycle presets | — |
| Details view in the grid (F009) | Details or thumbnails toggle | — |
| Grid badges (F014) | File-type and failed-preview badges | Rating, dimension and quality badges not delivered |
| Shortcut recorder (F051) | Record chords, explain conflicts | Other keyboard layouts and input methods are not tested (E5-REQ) |
| Accessibility audit (F052) | Every interactive control has an accessible name in tests | No NVDA/Orca trial |
| High contrast and large targets (F053) | High contrast follows the desktop while the app runs: Windows contrast themes, GNOME's high-contrast setting or a HighContrast GTK theme. **Settings → Appearance → Palette → High contrast → Always on** keeps it on. 44 px targets (`src/app/system_contrast.hpp`, `ui/ThemePicker.qml`, `tests/high_contrast_ui_tests.cpp`) | Other Linux desktops are not detected; use Always on there. Real desktops are **unverified** ([runbook](E6-HIGH-CONTRAST-RUNBOOK.md)) |
| Localization and right-to-left (F054) | Pseudo-locale catalog, RTL mirroring | The app is in English only. Some strings, such as the delete dialog's and the grid's, can't be translated yet |
| Tabs (F015) | Tab strip with saved locations, restored with the window (`src/app/recovery_checkpoint.cpp`, `tests/tabs_recovery_tests.cpp`) | — |
| File-type filter chips (F042, chips only) | Type chips in the grid header | Rating, orientation and date chips not delivered |

## File operations

Viewing never writes to your photos. Every change below happens only on an explicit command, and each command is remappable:

- **Confirmed first:** delete, rename and new folder open a dialog (`ui/DeleteFlow.qml`, `ui/RenameFlow.qml`).
- **Asks only when there is something to decide:** paste runs at once if nothing stands in the way (`ui/TransferFlow.qml`). It asks first when:
  - a name is already taken in the folder; you choose Keep both or Skip. A copy pasted into its own folder doesn't ask and gets a numbered name;
  - a file has companions, such as a RAW original or an `.xmp` sidecar; you choose whether they go along;
  - a photo would share the ratings in an `.xmp` sidecar with one of the same name that is already there or comes from another folder; you choose whether they are the same photo;
  - an item can't be copied or moved, the folder is gone, or not everything could be checked;
  - files were cut before you opened the folder that is shown now. The question names the files and both folders.
- **Cut and copied files follow the system's clipboard:** as soon as anything else is copied, here or in another program, the mark on cut files goes and Paste no longer uses them. Paste works only in the window in which the files were cut or copied. Files that were cut aren't offered to other programs, and files copied in another program can't be pasted in Glancelot (`src/app/file_clipboard.cpp`, `tests/clipboard_ui_tests.cpp`).

| Operation | Default key | Windows | Native Linux | Docker | Evidence |
| --- | --- | --- | --- | --- | --- |
| Delete to Recycle Bin / Trash (selection, current photo, current folder) | **Delete**, **Ctrl+Delete**, **Ctrl+Shift+Delete** | Recycle Bin through the Windows shell; an item that would be deleted permanently is refused | freedesktop.org Trash (`QFile::moveToTrash`) | `/photos` is mounted read-only, so deletion is refused there (inferred, not observed) | `src/app/platform_trash.hpp`; `docs/verification/DELETE-01.md`, `DELETE-KEYS-01.md` |
| Rename file or folder; new folder | **F2**; **Ctrl+Shift+N** | Yes | Yes (tests run in Docker) | Read-only mount: not possible in `/photos` (inferred, not observed) | `docs/verification/RENAME-01.md` |
| Copy, cut, paste files in a background queue with pause, resume and cancel | **Ctrl+X**, **Ctrl+C**, **Ctrl+V** | Yes | Yes (tests run in Docker) | Only into a writable mount | On a name clash, Keep both gives the new file a numbered name and Skip leaves it out. The existing file is untouched either way; there is no Overwrite (`CopyMoveService::confirmTransfer` refuses it, `src/app/copy_move_service.cpp`). Cross-volume moves copy, check the size, then remove the source; the check compares sizes only, not content. `docs/verification/COPY-MOVE-01.md` |
| Copy file path, copy file, copy image to the clipboard | **Ctrl+Shift+C**, **Ctrl+C**, **Ctrl+Alt+C** | Yes | Yes | Inside the remote desktop only | `docs/verification/CLIPBOARD-OPS-01.md` |
| Reveal in file manager; open terminal here | **Ctrl+Alt+R**; **Ctrl+Alt+T** | Explorer; Windows Terminal or PowerShell | `xdg-open`; `$TERMINAL` or a known emulator | No file manager or terminal is installed in the image | `docs/verification/PLATFORM-OPS-01.md`, `PLATFORM-TEST-ENV-01.md` |

A photo's companions (the RAW or JPEG of a pair, and sidecars) can be copied, moved and deleted with it. Files are renamed one at a time, and the photo's own `.xmp` files get the new name with it: a RAW and JPEG pair renamed together is previewed and then refused (`ui/RenameFlow.qml`). Overwrite and renaming a pair together are planned for 1.1 ([decision](decisions/2026-12-22-overwrite-and-pair-rename-1.1.md)).

Not delivered yet: undo, batch rename, drag and drop of files between folders, and a record of unfinished operations that is checked after a crash (the journal exists in the code, but no operation uses it yet). On a read-write Docker mount, where the Trash ends up is **unverified**.

## Second display (monitor output)

| Feature | Windows | Docker | Evidence |
| --- | --- | --- | --- |
| Presentation window on another display: mirror, pin, compare (**F8** toggles it) | Yes | Not applicable (one virtual display) | MONITOR-OUTPUT-01, state `done`; `docs/verification/integration-2026-10-21/monitor/README.md` |
| Per-output fit, actual size, zoom, pan, linked comparison viewports and colour path | Yes, software-verified | Not applicable | Same; native shader proofs at DPR 1 and 2 |
| Display picker, identify, swap, move, disable, recover; detachable tree/grid/preview/metadata panes; workspace presets | Yes | Detaching panes in the remote desktop is **unverified** | MONITOR-CUSTOM-01, state `done`; `docs/handoff/MONITOR-CUSTOM-01-CODEX-HANDOFF.md` |

Physical accuracy of all of the above (real monitors, calibration, hotplug) is **unverified**. MONITOR-VERIFY-01 is still `ready`.

## Safe mode and recovery

| Feature | How to use it | Evidence |
| --- | --- | --- |
| Safe mode | `glancelot --safe-mode`: isolated temporary settings, and it requests a software rendering device. Your saved settings are left untouched. | `app/startup_intent.cpp`; `docs/verification/SAFE-MODE-01.md` |
| Reset damaged settings | `glancelot --reset-settings` sets damaged or incompatible settings aside and starts with defaults. | `app/startup_intent.cpp` |
| Settings backup, preview and restore | `--settings-backup <new-dir>`, `--settings-diff <package>`, `--settings-restore <package> --settings-preview <sf1 fingerprint>`, optionally limited by `--settings-scope` and `--settings-slot` | `app/startup_intent.cpp`; SAFE-MODE-01, state `done` |
| Atomic settings writes with a last-good copy | Automatic | SYS-03; `docs/verification/SAFE-MODE-01.md` |
| Crash recovery of each window's tabs, with their folders and photos | Automatic on next start. If that start opens a photo or a folder instead, a notice offers to bring the tabs back beside it. Until you close the window, the command "Restore tabs after an interruption" does the same. | SAFE-MODE-01 recovery engine; `src/app/restore_offer.hpp`; tests `restore_offer` and `restore_ui` |
| Marks (ratings, flags, labels) that couldn't be saved when the app had to close | Kept in the settings folder, up to 100,000. Marks that wait longer than a moment, as on a slow drive, are written there too. The next start offers to save them; the last mark of a photo wins, so a sidecar that was changed since keeps what it says. Where Glancelot can't tell, as when the photo itself was changed or another window has an unsaved mark, it writes nothing and keeps the mark. Until they are saved or discarded, the command "Marks that weren't saved" asks again. | `src/app/kept_marks.hpp`; tests `kept_marks` and `kept_marks_ui` |

Hardware power-loss and sanitizer runs for recovery are **unverified**.

## Docker browser desktop specifics

See [DOCKER.md](DOCKER.md) for setup.

- **Read-only photos.** Photos are mounted read-only at `/photos`, so delete, rename and moving files into that tree should be refused. This is inferred from the mount and the delete planner, not observed.
- **Settings.** Settings and each window's last folder and photo live in the `glancelot-config` volume. Resume after recreating the container is unverified.
- **One shared desktop.** All browser clients share one desktop and one viewer session. Browser file upload and drag-in are not implemented.
- **Fixed desktop size.** The remote desktop has a fixed size (`GLANCELOT_DESKTOP_SIZE`, 560x400 to 3840x2160) and renders with Mesa software OpenGL. Physical-pixel zoom, colour accuracy and refresh rate are not meaningful through this route.
- **WebP, TIFF and TGA.** The image includes Qt's `qtimageformats` module (EN-02); all three are tested in the Docker build. See [Image formats](#image-formats).
- **Authentication.** Only classic VNC password authentication is offered. It does not encrypt traffic. The desktop is reachable from the same machine only by default (Docker Engine 28.0.0 or later); access from a network needs a reverse proxy with its own sign-in ([why](DOCKER.md#access-from-a-network)).
- **Unverified container behaviour.** Not verified: pixel-level browser clicks, `docker compose` itself, resume after container recreation, Unraid, ARM and GPU acceleration (DOCKER-BROWSER-01 in the work queue; `docs/verification/DOCKER-BROWSER.md`).

## Unverified on physical hardware

None of the following has been measured on real hardware. Headless and software-rendered results are never relabelled as physical.

| Area | Status | Tracked by |
| --- | --- | --- |
| Mixed DPI and fractional scaling (125/150/175%) on real monitors; physical 1:1 pixel check | Unverified | VIEW-04, CANVAS-UI, MONITOR-VERIFY-01 |
| Photos in each monitor's own colours on real monitors, in every window | Windows: tested with generated displays only; unverified. Linux: not implemented | COLOR-01; packet F5B; MONITOR-VERIFY-01; [runbook](runbooks/monitor-colours.md) |
| Thumbnails in the monitor's colours | Not implemented: they stay in sRGB | For 1.1 |
| HDR output, wide-gamut output, more than 8 bits per colour | Not implemented: photos are converted to 8-bit sRGB | COLOR-02, COLOR-04 |
| High refresh rate (120/144 Hz) presentation and frame pacing | Unverified | PERF-RENDER; packet D3 |
| Native Linux on X11 and Wayland compositors, GPU acceleration, other distributions | Unverified; no Wayland plugin in the package | PLATFORM-01, MONITOR-VERIFY-01 |
| Monitor hotplug, suspend/resume, GPU loss | Unverified | MONITOR-VERIFY-01 |
| Screen readers (NVDA, Orca), real keyboard layouts and IME, trackpad gestures | Unverified | F052, IN-03; packet E5 (IME and layouts) |
| Clean-machine Windows install; HDD and SMB share performance | Unverified | PLATFORM-01; packet F6 |

Which planned items are in release 1.0 and which follow in 1.x is set by the [1.0 scope decision](decisions/2026-12-17-v1-scope.md) and the [decisions of December 22, 2026](decisions/2026-12-22-open-1.0-decisions.md).

## Not part of the viewer

No telemetry, cloud account, mandatory catalog, automatic updates or paid service. Process separation of the decoder is not a full OS sandbox.
