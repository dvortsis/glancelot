# Decisions of the lead while building, January 1 and 2, 2027

**Decided by:** the lead. They belong to packets that are being built, and add to [2027-01-01-lead-decisions.md](2027-01-01-lead-decisions.md). The numbers are those of their pull requests.

## Opening photos (DECODER-AHEAD, 185; ICO-FOLLOWUP, 169)

- The decoder that waits for the next photo has to earn its place, by numbers from the Windows machine. In the table of two photo sizes and two screen sizes, the smallest gain has to be 20 ms or more, and no pause of the window may grow by more than 4 ms. Otherwise it goes. The rule was set before the first number was there.
- A damaged PNG picture inside an icon is passed over if the icon lists it as smaller than the largest whole picture. One that could be the largest gives an error. A damaged small picture is no reason to refuse a good large one.

## Grid and menus (MENU-TARGET, 184)

- With nothing selected in the Both view, copying, showing in the folder and exporting go on taking the photo of the preview.

## Cut and paste (CLIPBOARD-FIX, 191)

- A cut asks before it is pasted once another folder has been opened since, as the user decided on [December 22, 2026](2026-12-22-open-1.0-decisions.md) (U-8). In the same visit, for example into a folder that is chosen in the tree, it moves at once. An earlier version of this note said "every time"; that was the lead's mistake.
- A paste in another Glancelot window says where to paste. Pasting across windows is 1.1.

## Long paths (FILE-SAFETY-02, 155 and 170)

- On Windows, a copy of a folder is refused as a whole when a path in it would reach 260 characters at the new place, as a move is. Explorer and many programs can't open, rename or delete such files. Nothing is changed, and the message names the reason.

## Tabs of before a crash, and layout presets (B9, 27; PRESETS-UNREADABLE, 196)

- No setting turns off the offer to bring back the tabs of before a crash.
- Presets that can't be read are put aside when the app starts. If the file for that can't be written, the start says nothing. The person is told when they save or import a preset.

## Order of building (BUILD-ONCE, 183; PARALLEL-TESTS, 140)

- BUILD-ONCE lands before PARALLEL-TESTS, although its row asked for the other order so that each gain could be measured by itself. Batch 25 is built on it.
