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

## Second result

Batch 21's gate ([evidence](../verification/integrate-21-2027-01-01/README.md)) passed without a retry, compared with [batch 20](../verification/integrate-20-2027-01-01/README.md). The processors were given to the two machines at 22:03:07 UTC on January 1 (Windows cores 1-4, Linux 5-7). The Windows half of both gates started after that: at 22:22 UTC (batch 20) and 00:34 UTC on January 2 (batch 21).

The halves ran side by side for 56 minutes, from 01:51 to 02:46 UTC. While the Windows half ran, the Linux machine first ran a test run of another batch, and then this gate's Linux half. From 02:50 UTC the Windows machine built another job while the Linux half went on.

The first three rows are over the programs that both batches have (129 on Windows, 126 on Linux):

| | Windows | Linux |
| --- | --- | --- |
| Sum of the test times, without the 7 speed-test programs | 1.020 times as long (3929 s, was 3851 s) | 1.026 times as long (2410 s, was 2349 s) |
| Sum of the test times, all common programs | 1.022 | 1.024 |
| Programs of 5 seconds or more, in the middle | 1.018 | 1.012 |
| `fs_watch_budget` | 98.9 s (was 96.3 s), 1.03 | 21.1 s (was 21.8 s), 0.97 |
| `folder_grid` | 307.3 s (was 290.7 s), 1.06 | 216.6 s (was 211.2 s), 1.03 |
| `fs_watch` | 93.9 s (was 95.7 s), 0.98 | 77.3 s (was 76.1 s), 1.02 |
| `input_ui` | 105.2 s (was 102.6 s), 1.03 | 70.7 s (was 70.5 s), 1.00 |
| `window_slots` | 37.3 s (was 37.4 s), 1.00 | 21.3 s (was 21.7 s), 0.98 |
| `recovery_controller` | 17.3 s (was 17.3 s), 1.00 | 12.8 s (was 12.9 s), 0.99 |
| `cache` | 6.1 s (was 5.7 s), 1.07 | 2.5 s (was 2.5 s), 0.99 |
| The whole job | 132 min (was 127) | 95 min (was 96) |

- No speed-test program got more than 10 % slower.
- The four new test programs took 55 seconds on Windows and 31 on Linux.
- From the first start to the last end the gate took 171 minutes.
