# OPEN-IN-FILE-MANAGER second review: PR 137

**Verdict: APPROVED** at `8828eea1cf2b89bcc9c46b164e52d21ca9f51b6f`, by reading. Nothing blocks. One finding was sent to the lead; it doesn't block.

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
