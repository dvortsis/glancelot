# Photos that exist only online, and a graphics card that keeps failing

**Decided by:** the lead, January 1, 2027. They belong to CLOUD-FILES (PR 166) and D3 (PR 163).

## Photos that exist only online

- **Glancelot doesn't delete them in 1.0.** The message says to download the photo first, or to delete it with the app or website that syncs it. That program manages the file, so it is the right place for it.
- **A slideshow downloads the photos that it shows, and nothing ahead.** The person asked to see them. Photos that come later might never be reached.

## A graphics card that keeps failing

- **Glancelot brings the picture back by itself at most three times within a minute.** After that it waits for the person, because a driver that is broken doesn't get better by trying on.
- **"Try again" then waits until the earliest of these losses is a minute old,** and its button counts the seconds. One press is enough.
- **Closing always works,** also during the wait.
- **The times of the losses are kept over a restart,** in a small file with times only. Otherwise a restart would take away the wait.
- **The turning mark for "loading" moves smoothly until the first loss.** After that it is drawn in a simpler way for the rest of the session, because the smooth one goes on drawing when it has to stop.
