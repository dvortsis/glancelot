# Ratings and earlier versions of sidecars in 1.0

**Decided by:** the lead, January 1, 2027. They belong to C2A (PR 134) and KEPT-FILES-CLEAR (PR 154).

- **Stars that a camera keeps only in its own part of the file count as no stars.** Glancelot doesn't read that part yet. To count them as unknown instead would include nearly every photo from a camera, and then the progress of a folder would say nothing. Reading them is 1.1 (CAMERA-RATINGS).
- **Three times a little over 100 ms are accepted.** Measured on Linux: marking a whole folder of 19,500 photos holds the window for 140 ms, and taking the flags away from 2,000 pairs for 128 ms. While 2,000 rejected pairs are being written, the longest wait is 108 ms. All three need very large selections, and the next key doesn't wait for the files. A quicker way for the first one changes a shared header, so it is 1.1 (MARKS-SELECTION-SPEED).
- **Clearing 500 earlier versions of one change may take 13 seconds on Windows,** about 26 ms for each file. The aim was 5 seconds. The case is rare, the time grows in step with the number of files, the window stays usable, and the work can be cancelled.
