# Red runs are sorted by cause, and the lead checks every three hours

Decided by the user on December 25, 2026.

- The lead's recurring check runs every three hours instead of every hour. This replaces the hourly timer in `2026-11-04-keep-slots-busy.md`. Finished agents and test runs report by themselves, so the hourly check mostly found nothing.
- Each check also sorts the red test runs with `scripts/ci/red_runs.py`. The lead traces every new cause in its log, gets it fixed, and adds it to `docs/RED-RUNS.yaml` with a lesson. A lesson that a check or test can enforce becomes one.
- Authors read the lessons before they write or change tests.
