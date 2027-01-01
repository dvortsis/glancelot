# One switch decides which hidden files Glancelot lists

Decided by the lead on December 31, 2026, for A7A (PR 144).

## Decision

- Settings, Browsing gets the switch "Show hidden files and folders". It is off at first. The queue row spoke of an existing control, but there was none.
- Hidden means a name that begins with a dot and, on Windows, also the hidden attribute.
- The switch counts everywhere: in the grid, the folder tree, the filmstrip, the number of photos, and for Next and Previous. Until now only the grid left hidden items out, so Next could go to a photo that the grid didn't show.
- Glancelot never lists its own working files, whatever the switch says. It knows them by the exact form of the name: `.~gb` or `.~gl`, eight hexadecimal digits and `.tmp`, or `.tmp_rename_` and hexadecimal digits. A file of the user's that merely looks alike is listed.

## Reasons

- Every view shows the same folder, so the same photos have to be in it.
- A working file is a step of a copy, a move or a rename, not a photo of the user's. The place for one that stays behind is the window for kept files, which comes with B2-SLIM-B.

## Consequences

- After the change, a folder can show fewer photos than before in the filmstrip and in the count. Turning the switch on brings them back.
- Once B2-SLIM-B is on `main`, the rule for the app's own names is kept in one place that both use.
- Overwrite is 1.1 and may leave files of its own. Look at this rule again then.

## Not chosen

- Showing the working files when the switch is on: only the app's own record of its changes may act on them.
