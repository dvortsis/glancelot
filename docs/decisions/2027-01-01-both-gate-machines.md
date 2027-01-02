# Both gate machines at the same time, January 1, 2027

Decided by the user as a trial: the Linux and the Windows machine may work at the same time. Before, only one of them did. It stays one run at a time on each machine, and the lead goes back to one machine at a time if the speed tests become unreliable. This changes the second point of [December 25](2026-12-25-gate-machines.md).

The user also gave the two machines processor cores of their own, so that neither takes time from the other.

## First result

Batch 20 was the first full gate with both halves side by side. Both passed without a retry ([evidence](../verification/integrate-20-2027-01-01/README.md)), compared with [batch 19](../verification/integrate-19-2027-01-01/README.md), whose halves ran one after the other. For Linux that is batch 19's second run; in its first run, `fs_watch_budget` failed in a slow period:

| | Windows | Linux |
| --- | --- | --- |
| Programs of 5 seconds or more, in the middle | 1.01 times as long | 1.005 times as long |
| `fs_watch_budget` | 96.3 s (was 99.6 s) | 21.8 s (was 22.6 s) |
| `folder_grid` | 290.7 s (was 298.9 s) | 211.2 s (was 222.5 s) |
| The whole job | 127 min (was 111) | 96 min (was 79) |

- The speed tests weren't slower in this run. One run doesn't show how steady they are.
- The whole jobs took longer. Eight new test programs account for about 7 minutes of it on Windows and 5 on Linux. The rest is the build: 49 minutes instead of 41 on Windows, and 50 instead of 37 on Linux. Part of that is more to build (9 % more steps on Windows), and the other machine may slow it down too.
- Both halves together took 127 minutes instead of the 223 they would have taken one after the other.

The trial goes on with the next batches.
