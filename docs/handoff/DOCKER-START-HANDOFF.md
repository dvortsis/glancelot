# DOCKER-START handoff

- **Branch:** `claude/docker-start`
- **PR:** [dvortsis/glancelot#92](https://github.com/dvortsis/glancelot/pull/92), draft
- **Exact base:** `98fa2dcc` (`main`)
- **Reviewed head:** `60352f45`, code tip `df783377`. The commit after it applies the reviewer's notes; see "After the review". The sections before that one describe `60352f45`.

## What changed

The Docker desktop accepts browser connections only from the page that the server delivers.

- `docker/browser_origin.py` is a plugin for websockify, which asks it before it connects to the VNC server. A request must have one `Origin` and one `Host`.
- At `127.0.0.1` and `localhost`, `Origin` must be `http://` plus `Host`. Any published port works, with no setting.
- `GLANCELOT_ALLOWED_ORIGINS` names other addresses, such as a proxy's `https://photos.example.com`. `Host` must then be a configured name or a loopback one, because some proxies rewrite it.
- A refused request gets status 403, and the container log names the page, the server address and the setting. A setting that can't be used stops the start with a reason.
- `.secrets/` is in `.gitignore`. `docs/DOCKER.md` describes the setting and a check of a running container.

## Files and grants

`git diff --name-only 98fa2dcc..df783377`:

```text
.gitignore
CMakeLists.txt
Dockerfile
cmake/DockerStartTests.cmake
compose.yaml
docker/browser_origin.py
docker/start.py
docs/DOCKER.md
tests/docker/docker_start_test.py
```

All are granted by the brief. The lead granted one line of the root `CMakeLists.txt` separately: `include(cmake/DockerStartTests.cmake) # DOCKER-START`. The Dockerfile changes in one COPY line. No package, download or image was added.

## Tests

`tests/docker/docker_start_test.py` runs `docker/start.py` with stand-ins for websockify's exception class, the child processes and `/tmp`, and gives the plugin that `start.py` names a set of request headers.

CTest, from a full configure of this tree on Windows:

```text
    Start 78: docker_start
1/1 Test #78: docker_start .....................   Passed    0.68 sec

100% tests passed out of 1
```

Ubuntu 24.04, Python 3.12.3, run directly: `Ran 8 tests in 1.215s`, `OK`.

**Fail before.** The same test against the base's `docker/`, `Dockerfile` and `compose.yaml`: `Ran 8 tests in 0.478s`, `FAILED (failures=28)`, counting subtests. Six of the eight tests fail. The other two, `test_page_on_this_machine_connects` and `test_page_behind_a_proxy_connects`, pass on both sides: they guard what must keep working.

The Docker build stage has no copy of `docker/`, so CTest doesn't register the test there.

## Container checks

Run in an image made from the runtime stage's own package lines, with a stand-in for the viewer. Packages: `websockify 0.10.0+dfsg1-5build2`, `novnc 1:1.3.0-2`, `tigervnc-standalone-server 1.13.1+dfsg-2build2`. The port was published as 17080, and `ALLOWED_ORIGINS` was `https://photos.example.com`.

```text
Origin                             Host                     status
http://127.0.0.1:17080             127.0.0.1:17080          101
http://localhost:17080             localhost:17080          101
https://photos.example.com         photos.example.com       101
https://photos.example.com         127.0.0.1:17080          101
https://other.example              127.0.0.1:17080          403
http://localhost:3000              localhost:17080          403
http://other.example:17080         other.example:17080      403
null                               127.0.0.1:17080          403
(none)                             127.0.0.1:17080          403
```

- An accepted connection received the VNC server's greeting, `RFB 003.008`. The VNC server logged no connection for the refused ones.
- The log: `handler exception: 403 Refused a browser connection: page 'https://other.example', server address '127.0.0.1:17080'. If the page is your own address for Glancelot, set GLANCELOT_ALLOWED_ORIGINS to it (docs/DOCKER.md).`
- The health check reported `healthy`.
- `ALLOWED_ORIGINS=photos.example.com` ended the start with exit code 1 and `GLANCELOT_ALLOWED_ORIGINS must hold addresses such as https://photos.example.com, not 'photos.example.com'`.
- With a plugin name that doesn't exist, the desktop ended with exit code 1 instead of running without the check.
- `docker compose up` with this `compose.yaml` and the scratch image on port 17082: the check in `docs/DOCKER.md`, run from the host with `bash` and `sh`, printed `101` and `403`. With `GLANCELOT_ALLOWED_ORIGINS` set, the proxy's address connected and another was refused.
- In a Chromium browser, the page at `http://127.0.0.1:17082` connected and asked for the password. From `http://localhost:17082`, its own address opened and `127.0.0.1` was refused.
- `docker stop -t 20` ended with exit code 0 in 6 s, and in 7 s with the base's `start.py`. An earlier stop with Docker's default limit of 10 s was cut off (exit code 137); the stand-in ignores the close request, and Compose allows 20 s.

## After the review

The review (`docs/verification/DOCKER-START-REVIEW.md` on `claude/review-docker-start`) approved `60352f45`. One commit applies its notes. The rules in `is_allowed` are unchanged.

1. When the page's address is allowed but `Host` is not, the log says that the proxy must pass on the browser's `Host` or send `127.0.0.1`. `docs/DOCKER.md` says so too.
2. The setting is `GLANCELOT_ALLOWED_ORIGINS` inside the container as well. It was `ALLOWED_ORIGINS`.
3. `docs/DOCKER.md` says that whoever opens the desktop by a LAN address or a name must set it, with an Unraid example, and where the reason for a refusal is.
4. `docs/DOCKER.md` says to run the check once and to wait a little after several runs.
5. An entry that can't be used is named by its position, not by its text.

Changed: `compose.yaml`, `docker/browser_origin.py`, `docker/start.py`, `docs/DOCKER.md`, `tests/docker/docker_start_test.py` and this file.

**Tests.** Windows CTest: `1/1 Test #78: docker_start ... Passed 0.80 sec`. Ubuntu 24.04: `Ran 10 tests in 1.254s`, `OK`.

**Fail before.** Against `60352f45`: `Ran 10 tests in 0.362s`, `FAILED (failures=16)`, counting subtests, most of them because of the new name. With only one change taken back at a time:

- the entry's text printed again: `test_unusable_setting_is_not_repeated` fails;
- one advice for every refusal: `test_refusal_of_an_allowed_page_names_the_proxy_host` fails.

**Container,** same kind of image, with `docker run -e GLANCELOT_ALLOWED_ORIGINS=https://photos.example.com`:

```text
Origin                       Host                 status
https://photos.example.com   photos.example.com   101, VNC greeting
https://photos.example.com   glancelot            403
https://other.example        127.0.0.1:17080      403
```

- The log for the second one: `Refused a browser connection: page 'https://photos.example.com', server address 'glancelot'. The page is allowed, but not this server address: the proxy must pass on the Host that the browser sent, or send 127.0.0.1 (docs/DOCKER.md).`
- A value with a user name ended the start with exit code 1 and `GLANCELOT_ALLOWED_ORIGINS must hold addresses such as https://photos.example.com, without a path or a user name; entry 1 is not one`.
- Through `docker compose up` with this `compose.yaml`, the configured address got 101 and another got 403.

## Decisions taken

- **A plugin of our own instead of websockify's `ExpectOrigin`.** That one doesn't look at `Host`, needs to know the published port, and can't name our setting in its message.
- **Full addresses in the setting,** not bare names, so that the scheme and the port are explicit.
- **The message is in the log only.** noVNC shows "Failed to connect to server" for every failure before the login; changing its page would mean maintaining a copy.
- **Page files and the health check stay outside the check.** They carry no `Origin`, and the files are noVNC's public ones.
- **The wait after wrong passwords is unchanged.** After several failed logins the wait grows, and restarting the container clears it. The installed VNC server has no setting for an upper limit.

## Unverified

- The full image with the viewer: only the runtime packages with a stand-in were built.
- A real reverse proxy; its headers were sent by hand.
- Entering the password and using the desktop in the browser.

## Open questions for the lead

None.
