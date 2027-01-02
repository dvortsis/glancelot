# Scope of 1.0 and rules for the build, December 25, 2026

## Four features move to 1.1

Decided by the user, to reach 1.0 sooner:

- External tools: opening photos in other programs from nine slots (B8B, META-10).
- Folder tabs that stay in place under the pointer in a wide window (TAB-STRIP-REST).
- Better search in the settings, and a clearer reason when a shortcut is refused (SETTINGS-SEARCH-FEEDBACK).
- Opening photos that are too large for the memory at a smaller size (LARGE-PHOTO-MEMORY).

F7 no longer waits for B8B and SETTINGS-SEARCH-FEEDBACK. Everything else in the plan for 1.0 stays.

## How the work is ordered

Decided by the lead:

1. Free slots go first to the two chains that decide the date of 1.0: A2, then RATING-BADGE; and B2-SLIM-B, then C1B, then C2. Other work fills the slots that are left.
2. A new finding joins 1.0 only if it can lose or change data, crash the app, is a security matter or affects everyday use. Everything else is 1.1.
3. A full gate starts with three or four packets, or with one that belongs to those chains.
4. Before a review, the author runs every test program that touches the changed files and builds the branch on Linux with the same tests, both on the project's test machines.

## The About page

Asked for by the user, who approved its look on December 25:

- It is part of the settings and stays quiet: version and build details that can be copied, license, notices, source code, reporting a problem, and a button "Support on Ko-fi".
- A link opens in the default browser, and only on a click.

Added by the lead: no web page inside the app, because that needs a large extra component and would go online by itself. The app never asks for support in a popup, a badge or a reminder.

## Product decisions of the lead

**Animations (ANIMATION-STREAM)**

- An animation that fits into 512 MB as a whole stays in memory on a PC with 16 GB or more. Longer ones keep at most 256 MB of pictures. The limits are for each window.
- An animation that can't be seen pauses.

**Photo details (A2)**

- A second reader working at the same time is 1.1. So far it was only measured on an SSD.
- Stopping the reading of all details early comes with A4, in 1.1.

**Ratings in the grid (RATING-BADGE)**

- A rating is a filled star with its number. A rejected photo has a crossed flag.
- The badge stays at the top right, also where the file type has to give way.
- One to two milliseconds more per frame are accepted when every photo in sight is rated.

**File changes that survive a crash (B2-SLIM)**

- Measured with many tiny files, copying takes 22 percent longer without the record and 56 percent longer with it, about 0.8 ms per file. Moving them to another drive takes 69 percent longer; this was measured with a stand-in on one drive, not between two real ones. This is accepted and replaces the limits of about 20 and 30 percent in [2026-12-25-lead-build-decisions.md](2026-12-25-lead-build-decisions.md).
- A file that was kept, a damaged record or an unclear result is announced until the user has seen it.
- Discard is refused while a drive that the record names is away. "Don't show again" is offered instead.
- "This drive is gone for good" is 1.1 (JOURNAL-LOST-DRIVE).
- Overwrite, also 1.1, is offered only once the record covers it.

**Dialogs (DIALOG-FRAME)**

- A click that is ignored because it came too early doesn't start the waiting time again.
