# OPEN-IN-FILE-MANAGER second review: PR 137

**Verdict: APPROVED** at `4ecad7bef191ae3372610537358d2815e314cacf`, by reading: see the section "4ecad7be" at the end.

`e1f833b00abac43cdec7996ad44166482079821e` was APPROVED, by reading: see the section "e1f833b0".

Before that: `8828eea1cf2b89bcc9c46b164e52d21ca9f51b6f` was APPROVED, by reading, and everything up to the section "85000189" is about it; one finding was sent to the lead, and it didn't block. `85000189452decba762946e2d501f95b9b00494d` was CHANGES REQUIRED.

- **Reviewer:** a fresh-context Opus subagent. I implemented none of this packet and did not write the first review.
- **Reviewed:** only `git diff 7a988531b56d4116f0c06fc5bf0a04ef102594a9 8828eea1cf2b89bcc9c46b164e52d21ca9f51b6f` (7 files).
- **I built and ran nothing.** This commit has no build on any system and no test output yet. The approval is for the code as read; the runs below still have to come.

## Needed before the gate

- The `ctest` output on Linux and Windows, and the evidence that the new checks fail without the change. The handoff says that both are missing.
- `include(cmake/OpenInFileManagerTests.cmake)` in the root `CMakeLists.txt`, by the lead.

## Notes

None of these blocks.

- **R-1: folders that tell upper and lower case apart.** `src/app/platform_integration.cpp:51` ignores case, as the lead decided. In such a folder, two names that differ only in case count as one. To tell them apart, compare exactly first and leave the rest to `equivalent()`.
- **R-2: a folder's `desktop.ini` close to the length limit.** `platform_integration.cpp:60` reads it by its ordinary path. For a folder path of 248 to 259 characters that is 260 or more, and the file is probably not read. The folder then counts as plain.
- **R-3: `aVeryLongPath` on Windows accepts both answers.** It shows that the answer and the calls agree, not which answer comes. The planned printing run has to say that. Until then, "takes no path" in `include/glancelot/platform_integration.hpp:14` is an expectation, as the handoff says.
- **R-4: a file that has gone, at a very long path,** gets the message about the length (`src/app/viewer_controller.cpp:2240`). That is still true of the path.

## What I checked

| Question | Result |
| --- | --- |
| Ordinary photos and folders | The shell's path is the requested text for drives, `subst` and mapped drives, shares, the root of a drive and links in the path, so the first comparison accepts them. A separator at the end is removed before |
| Short names and other spellings | `equivalent()` compares the volume and the file's number. If the disk can't answer, the request is refused |
| The long prefix | Never reaches the shell. `equivalent()` gets it from `systemPath()` where a path needs it |
| Unicode forms | Compared as they are, so two names that only look alike stay two |
| `equivalent()` | The form with an error code: it throws no file system error, and an error means "no". It runs on the worker; a share that is away is covered by the queue's 10 seconds |
| Is the checked item the opened one? | Yes. The folder branch passes the checked list. The other branch takes both the folder and the child from it |
| Memory | The shell's text has an owner before the first way out. The lists are freed before COM ends |
| N-2 to N-5 of the first review | Done: the message and tests for long paths, the header on links, the number raised first, two more Linux names |
| N-1 | Unchanged by the lead's decision, and in the handoff |
| Texts | One new text. It says what happened and what to do, and the catalogue has it in the right context |
| Windows, by reading | I compared the new calls and types with the SDK and library headers and found no compile error. Everything new is in libraries that are linked already |
| Tests: real windows, waiting, files | The stand-ins still take every call that could open a window. No fixed sleep; deadlines are 10 s. Files only in folders that the test made |
| Tests: rows with a class | They pass if the shell gives no path, and fail if an item is refused although the shell does give its path |
| Tests: can they fail? | `aRefusalIsTheNewestNews` fails without the moved line, and the row "260" fails on Windows without the new text. The Windows rows with a class depend on what the shell answers, so only a run with the check taken out can show it |
| Handoff | Agrees with the code and with the list of changed files |

## Unverified

- Everything on Windows: compiling, the tests, and what the shell answers for unusual folders, short names, shares and long paths. The tests ask the shell for a path in the same way as the code does, so they can't show what a real window displays.
- Everything on Linux, including the encoding of a backslash and control characters.
- Real windows, as in the first review.

## 85000189

**CHANGES REQUIRED**, by reading; again I built and ran nothing. Reviewed: `git diff be039601 85000189452decba762946e2d501f95b9b00494d` (4 files). `be039601` only merges `main`: `git show --remerge-diff` shows nothing that was resolved by hand.

**To fix**

- **F-1: a photo in a folder with a name like `Trip.{2019}` is refused.** `src/app/platform_integration.cpp:58` takes every name that contains `.{` for one with a class. Until now that only meant that such a folder was selected and not opened. Line 100 now asks the same about the folder above a file and answers "no", so "Show in folder" fails for every photo directly in it. At `8828eea1` the photo was selected. The packet is about names like this one. Smallest fix: count the name only if a class ID follows, for example `CLSIDFromString` on the 38 characters from the last `{` that comes after a dot. Add such a name to `unusualNames` on Windows; that row also shows that the folder itself opens.
- **F-2: the new line 100 has no check of its own.** In `onlyTheItemThatWasAskedFor`, the two file rows can be refused by the path check before line 100 is reached, so they may pass without it. Add a file row with the key `UICLSID` in the folder above: `giveClass` takes the key already.

**Notes, not blocking**

- R-1 has no test. A folder and a file asked for in another case, and by a short name (`pathtest::shortName`), would show that `equivalent()` accepts them.
- `aClassCloseToTheLimit` also passes if the shell refuses a path of 250 characters. The printing run can say which it is.

**Checked**

| Question | Result |
| --- | --- |
| Drive letters, shares, links | The same text is accepted at once. A drive letter in the other case goes to `equivalent()`, which accepts it |
| Short names, names that differ only in case | Left to `equivalent()`: one item on the drive is accepted, two are told apart. If the drive can't answer, the request is refused |
| The root of a drive or a share | Nothing is above it that could have a class; not refused |
| R-2 | The settings file is read in the long form where its path needs it. Short paths are read as before |
| The folder above a selected item | Covered, and in the handoff. Folders further up need no such check, because the window shows the folder directly above |
| Tests | Correct code passes whatever the shell answers. Files only in the test's own folders, no sleep, no real window |
| Handoff | Agrees with the code, apart from F-1 |

**Unverified:** everything on Windows, as above, including whether the settings file is found in the long form, and whether any cloud service gives its ordinary folders a class, whose photos would then be refused.

## e1f833b0

**APPROVED**, by reading; again I built and ran nothing. Reviewed: `git diff 85000189452decba762946e2d501f95b9b00494d e1f833b00abac43cdec7996ad44166482079821e` (4 files).

| Question | Result |
| --- | --- |
| F-1 | Fixed. A name counts only if a whole class ID follows the last `.{` (`src/app/platform_integration.cpp:58-62`), so `Trip.{2019}` opens like any folder. The new row in `unusualNames` checks the folder and a photo in it |
| F-2 | No longer applies. By the lead's decision, the folder above a selected file isn't looked at, and the line is gone. The check of an opened folder stays, with `UICLSID` |
| `onlyTheItemThatWasAskedFor` | Six rows: a folder and a file, below a class in the name and below each of two keys. Each accepts the item itself or a refusal, and a refusal only if the shell gives no path or another one. Another item fails the row |
| `otherSpellings` | Another case and a short name have to end at the same item. This closes the note on R-1. On a drive without short names those two rows are skipped and say so |
| Compile errors on Windows | None found, by comparing with the SDK header. `ole32`, which has `CLSIDFromString`, is linked already |
| Limits for tests | Files only in the test's own folders, no fixed sleep, no real window |
| Header and handoff | Agree with the code, apart from the note below |

**Note, not blocking:** the handoff says that a photo isn't refused because of its folder. That holds for the app's own checks. If the shell gives no path for the photo, or another one, it is still refused, as the header says.

**Unverified:** everything on Windows, as above. The handoff still has no test output and no evidence that the new checks fail without the change. Both are needed before the gate.

## 4ecad7be

**APPROVED**, by reading; I built and ran nothing. Reviewed: `git diff e1f833b0 4ecad7bef191ae3372610537358d2815e314cacf -- include src tests translations cmake` (6 files).

| Question | Result |
| --- | --- |
| Two slashes at the start (Linux) | Can't be taken for a computer. Both ways in pass the path through `QFileInfo::absoluteFilePath()` (`src/app/platform_integration.cpp:211` and `:215`). In Qt 6.8.3 that cleans every path with a double slash, and the folder of a file comes from the same cleaning |
| One message | Nothing is left of the longer one in the code, the tests or the catalogue, which is again as it was where the branch left `main` |
| `aVeryLongPath` (Windows) | Asks the drive whether it is the same item. No answer, or another item, fails it |
| `theMessageIsTheSameForALongPath` | Fails on Windows with the code of `e1f833b0`. On Linux it only shows that the usual message comes |
| `twoSlashesAtTheStartAreNoComputer` | Fails if the path isn't cleaned: the URL would then name a computer |
| Header and handoff | Agree with the code |

**Note, not blocking:** for the path `//` alone, Qt puts the second slash back after cleaning, so the removed loop did apply to that one. No name follows, so there is nothing to take for a computer, and the app has no reason to ask for it.

**Unverified:** this head has not been built or run, as the handoff says. The gate of the next batch covers it.
