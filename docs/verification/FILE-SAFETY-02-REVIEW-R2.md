# FILE-SAFETY-02 review, part a, second round: PR 155

**Verdict after the fix: APPROVED** for `7bf51f3e1c87f1949477334fb7d0fccbc740f58a`, see "The fix" at the end. Everything above that section is about `1156ee6f`.

**Verdict on `1156ee6f`: CHANGES REQUIRED.** The one blocking point is in the tests. Blocking point B-1 and the notes N-1 to N-4 of the first round are done, and the code of this round has no blocking finding.

- **Reviewer:** a fresh-context local Opus subagent. I implemented none of this packet and didn't write the first review.
- **Reviewed:** `git diff 630fff04b80473fd2fc4e10d0019f17a106ae06c 1156ee6f2cf7174b14f91ec7858013578b54e19a` on `claude/file-safety-02`. The code is that of `0896e3fce6c68f1529de861a0b876dd633ef90c8`; the later commit changes only the handoff.
- **How:** by reading only. Nothing was compiled or run. The packet's own runs hadn't ended.

## Blocking

**B-2. The tests of a move with Overwrite never get to the copy, so most of them fail and one proves nothing** (`tests/file_safety_02_tests.cpp:104` and `:524`).

- Source and target are in one temporary folder, so on one drive. The hook makes `BeforeRename` fail, "as between two drives". But with Overwrite, a move on one drive goes through `replaceFileAtomically` (`src/app/copy_move_service.cpp:2664`), and that asks only `Replace`. So the source replaces the target in one step. Nothing is copied or compared.
- `anOverwriteWithAnUnknownSourceKeepsTheNewCopy` in `tests/asset_group_tests.cpp` does it right: its hook makes the first `Replace` fail, and its comment says why.
- Expected to fail on Linux, 11 rows:
  - `theComparisonDoesNotEnd`: both rows with Overwrite
  - `anOverwriteWhoseSourceGoesAway`: both rows
  - `aMoveWithoutAChangeTime`: all five rows with Overwrite
  - `aSourceThatIsOpenForWriting`: "move, edited, overwrite"
  - `aMoveWhoseSourceCannotBeHeld`: "edited, overwrite"
- Expected to fail on Windows, 8 rows: the first two groups, and four of the five in `aMoveWithoutAChangeTime`. The fifth, "never, overwrite", passes without having held or copied anything. In the last two groups the other program's open file makes the one-step replace fail, so those rows do get to the copy.
- Seven of these rows were there in the first round already, which didn't notice it.

`anOverwriteWhoseSourceGoesAway` has a second mistake behind the first. Its hook makes every `BeforeRename` fail, also the one in `renameNoReplace` that gives the kept copy its free name. The copy would then keep its temporary name, and the last check (`!name.startsWith(".~gl")`) fails.

Needed:

1. For a move with Overwrite, the hooks make the first `Replace` fail, and only that one.
2. In `anOverwriteWhoseSourceGoesAway`, `BeforeRename` isn't made to fail for the kept copy.
3. Each row with Overwrite checks that the file was really copied, for example that `AfterChunk` or `Sync` was seen. "never, overwrite" needs that most.
4. The fault runs are made again after that. Until then, M1, M2, M3, M6, M8, H3 and H4, and on Linux also C1, M7 and H1, run a function that fails without any fault too, so a red result alone says nothing about them. Only rows with Overwrite can show M8.

## Not blocking

- **N-5.** No fault covers the new sentence for `ChangedCopyLeft`. T2 stops `aCopySaysWhatItLeftOut` at an earlier row. One more fault, or the result against the base, would show that this row can fail.
- **N-6.** "Unreadable" also comes up when it is the copy, not the source, that couldn't be read again. The list then says "It couldn't be read." about the original. Nothing is lost, and it is rare.

## What I checked

| Question | Result |
| --- | --- |
| A move with Overwrite whose source had to be compared | Same: it replaces. Changed, unreadable or cancelled: the old file stays, and the temporary goes. Source gone or unreachable: the old file stays, and the copy gets a free name |
| That free name is taken meanwhile, or none is free | The copy keeps its temporary name and becomes read-only, so that no sweep removes it. The message names it |
| Full disk, or the copy isn't confirmed as saved | Nothing is compared and nothing is replaced, as before |
| Cancel during the comparison, or right after it | Nothing is replaced. The message says that it was cancelled |
| Journal | A batch with Overwrite isn't recorded, as before, so a restart finds no record of it. A crash during the comparison leaves the source, the old file and a temporary, which the sweep removes after a day |
| `namesItsDisk`: rights | The volume is opened without any access, and the question needs none |
| `namesItsDisk`: cost | Asked for each file, but only on FAT, FAT32 and exFAT, and only in a move to another drive: one more open of the file, one of the volume and two questions that read nothing from the card. Small beside the copy and its flush |
| `namesItsDisk`: a mounted folder, a letter made with `subst` | It asks for the volume itself, so no letter is needed |
| `namesItsDisk`: wrongly no | One more read of the source. Nothing is lost |
| `namesItsDisk`: wrongly yes | A driver would have to call its drive FAT, answer for a disk, and let a file change while it is held. Number, size and times are still compared. By its public source, Dokan, a common base for such drives, gives a mounted volume the type of a file system (`FILE_DEVICE_DISK_FILE_SYSTEM`), not of a disk, so the answer there is no |
| `namesItsDisk`: a drive that doesn't answer | Two more calls that have no time limit, on the worker and never on the interface's thread. The opens of the same file before them could wait just as well. A card that is gone gives "no" |
| "Checking ..." in a copy | Said once for each file, only when its contents are compared, and replaced by the next file's status. The text is read under a lock when it is shown, so a late signal can't bring back an old one. No screen reader announcement hangs on it |
| Titles for a copy | One and several, right in the results and in the question before closing, which uses the same title |
| Sentences | "It changed after you confirmed, so it wasn't copied." for a copy, the move's as before. The more exact `ChangedCopyLeft` is matched before the general one |
| Test language | All four texts are in it, in the right context and none twice |
| `aLinkLeftOutOfACopyIsSaid` | It copies for real, and reads the title, the count, the sentence and the state from the visible items. It fails with the old title |
| Faults C6, T1, T2 | Aimed at the right line. T1 and T2 are always on in the fault build, which is fine for the two tests that it runs there |
| Fault M8 | Aimed at the right line, but see B-2 |
| Compile errors, also in Windows-only code | None found by reading |
| Fixed sleeps, short deadlines | None |
| Files | All within the grant. `pr_guard.py` against `630fff04`: no error |

## Not verified

- Anything compiled or run.
- `namesItsDisk` in action. The tests' hook goes around it, so only the separate run with real FAT32 and exFAT volumes uses it. That run's move with Overwrite goes between two volumes, so B-2 doesn't touch it. I recommend it before the merge.
- A card reader, a drive of a cloud service, and an account without administrator rights.

## The fix

**APPROVED.** Same reviewer, by reading only: `git diff 1156ee6f2cf7174b14f91ec7858013578b54e19a 7bf51f3e1c87f1949477334fb7d0fccbc740f58a`. The code is that of `27fae8e208efcb8ab54fd8353ab0e06b9cdebb5d`. B-2, N-5 and N-6 are done.

| Question | Result |
| --- | --- |
| Do the rows with Overwrite reach the copy? | Yes, on both systems. `Replace` fails as long as no part was copied, so the one-step move is refused, and the later one, with the finished copy, goes through. An ordinary copy with Overwrite asks `Replace` only after copying, so nothing changes for it |
| And the comparison? | On Linux, every row with Overwrite that needs one. On Windows, `aMoveWithoutAChangeTime` holds the source instead and expects no second read; the other rows compare |
| Does `copied > 1` prove it? | Yes. It counts parts that were written to the copy, and the one-step move writes none. Each row uses the same file of 200 KB, which is four parts; the small "older" file is only the one to be replaced. "never, overwrite" has the check too |
| The files after each row | Right by reading, for all 11 rows. The old file stays, except in "never" and "delete", and on Windows wherever the source was held: there the new file takes its place |
| The kept copy | Its rename works now, and the test expects `p (2).bin` by name, with the whole contents |
| Other tests that expect the old sentence | None of them gets as far as the comparison |
| Fault M8, M8b | Right: both switch off the same line, and each test fails only because of it |
| Fault T3 | Right: the sentence for `ChangedCopyLeft` has a test of its own, which falls back to the move's sentence |
| The other faults that B-2 named | The functions they run no longer fail without a fault, so their results count again |

**"The copy was removed"** is true in every way that a person can reach. In a copy, the sentence comes only after the unfinished copy is gone. If it can't be removed, `CopyLeft` is said, and if the original can't be found, the copy is kept and that is said.

Not blocking:

- **N-7.** With Overwrite, `temporary->discard()` isn't asked whether it worked, so the sentence could be wrong there when another program holds the copy. The interface doesn't offer Overwrite. It matters only once it does.
- **N-8.** No fault covers the new sentence "It couldn't be compared with its copy". The result against the base shows that its row can fail.

Still not compiled or run, and the rest of "Not verified" stays as it is.
