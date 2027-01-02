# The files with ratings and edits are hidden items

Decided by the lead on January 1, 2027, for SIDECARS. It adds to docs/decisions/2026-12-31-hidden-files.md.

## Decision

- A file whose name ends in `.xmp`, in any case, counts as a hidden item in the grid: in the single view and in Both, in "N items", under "Files", in a filter and for Select all. A folder with such a name stays.
- "Show hidden files and folders" shows them, and its description says so. So a file that lost its photo can still be found and deleted.
- A folder with photos and these files says nothing about hidden items. A folder that has only these files says that it has only hidden ones, and where the switch is.
- They don't count towards the 100,000 items that the grid lists.
- Everything that takes care of them reads the folder itself, and stays as it is: Delete, Copy and Move with the files that belong to a photo, the marks, the watching of the folder and the recovery.

## Reasons

- Who rates 500 photos and opens the folder again saw 1,000 tiles, and half of them were blank.
- One rule in one place, `isSidecarName` in `src/core/hidden_items.hpp`, used where the grid takes in its listing. The name is all that it needs, so the drive isn't asked for more.

## Consequences

- Select all doesn't select them any more, and nobody else can. So Delete, Cut and Copy take the `.xmp` files of the selected photos along by default, or the ratings would be lost out of sight. "Delete rejected photos" did so already.
  - When only `.xmp` files belong to the photos, the question of a delete has "and the files that belong with them" chosen, and "Only the selected files" beside it. A move and a copy ask nothing, as for a photo without one.
  - When more belongs to them (the JPEG of a RAW file, a video), the first choice stays the default and takes the `.xmp` files along: "Only the selected files, with their ratings".
  - One that another file may need stays on a delete, and is copied on a move. A move that asked nothing says so afterwards.
  - With "Show hidden files" on, an `.xmp` file that is selected itself is taken as what it is, without its photo.
  - The words: docs/contracts/ASSET-GROUP.md.

## Not chosen

- A question before each move of a rated photo. It would be one more step for what nearly everybody wants.
- A switch of their own. It would be a second setting for the same question.
- Hiding only the files that have a photo. That needs the whole listing before the first tile can show, and a file that lost its photo would then be the one that stands out.
