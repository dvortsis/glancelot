# C1A handoff: the XMP sidecar engine

- **Branch:** `claude/c1a-xmp-engine`
- **PR:** [dvortsis/glancelot#66](https://github.com/dvortsis/glancelot/pull/66), draft
- **Exact base:** `76b9467a3c19808c45066c78517523d560ede75b`, `main`
- **Code tip:** `dffc886`. This handoff is the commit after it.
- **Session:** local, Windows 11, Qt 6.8.3, MSVC 2022

## What it is

`src/app/xmp_engine.{hpp,cpp}`, built as `glancelot_xmp` with Qt Core only. Bytes in, bytes out: it opens and writes no file, has no `QObject` and no global state, and takes a `std::stop_token`. Nothing uses it yet.

| Function | For |
|---|---|
| `read` | stars, flag and label, which of them the file has, whether it contradicts itself, and why it could not be edited |
| `rewrite` | the new document for one edit, with the marks before and after. `changed == false` means that there is nothing to write |
| `fingerprint`, `compare` | noticing a sidecar that changed since it was read |
| `sidecarsOf` | which sidecar files belong to a photo, or the name for a new one |

## The experiment, and the change to DEP-01

DEP-01 named `QXmlStreamReader` and `QXmlStreamWriter`. The experiment compared the writer with replacing only the bytes of the value, on one awkward packet (CRLF, single quotes, references, CDATA, comments, padding):

| | `QXmlStreamWriter` | Replacing bytes |
|---|---|---|
| Same content after a rewrite without a change | **No:** `&#13;` in text became a line break | Yes, the identical file |
| Second rewrite identical to the first | **No** | Yes |
| Padding and line breaks around the root | **Lost** | Kept |
| Tokens that differ after changing the rating | not counted | 1 |

So the engine **replaces bytes and doesn't use `QXmlStreamWriter`**. Everything outside the changed values stays byte-identical, except that an xpacket's padding takes up the difference in size. `QXmlStreamReader` still decides what is well-formed and what each name means. The lead approved this; `docs/DEP-DECISIONS.md` has the amendment.

How a result is protected:

1. A small lexer finds the exact bytes of each tag and attribute. It walks beside the parser, and the document is refused if the two disagree on any tag.
2. Only properties directly in a top-level `rdf:Description` count, matched by namespace. A rating in the history or in a placed image is never touched.
3. The result is parsed again with every limit, must hold exactly the requested values, and must have the same digest of everything else. If not, `verification-failed` is returned and no bytes.

## Refusals

Each has its own reason (`refusalName`), returns no bytes and never changes the input.

- DEP-01's limits: 8 MiB, depth 64, 200,000 elements, 256 attributes for each element, 1 MiB for an attribute value or the text between two tags. Tested just below, at and just above.
- **One more limit:** namespaces in scope times names to look up, 2^26 for a document. Without it, a document within DEP-01's limits could still cause work that grows with the square of its size.
- DOCTYPE; any entity but XML's own five; processing instructions other than `xpacket` around the root.
- UTF-16, UTF-32 and any declaration that isn't UTF-8. DEP-01 asks for this, and none of the three applications is known to write them. Text that isn't valid UTF-8 has a separate reason.
- An edit of a value with qualifiers, child elements or comments; descriptions about different resources; two `rdf:RDF`. These files can still be read.

## What an edit writes

| Edit | Written |
|---|---|
| Stars 1 to 5, or 0 | `xmp:Rating` |
| Reject | `xmp:Rating="-1"`, `xmpDM:pick="-1"`, `xmpDM:good="false"`, and the stars, if any, in `glancelot:RatingBeforeReject` |
| Pick | `xmpDM:pick="1"`, `xmpDM:good="true"`; a rating of -1 becomes the kept stars, or 0 |
| No flag | `xmpDM:pick="0"` where one exists, `xmpDM:good` removed; a rating of -1 becomes the kept stars, or 0 |
| Label | `xmp:Label`, and `darktable:colorlabels` where that list has an entry |
| No label | `xmp:Label` removed, and darktable's list emptied |

A property that exists is changed where it is, in every place it occurs. A new one is added as an attribute, with the file's own prefix and white space. If there is no `rdf:Description`, one is added.

**The kept stars.** `RatingBeforeReject` is in the namespace `https://github.com/dvortsis/glancelot/xmp/1.0/`, which is a name only and is never opened. It counts only while the rating is -1, must be 1 to 5, is never written without stars, and is removed by the first write that finds it out of date. If another program dropped it, unmarking gives 0 stars.

## Compatibility

"Published" means the named page says so. "Unverified" means a forum post, a bug report or a guess. **Nothing here was tested with the applications.** That needs the user's files.

| Application | Item | What it does | Source |
|---|---|---|---|
| XMP standard | `xmp:Rating` | -1 rejected, 0 unrated, 1 to 5 | Published: Adobe's XMP Basic page |
| XMP standard | `xmp:Label` | Any text, chosen by the user | Published: same page |
| ExifTool | `xmpDM:Pick`, `xmpDM:Good` | An integer and a boolean, without a meaning | Published: ExifTool's tag names |
| Lightroom Classic | Pick and reject | From 13.2: `pick` 1, 0, -1, with `good` true, absent, false | Unverified: ExifTool forum, March 2024 |
| Lightroom Classic | Rating -1 | Not taken as a rejection, so `pick` is written too | Unverified: FastRawViewer's forum |
| Lightroom Classic | Default label names | Red, Yellow, Green, Blue, Purple; other languages use their own words | Names unverified; a forum post shows German ones |
| Lightroom Classic | JPEG, TIFF, PSD, DNG | Metadata goes inside the file; sidecars are for proprietary RAW files. **A sidecar beside these formats may be ignored.** Users report that it does read one beside a DNG | First half published: Adobe help. The rest is unverified |
| Capture One | `xmp:Rating` | Read and written | Unverified: its forum |
| Capture One | `xmp:Label` | Red, Orange, Yellow, Green, Blue, Pink, Purple, as an element | Element form: KDE bug 405472. Names: its forum. Whether it reads them back is disputed |
| Capture One | Pick or reject | No such mark. Rating -1 is an open feature request | Unverified: its forum |
| Capture One | `photoshop:Urgency` | Also written for a color. Users report different numbers, so the engine **leaves it alone**; Capture One may show the old color | Unverified |
| Capture One | Sidecars by format | Sidecars can be updated, embedded metadata can't. Whether it reads one beside a JPEG, TIFF or DNG is unknown | Unverified: search summary of a support page that couldn't be opened |
| darktable | Rating | -1 is reject and replaces the stars, as here | Published: its source (`image.c`) |
| darktable | `darktable:colorlabels` | A list of numbers: 0 red, 1 yellow, 2 green, 3 blue, 4 purple. No orange or pink | Published: its source (`exif.cc`) |
| darktable | `xmp:Label` | Read before its own list, unless it is empty. Not written in the parts of the source that were read | Published: its source, read in part |
| darktable | `xmpDM:pick` | Not seen in its source, so a pick doesn't show there | Unverified: read in part |
| Lightroom Classic | Properties it doesn't know | Nothing found that says whether it keeps them | Unverified |
| Capture One | Properties it doesn't know | Nothing found. Its forum warns that Media Pro, from the same company, overwrote whole sidecars | Unverified |
| darktable | Properties it doesn't know | Reads the existing `IMG.CR2.xmp` before writing and keeps what it doesn't manage, except when it is told to force the write | Published: its source, read in part |
| darktable | Names | Reads `IMG.xmp`, but writes only `IMG.CR2.xmp` | Published: user manual 5.8 |

## Naming

`sidecarsOf` works on a `GroupingSnapshot` (ASSET-GROUP) and never guesses:

- Existing files are returned together, `IMG.CR2.xmp` before `IMG.xmp`. An edit belongs in each of them, or two applications show different ratings.
- A new sidecar is `IMG.xmp`, as Lightroom and Capture One name it. It is `IMG.NEF.xmp` if another photo may own the plain name.
- An `IMG.xmp` that may describe two photos is not used, and `ambiguous` says so.
- A TIFF, PNG or other file that doesn't own the plain name gets `IMG.tif.xmp`.
- `incomplete` means that the listing was cut off. C1B then has to look for both names itself.

## For C1B

- Create a new sidecar so that it fails if one appeared in the meantime. Compare fingerprints just before the replace.
- `changed == false` needs no journal entry.
- `Marks::starsBeforeReject` has the stars of a rejected photo, for the UI.
- `glancelot_xmp` can be linked to the decoder alone, which helps the "no XMP parse in the viewer" test.

## What `metadata_parser.cpp` could reuse later

`screen()` (limits and refusals before the parser), the namespace count that follows the scope instead of the whole document, and reading ratings and labels for the information pane.

## Decisions taken

- **Bytes instead of the writer**, above. Alternative: `QXmlStreamWriter`.
- **UTF-16 is refused, not converted.** The brief lists it as a case, DEP-01 rejects it. Converting would rewrite every byte.
- **`xmpDM:good` alone is no flag.** Video programs use it for good takes, and `false` would show every clip as rejected.
- **Label names match exactly.** `red` is custom text, because it is not the name an application writes.
- **`xmp:Label` wins over darktable's list**, as in darktable, and `conflicting` is set. If someone changes a color in darktable after Glancelot wrote one, the old one can still show here.
- **Stars on a photo rejected with -1 end the rejection**, as in darktable. A Lightroom rejection with stars keeps both.
- **A label edit also removes an out-of-date `RatingBeforeReject`**, because it is a write.
- **Padding:** the packet keeps its size while there are spaces to use. Without any, the file grows; a sidecar may.
- **`x:xmpmeta` without an `rdf:RDF` is refused** as `not-xmp`. Nothing says what such a file is.
- **0 stars is written as 0**, so that it also overrides a rating inside the photo.

## Open questions for the lead

1. The fuzz lines below need your grant.

## Verification

Targeted run on Windows, on `3e99aa1`. The code tip after it changes one comment:

```
$ ctest --test-dir build-claude-c1a-xmp-engine -R '^xmp_engine$'
100% tests passed out of 1
$ xmp_engine-results.txt
Totals: 160 passed, 0 failed, 0 skipped, 0 blacklisted, 2481ms
```

No other test was run here. The library is linked to nothing that ships, so no baseline failure applies. The hosted jobs had not finished when this was written.

**Fail-before.** The engine is new, so no test can run against the base. Instead, 53 protections were broken one at a time, with the tests run after each. In the first round six survived. Four needed a test, which they now have. The cancel check existed three times, and one was removed. The DOCTYPE check is doubled on purpose. The five others were run again, and the table has the final result.

| Broken | Tests that fail | Note |
|---|---|---|
| size cap | 2 |  |
| size cap off by one | 2 |  |
| depth off by one | 1 |  |
| element cap | 1 |  |
| attribute cap | 2 |  |
| attribute value cap | 1 |  |
| text run counted per part | 1 |  |
| namespace budget | 1 |  |
| DOCTYPE screen reason | 2 |  |
| entity in text | 1 |  |
| entity in attribute | 1 |  |
| processing instruction inside root | 1 |  |
| processing instruction name | 1 |  |
| declared encoding | 2 |  |
| UTF-16 without mark | 1 |  |
| invalid UTF-8 | 1 |  |
| control characters | 1 |  |
| parser errors | 7 |  |
| cancel, both checks | 1 |  |
| nested values are not ours | 1 |  |
| namespace checked | 2 |  |
| qualifier refused | 1 |  |
| comment refused | 2 |  |
| simple check in rewrite | 6 |  |
| several subjects | 1 |  |
| second RDF | 1 |  |
| every occurrence edited | 8 |  |
| escaping | 1 |  |
| single quote escaping | 1 |  |
| taken prefix | 1 |  |
| default namespace is no prefix | 1 |  |
| darktable list follows | 3 |  |
| result size and caps | 2 |  |
| hash decides | 1 |  |
| ambiguous sidecar | 3 |  |
| TIFF never takes the RAW's name | 1 |  |
| quadratic entity search | 1 |  |
| stars kept on reject | 3 |  |
| kept stars restored | 1 |  |
| kept stars count only at -1 | 4 |  |
| kept stars validated | 2 |  |
| kept stars removed | 12 |  |
| no kept stars when there were none | 1 |  |
| a label edit leaves them | 1 |  |
| the file's own line endings | 1 |  |
| padding takes up the edit | 1 |  |
| padding needs a wrapper | 1 |  |
| an edit past the limits, new description | 2 |  |
| DOCTYPE let through by the first check | 0 | survives: the parser refuses it too |
| SPLICE BUG: value one byte short, check on | 32 |  |
| SPLICE BUG: value one byte short, check off | 32 |  |
| SPLICE BUG: eats the next attribute, check on | 17 |  |
| SPLICE BUG: eats the next attribute, check off | 17 | only one of the two comparisons was off, and the other still caught it |

"SPLICE BUG" plants an error in the editor. With the final comparison on, the engine answers `verification-failed` and returns nothing. With it off, the first bug returned a damaged value.

**Fuzzing** on Windows, clang with address and undefined-behaviour checks, 56 seconds from the samples: 28,823 runs, no finding. The target also stops when an edit breaks a promise: a second rewrite changes something, the marks differ from the request, or the stars don't come back after a rejection.

**Speed**, measured once while other builds were running, so these are upper bounds:

| Document | Read | Rewrite, with its check |
|---|---|---|
| Lightroom sample, 1 KB | 0.34 ms | 0.59 ms |
| 5.2 MB, 199,001 elements | 1.2 s | 2.2 s |

**Cancelling** is checked every 256 tokens. The test covers a stop before the start, not one in the middle.

**Failure cases covered:** every refusal, limits at, below and above, a cancelled read and rewrite, no room for another attribute or for more bytes. The input's bytes are compared after each.

## Unverified

- Every application, as the table says.
- Fuzzing on Linux and the proposed CI lines on a runner. Only the step's shell script was run here, with stand-in programs.
- Whether Lightroom and Capture One keep `RatingBeforeReject`. If one drops it, the stars of a rejected photo are lost at its next save.
- Memory was not measured. It is bounded by the file limit.

## Files changed (grant check)

```
$ git diff --name-only 76b9467..HEAD
CMakeLists.txt
cmake/XmpTests.cmake
docs/DEP-DECISIONS.md
docs/handoff/C1A-HANDOFF.md
src/app/xmp_engine.cpp
src/app/xmp_engine.hpp
tests/fuzz/corpus/xmp/.gitattributes
tests/fuzz/corpus/xmp/README.md
tests/fuzz/corpus/xmp/awkward-packet-handwritten.xmp
tests/fuzz/corpus/xmp/capture-one-elements-handwritten.xmp
tests/fuzz/corpus/xmp/darktable-list-handwritten.xmp
tests/fuzz/corpus/xmp/lightroom-attributes-handwritten.xmp
tests/fuzz/xmp_fuzz.cpp
tests/xmp_engine_tests.cpp
```

All granted; `docs/DEP-DECISIONS.md` by the lead's message for the amendment. `tests/fuzz/corpus/xmp/` holds the samples for both the tests and the fuzzer, with a `.gitattributes` that keeps their line endings.

## Proposed diff (lead-owned files)

`cmake/SafetyTests.cmake` and the `fuzz-smoke` job. The job's Fuzz step was run here in a shell with stand-in programs: both pass, either one fails, and a manual run.

```diff
diff --git a/.github/workflows/build.yml b/.github/workflows/build.yml
index 324e79b..1b4f42a 100644
--- a/.github/workflows/build.yml
+++ b/.github/workflows/build.yml
@@ -44,6 +44,7 @@ jobs:
             # The checkout is GitHub's merge commit, so its first parent is the base.
             changed="$(git diff --name-only --no-renames HEAD^1 HEAD -- 'src/app/metadata_*' \
               'include/glancelot/metadata_*' include/glancelot/io_scheduler.hpp src/app/shared_file_read.hpp src/app/image_formats.hpp 'src/app/raw_preview.*' include/glancelot/raw_preview.hpp \
+              'src/app/xmp_engine.*' include/glancelot/asset_group.hpp include/glancelot/file_operations.hpp \
               tests/fuzz CMakeLists.txt cmake/SafetyTests.cmake scripts/linux-bootstrap.sh .github/workflows/build.yml)"
             if [ -n "$changed" ]; then fuzz=true; fi
           fi
@@ -176,22 +177,23 @@ jobs:
         run: |
           scripts/linux-bootstrap.sh --qt-only
           sudo env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends clang-18 libclang-rt-18-dev
-      - name: Build the fuzz target
+      - name: Build the fuzz targets
         run: |
           cmake -S . -B build-fuzz -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_PREFIX_PATH="$HOME/Qt/6.8.3/gcc_64" \
             -DCMAKE_C_COMPILER=clang-18 -DCMAKE_CXX_COMPILER=clang++-18 -DGLANCELOT_FUZZ=ON -DBUILD_TESTING=OFF
-          cmake --build build-fuzz --target metadata_fuzz --parallel 4
+          cmake --build build-fuzz --target metadata_fuzz xmp_fuzz --parallel 4
       # Each committed input in its own process, so one failure doesn't hide the next. These inputs are public.
       - name: Replay the committed corpus
         run: |
           failed=0
-          for input in tests/fuzz/corpus/seeds/*.bin tests/fuzz/corpus/regressions/*.bin; do
-            if build-fuzz/metadata_fuzz -timeout=10 -rss_limit_mb=2048 -artifact_prefix="$RUNNER_TEMP/" "$input" \
+          for input in tests/fuzz/corpus/seeds/*.bin tests/fuzz/corpus/regressions/*.bin tests/fuzz/corpus/xmp/*.xmp; do
+            case "$input" in *.xmp) target=xmp_fuzz;; *) target=metadata_fuzz;; esac
+            if "build-fuzz/$target" -timeout=10 -rss_limit_mb=2048 -artifact_prefix="$RUNNER_TEMP/" "$input" \
                 > "$RUNNER_TEMP/replay.log" 2>&1; then
               echo "ok    $input"
             else
               failed=1
-              echo "::error file=$input::the metadata parser fails on this committed input"
+              echo "::error file=$input::$target fails on this committed input"
               grep -m 1 -E 'runtime error:|ERROR: ' "$RUNNER_TEMP/replay.log" || true
             fi
           done
@@ -205,6 +207,7 @@ jobs:
           if [ -z "$MINUTES" ]; then
             # A fixed seed and run count, so the same commit gives the same result; the time is only a safety cap.
             options=(-seed=1 -runs=2000000 -max_total_time=240 -max_len=4096 -timeout=25 -rss_limit_mb=2048)
+            xmp_options=(-seed=1 -runs=100000 -max_total_time=120 -max_len=8192 -timeout=25 -rss_limit_mb=2048)
           else
             if ! [[ $MINUTES =~ ^[0-9]{1,3}$ ]] || ((10#$MINUTES < 1 || 10#$MINUTES > 300)); then
               echo "::error::minutes must be a whole number from 1 to 300"; exit 1
@@ -212,15 +215,20 @@ jobs:
             # A new seed each time, so repeated long runs cover new ground.
             options=("-seed=$((GITHUB_RUN_ID % 4294967295 + 1))" "-max_total_time=$((10#$MINUTES * 60))"
                      -max_len=262144 -timeout=120 -rss_limit_mb=4096)
+            xmp_options=()
           fi
-          mkdir "$RUNNER_TEMP/work"
-          command=(build-fuzz/metadata_fuzz "${options[@]}" -reload=0 -print_final_stats=1)
-          corpus=(tests/fuzz/corpus/seeds tests/fuzz/corpus/regressions)
-          echo "${command[*]} <empty folder> ${corpus[*]}"
-          if "${command[@]}" -artifact_prefix="$RUNNER_TEMP/" "$RUNNER_TEMP/work" "${corpus[@]}" \
-              > "$RUNNER_TEMP/fuzz.log" 2>&1; then
-            grep -E '^(Done |stat::)' "$RUNNER_TEMP/fuzz.log"
-          else
+          fuzz() { # <target> <corpus folders> -- <options>
+            local target=$1; shift
+            local corpus=(); while [ "$1" != -- ]; do corpus+=("$1"); shift; done; shift
+            mkdir "$RUNNER_TEMP/work-$target"
+            local command=("build-fuzz/$target" "$@" -reload=0 -print_final_stats=1)
+            echo "${command[*]} <empty folder> ${corpus[*]}"
+            "${command[@]}" -artifact_prefix="$RUNNER_TEMP/" "$RUNNER_TEMP/work-$target" "${corpus[@]}" \
+              > "$RUNNER_TEMP/fuzz.log" 2>&1 && grep -E '^(Done |stat::)' "$RUNNER_TEMP/fuzz.log"
+          }
+          # The long manual run stays with the metadata parser, whose minutes the user asks for.
+          if ! fuzz metadata_fuzz tests/fuzz/corpus/seeds tests/fuzz/corpus/regressions -- "${options[@]}" ||
+              { [ "${#xmp_options[@]}" -gt 0 ] && ! fuzz xmp_fuzz tests/fuzz/corpus/xmp -- "${xmp_options[@]}"; }; then
             echo "::error::The fuzzer found a failing input. Details are withheld, because this log is public."
             echo "Reproduce it locally with the command above (tests/fuzz/corpus/README.md), and report it to the"
             echo "lead privately: no input, stack trace or description in a pull request, commit or issue."
diff --git a/cmake/SafetyTests.cmake b/cmake/SafetyTests.cmake
index a91b7d2..ea58488 100644
--- a/cmake/SafetyTests.cmake
+++ b/cmake/SafetyTests.cmake
@@ -60,4 +60,10 @@ if(GLANCELOT_FUZZ)
   set(glancelot_fuzz_flags -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
   target_compile_options(metadata_fuzz PRIVATE ${glancelot_fuzz_flags} -g -O1)
   target_link_options(metadata_fuzz PRIVATE ${glancelot_fuzz_flags})
+  # C1A: the XMP sidecar engine, compiled in for the same reason.
+  qt_add_executable(xmp_fuzz tests/fuzz/xmp_fuzz.cpp src/app/xmp_engine.cpp src/app/xmp_engine.hpp)
+  target_include_directories(xmp_fuzz PRIVATE include src/app)
+  target_link_libraries(xmp_fuzz PRIVATE Qt6::Core)
+  target_compile_options(xmp_fuzz PRIVATE ${glancelot_fuzz_flags} -g -O1)
+  target_link_options(xmp_fuzz PRIVATE ${glancelot_fuzz_flags})
 endif()
```
