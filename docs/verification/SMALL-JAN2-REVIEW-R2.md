# Review, round 2: an icon stands upright when it stops turning (D3)

**Verdict: APPROVED,** by reading, for the last commit of PR 205 only, `cf67543df10829e50dab9b6d8651e9d38f70d8af`. The rest was approved in `docs/verification/SMALL-JAN2-REVIEW.md` (`claude/review-two-jan2`).

The line is the one that the first review suggested, once for each of the two animations in `ui/SpinnerMotion.qml`. By the way Qt's animations work, `running` is announced after the animation has stopped and the animator has written its last angle, so the 0 stays. Hiding a spinner also sets it back, and it starts at 0 again when it shows. The two icons with a rotation of their own, both in `ui/FolderTree.qml`, are never spinners, so no binding is lost. The check in `anIconTurnsWhileItIsASpinner` turns the spinner to 40 degrees, makes it a check mark and expects 0; without the line it stays at 40, so it can fail for its reason. It has no window, so it doesn't show what an animator writes that really runs on the screen. One look at a check mark that follows a spinner settles that.

Nothing blocking.

**Runs.** No log of this head had a result yet. Green: `small-jan2-cf67543d.log`, and above all `window_start_ui`; the other rows are those of the first review. Red, `small-jan2-cf67543d-tilt.log`: `window_start_ui` `anIconTurnsWhileItIsASpinner`, at the comparison of the rotation (40 and 0), and nothing else. Red, `small-jan2-cf67543d-faults.log`: the rows of the first review. Runs of `618816b8` don't count for this line.
