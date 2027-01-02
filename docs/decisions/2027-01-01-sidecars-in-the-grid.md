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

- Select all doesn't select them any more. With "Only the selected files", Delete, Copy and Move leave them where they are, as they did for a photo that was selected by itself. The question says so and has the other choice beside it.

## Not chosen

- A switch of their own. It would be a second setting for the same question.
- Hiding only the files that have a photo. That needs the whole listing before the first tile can show, and a file that lost its photo would then be the one that stands out.
