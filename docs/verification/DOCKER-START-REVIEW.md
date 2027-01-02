# DOCKER-START review

**Verdict: APPROVED.** Nothing blocks. The notes below are for the lead.

- **PR:** [dvortsis/glancelot#92](https://github.com/dvortsis/glancelot/pull/92)
- **Reviewed head:** `60352f452a05a6182d436eb65c4c62aeae205a27`
- **Base:** `98fa2dcccabc80116ae14548e2b4ce872b60bd51`
- **Reviewer:** a fresh session that did not work on the packet.

## What was checked

**Origin and Host.** 37 raw requests that must not open a connection: missing, repeated, empty, folded, `null` and very long values, control characters, a trailing dot, user info, IPv6 and other loopback addresses, other ports, other names, https to an http server, different paths, queries, methods and `Upgrade` spellings, and an upgrade sent after a page request on the same connection. None was answered with 101, and the VNC server logged no connection.

**websockify 0.10.0.** `handle_upgrade` calls the plugin on every upgrade, before it answers 101 and before it connects to the VNC server. The path and the query play no part. A plugin that raises something unexpected ends the connection without an answer. A plugin that can't be loaded or created ends websockify, and `start.py` then ends the desktop.

**Setting.** Values without a scheme, with `*`, a path, user info, quotes or non-ASCII letters stop the start and name the setting. There is no wildcard. A port over 99999 or an odd name such as `https://.` is accepted, but matches no browser.

**`start.py`.** The setting is read before any child starts. `PYTHONPATH` goes to websockify only. The password file is mode 600 in a mode 700 folder. The password was in neither the container log nor any process's arguments or environment. Control characters in a refused address are escaped in the log.

**Tests.** They pass on Windows and Linux, need no packages, open no port and have no fixed sleep. Against the base's files 6 of 8 fail, as the handoff says. Each of 13 single changes to the two scripts, one rule broken at a time, makes at least one test fail.

**Grant.** The files are those the handoff lists, with one include line in the root `CMakeLists.txt`.

## Output

Tests at the reviewed head:

```text
Windows, Python 3.15.3:        Ran 8 tests in 0.818s   OK
Ubuntu 24.04 (WSL):            Ran 8 tests in 2.929s   OK
Base's docker/, Dockerfile, compose.yaml:
                               Ran 8 tests in 0.462s   FAILED (failures=28)
```

Container: the Dockerfile's own runtime package and `COPY docker/` lines with the repository as build context, a stand-in for the viewer, capabilities dropped as in `compose.yaml`, port on 127.0.0.1 only. `websockify 0.10.0+dfsg1-5build2`, `novnc 1:1.3.0-2`, `tigervnc-standalone-server 1.13.1+dfsg-2build2`.

```text
VNC connections before/after refusals: 0/0
own page 127.0.0.1       HTTP/1.1 101 Switching Protocols   VNC greeting
own page localhost       HTTP/1.1 101 Switching Protocols   VNC greeting
proxy keeps Host         HTTP/1.1 101 Switching Protocols   VNC greeting
proxy rewrites Host      HTTP/1.1 101 Switching Protocols   VNC greeting
/ 200   /vnc.html 200   /core/rfb.js 200   /app/ui.js 200
health: healthy
docker stop -t 20: exit 0; started again: own page 101
ALLOWED_ORIGINS=*: exit 1, "GLANCELOT_ALLOWED_ORIGINS must hold addresses such as https://photos.example.com, not '*'"
check in docs/DOCKER.md, from bash on the host: 101, 403
```

## Notes (not blocking)

1. **A proxy that sends a third name as Host** (`docker/browser_origin.py:41`). With the setting correct, a proxy that sends its own upstream name, such as `Host: glancelot`, is refused, and the message (lines 52-56) asks for the setting that is already there. The documented route, forwarding to `127.0.0.1:6080`, works. Suggested for the docs or the message: "the proxy must pass on the browser's Host, or send 127.0.0.1".
2. **Name of the setting without Compose** (`compose.yaml:17`). Inside the container the variable is `ALLOWED_ORIGINS`, while every message says `GLANCELOT_ALLOWED_ORIGINS`. Someone who starts the image with `docker run` or an Unraid template would set the wrong one. Only Compose is documented.
3. **A direct LAN address** (`docs/DOCKER.md:57`). A user who set `GLANCELOT_BIND_ADDRESS` now needs the setting too. The log message says so clearly, but the browser only shows "Failed to connect to server". A release note should mention it. The advice to use a proxy with a sign-in is right.
4. **The check in the docs** (`docs/DOCKER.md:69-80`). Each run opens a connection that never signs in. Suggested sentence: "Run it once; after several runs in a row, wait a little before you sign in."
5. **The rejected setting is printed in full** (`docker/browser_origin.py:25`), user info included if someone typed it there. An address needs none, so this is minor.
6. **Merge.** `git merge-tree` with `main` is clean. With `origin/lead/integrate-10` at `0b3bdfe5` there is one conflict, in the root `CMakeLists.txt`: the `InfoPaneTests` and `DockerStartTests` include lines are next to each other. Keep both.

## Unverified

- The full image with the real viewer.
- A real reverse proxy. Its headers were sent by hand.
- Signing in and using the desktop in a browser.
- The CTest entry. The test script was run directly.
- A Linux host or Unraid. The container ran on Docker Desktop for Windows.

## Confirmation of the fixes

**Verdict: APPROVED** at `9269226146c56cf75b984dc9fdb1baae66a8c565`. The same reviewer read `git diff 60352f45 92692261` (one commit, 6 files, +67/-15), which applies notes 1 to 5.

- **Decision unchanged.** `is_allowed` is not in the diff. The new advice about the proxy's `Host` is chosen inside the refused branch, and both kinds of advice end in the same 403.
- **One name for the setting.** `compose.yaml` passes `GLANCELOT_ALLOWED_ORIGINS`, and `start.py` reads that name from the plugin's `SETTING`, so `docker run -e` works with it too. The old name is left only in the handoff, in the record of the earlier head and the sentence about the rename.
- **A rejected value is not printed.** The error gives the position of the entry only.
- **Docs.** The proxy's `Host`, the LAN address and the advice to run the check once are there and match the code.

```text
Windows, Python 3.15.3:   Ran 10 tests in 1.685s    OK
Ubuntu 24.04 (WSL):       Ran 10 tests in 17.300s   OK
```

Note, not blocking: the example `http://tower.local:6080` (`docs/DOCKER.md:57`) is a direct address, while the paragraph above it asks for a proxy with a sign-in. "This doesn't replace the proxy" would make that plain.

The container was not run again for this confirmation; the handoff has the author's output. Note 6 (keep both include lines) and the list under "Unverified" still apply.
