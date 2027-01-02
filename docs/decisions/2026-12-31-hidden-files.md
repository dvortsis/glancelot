# One switch decides which hidden files Glancelot lists

Decided by the lead on December 31, 2026, for A7A (PR 144). The rule for Glancelot's own files was changed on January 1, 2027, after the review.

## Decision

- Settings, Browsing gets the switch "Show hidden files and folders". It is off at first. The queue row spoke of an existing control, but there was none.
- Hidden means a name that begins with a dot and, on Windows, also the hidden attribute.
- The switch counts everywhere: in the grid, the folder tree, the filmstrip, the number of photos, and for Next and Previous. Until now only the grid left hidden items out, so Next could go to a photo that the grid didn't show.
- With the switch off, none of Glancelot's own working files shows, because their names begin with a dot. With the switch on, each one that can be a person's only copy is listed, counted, selected and deleted like any other hidden file:
  - `.~gb…tmp` holds an original while its replacement is written.
  - `.tmp_rename_…` is the file or folder itself, when a rename was interrupted.
  - `.~gl…tmp` is a copy being written. But when a move can't find the original again and the finished copy can't get its name, the copy stays under this name, and it may be the only one.
- Only the file that an export is writing never shows: `.glancelot_export_<number>_<number>.tmp`. It's a list that can be exported again. A file of the user's that merely looks alike is listed.
- The address bar follows the switch too: with it off, it doesn't complete the names of hidden folders. Typing the whole path still opens one.
- A folder that has only hidden items says so, and where the switch is.

## Reasons

- Every view shows the same folder, so the same photos have to be in it.
- No part of the app points to a working file without a record (docs/contracts/OPERATION-JOURNAL.md, "Backups the journal can't know"). If the grid left it out as well, a person could lose the only copy without knowing that it's there.

## Consequences

- After the change, a folder can show fewer photos than before in the filmstrip and in the count. Turning the switch on brings them back.
- With the switch on, a copy that is being written into the open folder can be seen for a moment.
- The listing no longer needs the journal's rule for names, so the two share nothing.
- Overwrite is 1.1 and may leave files of its own. Look at this rule again then.

## Not chosen

- Leaving out all working files, whatever the switch says. That was the first decision. It would have hidden files that can be the only copy.
- Telling a finished `.~gl` copy from one being written by its read-only mark: setting the mark can fail, and then the only copy would be hidden.
