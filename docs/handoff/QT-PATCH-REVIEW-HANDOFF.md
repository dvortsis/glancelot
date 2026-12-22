# QT-PATCH-REVIEW handoff

Docs only. Branch `lead/qt-patch-review`, base `c434979656a5ef4e9ede7553284e20a0115e22d6`. The tip is the head of its pull request. No build and no `ctest` run: nothing here reaches a compiler, and the task ruled builds out.

**Changed:**
- `docs/verification/QT-PATCH-REVIEW/README.md` (new): the review
- `docs/RELEASING.md`: a "Dependency security review" section, and a line under the release checklist that links to it
- this file, which the queue row doesn't list; the task asked for it

## Acceptance

| Clause | Result |
| --- | --- |
| Each patch is listed with its source, module and result | Yes. For the rows that need a fix or are unknown, the review gives only the identifier and the module, because the repository is public |
| An advisory source for ICU | Yes, in the new section of `docs/RELEASING.md` |
| No row is open when F6 finishes | **Not yet.** Two rows need a fix and fourteen are unknown |

## Decisions taken

- An issue gets "not affected" only when its published trigger is absent from our code or from the way Qt calls the library. The row says where.
- Libraries that ship but are never loaded, such as SQLite in the image, are listed too.
- Severity comes from the CVE record or the project's own rating. Where neither gives one, the row says so.
- The review recommends staying on Qt 6.8.3 for 1.0.

## Open questions for the lead

1. `THIRD_PARTY_NOTICES.md` still says that the viewer decodes only JPEG and PNG. The decoder accepts nine formats. That file was not in this task's grant.
2. The image copies the whole Qt folder, including parts that the app never loads (SQL, XML, VNC). Copying only what is needed would shorten the next review. Is that worth a 1.x row?

## Unverified

Nothing was run or reproduced. The review's "Not confirmed" section has the full list.
