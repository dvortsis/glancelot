# COPY-DURABLE review, rounds 9 and 10

**Verdict: APPROVED, by reading only.** I found nothing that blocks. One finding was sent to the lead; it doesn't block. The six findings below are low.

This code was written without a compiler. The approval holds for a head that then compiles and passes its tests on Linux and on Windows. A compile fix that changes no behaviour needs only a confirmation.

| | |
| --- | --- |
| PR, branch | 126, `claude/copy-durable` |
| Reviewed | `git diff c6f6aabdfe52439dd23c1cb00d168d3c943fdee3 82164c66e3f9268c7fdeef56bb83e5ba2195f7ef` (18 files) |
| Earlier rounds | `COPY-DURABLE-REVIEW.md`, `-R2.md` to `-R6.md`; not repeated here |
| Reviewer | Fresh context, implemented nothing here, reviewed no earlier round |
| Built, run or measured by me | **Nothing** |
| Skill `application-interface-design` | Read before the assessment of the notices and texts |

## The points of the last review

| Point | State | Where |
| --- | --- | --- |
| 1, another drive at the same place | Closed. The path counts only with the drive that was there. If a drive can't be read, the path alone decides, which is the careful side | `src/app/copy_move_service.cpp:428`, `:459` |
| 2, a full disk | Closed as decided: it stays remembered, and the texts say to free some space and to restart | `ui/TransferFlow.qml:43`, `:192`, `:206`; `ui/RenameFlow.qml:203` |
| 3, a quick Tab in the address field | Left as it is, by decision of the lead | |
| 4, the words for a second name that can't be removed | Closed for a file that already had both names. See finding 1 for the other way there | `src/app/operation_journal_reconcile.cpp:419` |
| 5, Windows and the failed flush of a copied file | Closed, for a new copy, a rename of a closed copy and a replace | `src/app/copy_move_service.cpp:971`, `:979`, `:990`, `:1066` |
| 6, a third notice | Closed. They are shown one after the other, the oldest first | `ui/DeleteFlow.qml:149` |
| A code of its own for PR 125 | Closed. `Code::Unconfirmed` is at the end of the list, and only "Put back" answers it | `include/glancelot/operation_journal.hpp:104` |

The other points of this round were checked as well. Their results went to the lead.

## New faults that I looked for

| Question | By reading |
| --- | --- |
| A lock or a flush on the GUI thread | None. The new lookups run where the flush runs |
| Two that wait for each other | None. A folder is never remembered from inside a question about a folder |
| An extra system call for each file | None in ordinary copies. The number of the volume comes from a call that was there before, and the new lookups are left out until a drive has reported an error |
| A notice that can't be closed, or comes back | None. The same text waits only once. Closing goes on to the next one, and the keyboard stays on the button |
| Texts | True, apart from finding 1. All new and changed ones are in `translations/glancelot_en_XA.ts`, and the replaced ones are gone |
| Compile errors, also in the Windows branches | None found. Types, includes, order of declarations and the `#if` pairs fit. One test body is compiled by MSVC for the first time |

## Findings, none blocking

### 1. Low: "could not be put back" for a file that has its name

`src/app/operation_journal_reconcile.cpp:436`

**Scenario:** recovery gives an original its own name beside the other one, and then the other one can't be removed. The report says that the file couldn't be put back and is kept under the other name. It has its own name again. The next start removes the other one, so only the words are wrong. "Put back" already handles this case. **Fix:** ask there as well whether both are one file, and use the words from line 419. The new test starts with both names, so it doesn't cover this.

### 2. Low: the contract leaves out a third exception

`docs/contracts/OPERATION-JOURNAL.md:109`

It names two cases in which an original moves in one step. There is a third: where a file can't have two names, also outside of Windows, and for a folder, when the first error comes with that very move. **Fix:** say "on Windows or without second names" in the first exception too.

### 3. Low: many notices to close

`ui/DeleteFlow.qml:149`

A text that contains a name is never the same as another one. A person who creates ten folders in a place with an error closes ten notices, and hears each of them. **Fix, if wanted:** one notice for all of them.

### 4. Low: the notice about copies keeps its first reason

`src/app/copy_move_service.cpp:2053`

It is sent once, with the first copy that it is about. If that one couldn't be checked for a harmless reason and the drive reports an error later in the same transfer, the notice doesn't say to restart. The item with the error is still listed. **Fix, if wanted:** send it once more when the reason changes.

### 5. Low: a held Space key isn't covered

`ui/DeleteFlow.qml:549`

Return, Enter and Escape close one notice for each press. Space goes through Qt's own button code, and neither the change nor the test looks at it. I couldn't tell by reading whether it closes several on a system that sends a release with each repeat. **Fix:** a row for Space in `escapeClosesTheNoticeOnly`.

### 6. Low: the handoff

- The placeholder `ROUND9` and the claim about runs of round 10 are known; the author corrects them.
- The list "To run for rounds 2 to 9" also has the rows of round 10.
- The grant check says "No shared header", and one sentence later names the change in `include/glancelot/operation_journal.hpp`. The change itself was asked for by the lead.

## Tests

- **Each new assertion can fail,** by reading. The rows for rounds 9 and 10 in the handoff name fitting tests. None of them has been run.
- **No fixed sleeps.** All new waits have a condition and a deadline of 10 s or more.
- **Folders.** The tests write, move and delete only in temporary folders that they made. Those that take rights away from a folder give them back.
- **Nothing is left for the next test.** Removing the test hook also forgets the remembered folders.
- **Missing:** the case of finding 1, and Space.

## Grants

All 18 files belong to the packet or were granted before. The shared header has one new value and two comments, asked for by the lead. The change in the queue is the packet's own row. The root `CMakeLists.txt` is unchanged and still needs the lead's include line for `cmake/LastingNoticeTests.cmake`.

## Not verified

- **Everything by a run.** I read no log of this head.
- **The run with one fix taken away at a time,** for rounds 2 to 10.
- **Everything on Windows.** Nothing since round 1 has been compiled with MSVC. New rows that only Windows can prove: `afterAnErrorNothingIsMovedThere` ("a move with an error for the file"), `anInPlaceWriteThatWasNotSavedKeepsWhatItHeld`, and `aSecondNameThatCannotBeRemovedIsNoOlderCopy`.
- **Real drives:** one that reports an error, one that is full, two sticks at the same place, FAT and exFAT, a network drive.
- **On a screen and with a screen reader:** the new texts, and several notices one after the other.

## Next round

Only what changes after this head. If that is a compile fix or the handoff, the same reviewer may confirm it.

## 0333e05b

**Confirmed, by reading only.** The approval above now holds for `0333e05b3be01e1cd70194113b992296c119cd35`, under the same condition: it has to compile and pass its tests on Linux and on Windows. Reviewed: `git diff 82164c66e3f9268c7fdeef56bb83e5ba2195f7ef 0333e05b3be01e1cd70194113b992296c119cd35` (13 files). I built and ran nothing. What went to the lead before was checked as well, and the result went to the lead.

| Finding | State | Where |
| --- | --- | --- |
| 1, "could not be put back" | Closed, with a test row for it | `src/app/operation_journal_reconcile.cpp`, `lookForHeld` |
| 2, a third exception | Closed | `docs/contracts/OPERATION-JOURNAL.md` |
| 3, many notices to close | Closed for new folders: they share one | `ui/DeleteFlow.qml`, `joinNotice`; `ui/RenameFlow.qml`, `foldersUnconfirmed` |
| 4, the first reason stays | Closed, in the notice and in the results | `src/app/copy_move_service.cpp`, `notice`; `ui/TransferFlow.qml`, `onItemFinished` |
| 5, a held Space key | Closed, with a test | `ui/DeleteFlow.qml` |
| 6, the handoff | Closed | |

**The shared notice, by reading**

- **The count stays right.** Each new folder adds one, also two of the same name in different places. After the notice is closed, the count starts anew.
- **Names are safe.** The text is shown as plain text, so markup in a name is only text. A name such as "100%1" isn't filled in again.
- **Closing** ends the whole group, by mouse or keyboard, and the next notice follows.
- **Screen reader.** Each new folder is spoken by itself. The shared text is spoken when it is its turn, and it is the name of the notice.

**One new finding, low: three very long names** (`ui/RenameFlow.qml`, `foldersUnconfirmed`). Names aren't shortened. By my estimate, three names near 255 characters in a 540x360 window with 200 % text make the notice so high that its close button is below the window. The keyboard still closes it, and a larger window shows it. **Fix:** shorten each name in the middle, for example to 40 characters.

**Compile errors:** none found, in C++ and in QML. The changed signal fits on both sides, and both new strings are in `translations/glancelot_en_XA.ts`.

**Is it mechanical?** All but the shared notice, which is new behaviour in about 30 lines of QML. It touches no files. By the rule for reviews, the lead decides whether that part gets a fresh reader.
