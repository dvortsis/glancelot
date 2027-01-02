# Tests, long runs and the keyboard pan, January 2, 2027

**Decided by:** the lead.

- **Fault patches.** A fault patch must be red on one system, unless the code is that system's own.
- **Repeated runs.** Ordinary runs of a head that is contained in a green whole run aren't repeated.
- **Soak.** The verdict goes by the samples at the end of each round, with their uncertainty: passed, failed, or not proven, and then the run is longer. The Linux run that counts has 3 GB.
- **Fuzzing.** The long fuzz runs go once to a hosted job that is started by hand, before the release.
- **Matrix script.** It belongs to PERF-QUAL, no longer to F5B.
- **Zoomed photos.** In 1.0 a zoomed photo can be moved with Shift and the arrow keys. Dragging with the mouse keeps its freedom until 1.1.
- **Checks by hand.** F5B and F7 count the results of list A (the user) and list B (an agent on the Windows test machine's desktop); an agent runs INSTALL.md there, and the user installs the release candidate once on their own PC as the first step of list A.
