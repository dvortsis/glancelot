# BUILD-HARDENING review

**Verdict: pending.** The review is running; this version saves the results so far.

PR 97, `git diff a3df49f fb8945bf`. So far: the options reach exactly the 145 source files of the three shipped targets and our five libraries, once each; `dumpbin` confirms all six protections on the three files. No blocking finding yet. Running: generated code and `longjmp` with shadow stacks, the crash path, the switch-offs.
