# Decisions of the lead while building, January 1, 2027

They belong to packets that are being built. The numbers are those of their pull requests.

## Comparing photos (C3, 156 and 157)

- The digit keys stay with the stars. Tab, the arrow keys and a click choose the photo.
- No command acts on another photo than the selected one.
- Next and Previous replace the selected photo.
- Until the packet C2A-C3-JOIN, the commands for marks do nothing in a comparison and say so.
- A held Esc counts as one step in every view.

## Stars, flags and labels (C1B, 131; JOURNAL-SPEED, 148; C2A, 134)

- Going on to the next photo after a mark is off until the person switches it on.
- The keys for marks work on photos, not in the folder tree or in the favorites.
- A mark for very many photos is written in portions. The record keeps the last 200 operations, so a very large selection can push out older ones that are finished. Undo is 1.1.
- Stars that couldn't be read stay unknown and are never written as 0.
- Whether the stars from before a rejection come back is decided by the part that writes the sidecar, because it reads the file at that moment.
- The earlier version of a sidecar is let go only if the app itself wrote every version since. In doubt, one more copy stays.
- Writing faster is a packet of its own, JOURNAL-SPEED, and lands before C2A.

## Copying and moving (FILE-SAFETY-02, 155)

- A link inside a copied folder is never followed. The result names it, as it does for a move.
- In 1.0, commands that change files go on refusing paths of 260 characters or more.

## Earlier versions of sidecars (KEPT-FILES-CLEAR, 154)

- "Move all to Recycle Bin" leaves a folder alone for which the drive has reported an error since the app was started.

## Hidden files (A7A, 144)

- Changed in the pull request itself, in [2026-12-31-hidden-files.md](2026-12-31-hidden-files.md).

## Photos that exist only online (CLOUD-FILES, 166)

- A photo is downloaded only when the person opens it or rests on it. Nothing is downloaded at the start.
- A slideshow may download its photos, and a comparison the ones that the person put into it.

## One window for photos from outside (B8A, 164 and 165)

- A photo from the file manager opens in the window that was used last. A setting opens a new window instead.
- Glancelot offers itself for file types only when the person asks for it, and only for that person's account.
- Up to 100 photos can be handed over at once. A notice counts those from other folders, so none is dropped silently. They don't open in tabs of their own.

## Photo details and RAW files (D2, 158; RAW-DATES, 149; META-01-FULL, 160 and 161)

- The status bar always says "RAW preview" when a RAW file is shown by the preview inside it.
- For the date of a RAW file, one read of 64 KiB is enough.
- Details inside HEIC, AVIF and JPEG XL files are 1.1 (HEIC-DETAILS).

## Memory and drawing (E1B, 153; VIEW-05-07, 141; D3, 163)

- For 1.0, the limit for an opened photo and the 256 MiB for all reads stay as they are. A limit that the person can set comes later.
- Looking ahead gets a thread of its own, and a read of details that hangs is given up after a while.
- A photo that is shown smaller than it is gets averaged over the area of each pixel, up to 7 to 1. This is provisional until it has been seen on Windows and on a real graphics card.
- When the graphics card was lost and comes back, the whole photo may take the place of its smaller version, if it fits.
- How long an upload to the graphics card may take is decided after the first measurement on real hardware. Until then only the number of uploads is checked.
