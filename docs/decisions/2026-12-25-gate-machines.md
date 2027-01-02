# Builds and tests run on two virtual machines, not on the user's PC

Decided by the user on December 25, 2026.

## Decision

- Nothing is built, tested or measured on the user's Windows PC any more. A Linux and a Windows virtual machine, set up by the user, do it.
- The two machines are not meant to run at the same time. The Windows machine is normally off; the user turns it on when it's needed. (Since January 1, 2027 they may work at the same time: [the trial](2027-01-01-both-gate-machines.md).)
- The full gate stays the rule: `scripts/build.ps1 -Test` on Windows and, where `scripts/ci/gate_scope.py` asks for it, `docker build` on Linux, both on the exact commit to be merged. They may be two runs of `windows-gate.yml` (`part=windows`, `part=linux`).

## Consequences (lead)

- Until the Windows machine is ready, no change to program code is merged. Work goes on with code, reviews and Linux runs.
- Timing tests may need new limits on the virtual machines. A limit changes only with measurements from several runs, never to make one run pass.
- A virtual machine shows neither real drawing speed nor real screens. Before 1.0 the lead asks the user for one full gate on a real PC, beside the hardware runbooks.
- The PC's runner keeps its own label, `glancelot-gate`, and the workflow no longer uses it.

## Not chosen

- Testing on the PC while the user works on it: it slows the PC down, and short memory made tests fail that were right.
- Only GitHub's hosted machines: they are shared with the user's other projects, have no steady timing, and their timing limits are only advisory.
