# Second review of PR 53: Qt patch review

- **Reviewed:** the fix only, `git diff 38e9cdd afb2ec37bcdcafa654925202530a1c62260cc6d7`, on `lead/qt-patch-review`
- **Date:** December 22, 2026. The reviewer wrote none of it and did not do the first review
- **Verdict: APPROVED.** Both blocking findings are fixed

## What was checked

| Point | Result |
| --- | --- |
| The corrected row | Now unknown. It shows the identifier, the module and the result, and no reason |
| Counts | 164 not affected, 6 mitigated, 2 need a fix, 14 unknown: 186. The table, the summary, the handoff and the PR text agree |
| Open rows | All 16 have empty severity, version and reason cells |
| Release steps | Step 4 of the security review limits the public text of both kinds of open row to the identifier, the module and the result. It covers commit messages, the pull request, its comments and the handoff |
| Release checklist | The review must be finished before step 5, the tag. An open row stops the release |
| Disclosure | Neither the text nor the two commit messages explain a way into the app |

## The three allocation-limit reasons

These were compared with libtiff 4.7.0 as Qt 6.8.3 ships it, with Qt's TIFF reader, and with libtiff 4.7.2. All three hold. Qt gives libtiff the same 256 MiB limit that it applies to the image, and libtiff counts all its buffers against it.

| Row | Why the reason is exact |
| --- | --- |
| libtiff #797 | The width calculation overflows only when the codec's working buffer would be about 4 GiB. `tif_pixarlog.c:776` asks for that buffer first, within the limit |
| libtiff #830 | The limit keeps an image to about 67 million pixels across. The sums then overflow only with a tile whose single row is larger than the limit |
| libtiff #808 | The narrowest tile that gets past the old width check needs 504 MiB for one row, even at one bit per pixel |

## Notes, not blocking

1. The first review's notes 1 to 6 are optional and were left as they were.
2. PR 51 no longer conflicts with this one. If this one lands second, "the full Windows and Docker gate" in step 1 of the checklist should follow PR 51's wording.

## What was run

Reading and comparing only: `git`, `curl` for public sources, and short Python scripts. Script output for the rows of the tables:

```
Counter({'Not affected': 164, 'Unknown': 14, 'Mitigated': 6, 'Needs a fix': 2, 'No advisory found': 1}) []
```

The empty list at the end means that no open row has a severity, a version or a reason.

## Not verified

- Nothing was built or reproduced.
- GitLab refused requests, so the text of the three issues was not read. libtiff 4.7.2 was taken from Qt's own update of its bundled copy, and the issue numbers from libtiff's release notes.
- Rows that this fix doesn't touch were not checked again.
