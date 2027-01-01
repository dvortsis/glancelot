# SHOWN-FILE-IDENTITY review, third round

- **Reviewed:** `2ac7e9c3224d6032b216ae557513788d94c88d8b` (PR 162, code `442b10917360491b583a52e708cb9e5310fad964`). Closely: `git diff a1511276 2ac7e9c3`. The rest of the packet (base `7bf51f3e1c87f1949477334fb7d0fccbc740f58a`) as far as needed
- **Earlier rounds:** `SHOWN-FILE-IDENTITY-REVIEW.md` on `claude/review-shown`, `SHOWN-FILE-IDENTITY-REVIEW-R2.md` on `claude/review-shown-r2`
- **Method:** by reading only. Nothing was built or run
- **Verdict:** CHANGES REQUIRED. One small point blocks

What was asked for: a command names the file that was shown. If the name belongs to another one by now, it's left out and named.

## The second round

B1 and B2 are fixed, and so are N1 to N8. N9 stays open until somebody tries it on real drives.

## Blocking

**B1. A tile counts as shown when only its name is in view** (`ui/PhotoGrid.qml:1064-1065`). `ticksShown` compares the whole cell (`y`, `height`) with the view. The preview takes the upper part of the cell, and the file name is below it. If a row is scrolled so that only its names are left at the top edge, the preview is out of view, but the cell still counts. The selected row then goes over to the new picture, though nobody has seen it. The rule of this round is that the tile has shown that picture.

- Needed: go by the picture. The simplest way is the middle of the cell, which always lies in the preview: `y + height / 2 > grid.contentY && y + height / 2 < grid.contentY + grid.height`. In a view less than half a cell high, the row then waits until it's scrolled into place, which is the safe side.
- Needed: a test row in `aSelectedTileAndItsNewPicture` that scrolls until only the name is in view and expects the row still to be refused, then scrolls back and expects it to be planned. It needs enough photos, or a low enough window, for the grid to scroll.

This fix is mechanical.

## Not blocking

- **N1. "Check it, then try again" doesn't always help.** A selected row without a picture, and each row in the list view, is refused until somebody selects it again. Opening the photo, Ctrl+A, and a range that is added with Ctrl+Shift don't count as that. Let the text say "select it again" for those rows.
- **N2. Folders with more than 100,000 entries.** A new listing doesn't replace the rows there. A row without a picture whose file was edited is refused until the folder is left and opened again.
- **N3. The name in a rejected row.** "b.cr2, b.xmp" stands above "It's another file by now", which is true only of the first one. Something like "b.cr2 (with b.xmp)" would be clearer.
- **N4. Joining other branches.** The handoff names only the comparison (PRs 156 and 157).
  - `claude/cloud-files` (PR 166) sets `kDecodeProtocolVersion` to 4 as well, for other changes to the messages. The one that lands second needs 5. Git reports a conflict in that file, but keeping "4" would look right.
  - That branch also changes what counts as a link. It does so in the listing, in `fs_revision.hpp` and in `file_operations.cpp` alike, so the three still agree. All three have to come along.
  - It conflicts in nine files, PRs 156 and 157 in three, and PR 134 in two (`CMakeLists.txt`, `src/worker/main.cpp`). PR 159 has no conflict in the text.

## Checked, no finding

- **Selected rows.** Played through: listed again, sorted, filtered, hidden and shown, a listing that fails, files that exchange their names, a folder that is renamed, select all, invert, a range, a row that goes and comes back. Apart from B1, a doubt ends in a refusal.
- **Cost.** Two lookups per row and listing, on the worker. The GUI thread handles only the rows that changed and the pictures of the epoch. While a folder is still arriving, asking for the files builds the table for the rows so far, at most 100,000.
- **New pictures.** A listing that disagrees with a picture asks for one more epoch at most, and that doesn't list the folder again, so there is no loop. Filmstrip, grid and thumbnail service change their epoch together and in the right order.
- **Times.** The listing and the later check use the same unit and the same source on Linux and Windows, also before 1970 and on FAT. An unchanged file compares as equal. A time that can't be expressed counts as unknown.
- **Numbers.** `matchSeen` and `renamedItem` read for each kind of drive. Number and creation time alone decide only where the numbers last.
- **Sidecars.** `b.xmp`, `b.cr2.xmp`, `b.c.jpg`, upper and lower case, several photos called b, and a photo that is rejected for another reason. In doubt the sidecar stays. One that is asked for by name goes. Renaming a whole set can't be confirmed yet, so nothing is missing there.
- **Compiling.** Read for GCC and MSVC. Nothing found.
- **Tests.** No fixed sleep and no deadline under 10 seconds. The window of the UI tests has a picture provider, so the tile really gets its picture. Each new test that was read can fail for the reason it names.
- **Files.** Nothing outside the grant that the handoff doesn't name. `pr_guard.py` against the packet's base: 0 errors.

## Unverified

- Nothing was compiled and no test was run.
- FAT, exFAT and network drives, and a sync program's folder on Windows, were only reasoned about.
- How long the table takes to build for a very large folder was not measured.
