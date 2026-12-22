# DECODER-QOS handoff

**Not finished.** The decision needs runs with the app window in front, and the PC was locked throughout.

- **Branch:** `claude/decoder-qos`, PR 45. The tip is the PR head.
- **Base:** `abf09e9` (`main`). Not stacked.
- **Files:** `docs/verification/DECODER-QOS/*`, this file and the packet's own queue row. No product code.
- **Result so far:** with the screen locked, the photo decoder ran on performance cores and turning throttling off gained nothing beyond noise. A batch of 120 thumbnails took 14 percent longer than with throttling off. Figures: `docs/verification/DECODER-QOS/README.md`.

## Pre-handoff checklist

1. **Fail-before evidence:** none, because no assertion is added or changed.
2. **Grant check:** `git diff --name-only` against the base lists only the files above. The queue row is not in the grant list but is the packet's own row.
3. **Exact base:** `abf09e9`.
4. **Targeted `ctest`:** not run, because no product or test code changed.

## Decisions taken

- The runs with the screen locked don't settle the row, although they point to no change, because the rule names the window in front.
- The measuring code is kept as a patch, not in the product.
- The driver stops as soon as someone uses the PC.

## Open questions for the lead

- Someone must unlock the PC and leave it alone for the remaining runs; the README has the command. If throttling then costs the photo decoder more than 10 percent, the change and its Windows test still have to be written.
- Thumbnails: recommend no change yet. The 14 percent is from 3 runs with the screen locked and only in long batches. Repeat it with the window in front first.
