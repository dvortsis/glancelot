# LONG-PATHS part 2: review

- **Verdict: CHANGES REQUIRED** (from reading; the probes haven't run yet)
- **PR:** [dvortsis/glancelot#114](https://github.com/dvortsis/glancelot/pull/114)
- **Reviewed:** `53324f9ce33b16f2a9bb06b98251b261b6a11607`, only what it adds to part 1 (`4b0cb2a5`) and `main` (`c24483a6`)
- **Reviewer:** a fresh session that wrote none of this code and didn't review part 1

## Blocking

### 1. The check of a folder's contents before a delete is incomplete

`countContents()` in `src/core/file_operations.cpp` looks for a path of 260 characters or more inside the folder. It accepts the folder without having looked everywhere:

- after 100,000 entries, a number that all chosen items share
- when it can't read a subfolder

`executeDeletion()` doesn't look inside again, so a path that was added after the plan isn't seen either.

### 2. Rename isn't refused in the app

Only `planRename()` checks the length, and the dialog uses it for the preview of companion files. The dialog renames through `renamePath()`, which has no such check. The test covers only `planRename()`.
