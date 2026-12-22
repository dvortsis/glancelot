# DECODER-QOS handoff

**Result: no product change.** With the app window in front, turning throttling off made photos open at most 5 percent faster, below the row's 10 percent. Figures and limits: `docs/verification/DECODER-QOS/README.md`.

- **Branch:** `claude/decoder-qos`, PR 45. The tip is the PR head.
- **Base:** `abf09e9` (`main`). Not stacked.
- **Files:** `docs/verification/DECODER-QOS/*`, this file and the packet's own queue row.

## Pre-handoff checklist

1. **Fail-before evidence:** none, because no assertion is added or changed. The row asks for a Windows test only if the change is made.
2. **Grant check:** `git diff --name-only` against the base lists only the files above. The queue row is the packet's own.
3. **Exact base:** `abf09e9`.
4. **Targeted `ctest`:** not run, because no product or test code changed.

## Failures seen

- The app refused ten 64 MP photos for lack of free memory during one session, with only a 2 MP photo on screen before each. The next session had none.
- An error in the waiting script opened the app window once, at 7:46, while someone was using the PC. The app closed itself on their next input. The script is fixed.

## Decisions taken

- A second photo session was added because the refused photos left too few 64 MP runs. All valid runs are pooled, not only the better session.
- The measuring code is kept as a patch, not in the product.
- Thumbnails: no change recommended. With the window in front, a batch of 60 took 3 percent longer than with throttling off.

## Open questions for the lead

- Should battery and the Balanced plan be measured before 1.0? Windows may slow programs more there. It needs the power plan changed and the charger unplugged, which this packet did not do.
- Should the 64 MP memory refusal get its own row? The limit is 40 percent of free memory and a 64 MP photo needs four times its decoded size, so it is refused with less than about 2.6 GB free.
