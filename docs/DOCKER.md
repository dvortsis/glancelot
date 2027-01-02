# Docker browser desktop

Glancelot can run on an x86-64 Docker server and be viewed in a browser. This is the native Qt app streamed through TigerVNC/noVNC, not a separate web photo library. All clients share one desktop, cursor and viewer session. Photo paths refer to files on the server; only mounted host directories are available. Browser file upload/drop is not implemented.

## Start

From a checkout on a Linux Docker host (including an Unraid terminal), set up a password file outside the checkout, so that it can't be committed by accident. If you made one in `.secrets/` inside the checkout earlier, move it out.

```sh
# On Unraid, use a folder under /mnt/user/appdata instead: the home folder there is emptied at each restart.
secrets="$HOME/.config/glancelot-docker"
mkdir -p "$secrets"
chmod 700 "$secrets"
# VNC uses eight password bytes; enter exactly eight ASCII non-space characters.
read -r -s -p 'Desktop password (8 characters): ' password; printf '\n'
printf '%s' "$password" > "$secrets/vnc-password"
unset password
chmod 600 "$secrets/vnc-password"
# The container runs as UID 1000. Grant that UID read access to the secret.
# When running these commands as root (e.g. Unraid):
# chown 1000:1000 "$secrets/vnc-password"
# Otherwise use sudo chown or grant UID 1000 read access with your host ACL tools.
export GLANCELOT_PASSWORD_FILE="$secrets/vnc-password"
export GLANCELOT_PHOTOS=/mnt/user/photos
export GLANCELOT_PORT=6080
docker compose up -d --build
```

Use your actual photo directory. In a browser on the same machine, open `http://127.0.0.1:6080/`, click Connect, and enter the password. To use it from another device, see [Access from a network](#access-from-a-network). The initial image installs prebuilt Qt 6.8.3, builds Glancelot and runs all CTest targets; allow time and disk space for the build. The supplied image targets Linux amd64; ARM builds are not qualified.

Photos are mounted at `/photos` **read-only**. Settings and per-window locations live in the named `glancelot-config` volume. The process runs as UID/GID 1000; photo directories must be readable/searchable by that account. The secret must also be readable by it. Do not make the config volume read-only. Add additional read-only bind mounts to Compose if needed. Linux mount points appear in the folder browser. Because `/photos` is read-only, delete, rename and moving files into it should be refused (inferred from the mount, not observed in a container run); copy only into a writable mount you add yourself.

Formats: JPEG, PNG, BMP, GIF (including animation), TIFF (including multipage) and embedded RAW previews decode in the container. The image installs Qt's `qtimageformats` module (EN-02), so WebP and TGA use the same plugins as Windows. The Docker build's tests decode both. See [current capabilities](SUPPORTED-CAPABILITIES.md#image-formats).

Click **Folders** (or Ctrl+B), expand `/`, then `/photos`. You can browse before opening an image. Disclosure arrows only expand folders; clicking a drive or `/` only expands it (so a click never roots navigation at a whole volume); clicking any other folder name opens the first supported image found in that folder or its descendants, with the existing bounded search. Empty/unreadable folders leave the current photo unchanged. **All locations** refreshes filesystem roots; **Parent** widens the photo traversal root; **Pin** keeps the panel visible. Mapped Windows drives appear as separate locations in the native app; an explicitly opened UNC location is retained, but network-share discovery is not provided.

`GLANCELOT_DESKTOP_SIZE=1440x900` controls the fixed remote desktop (560x400 through 3840x2160). noVNC's scaling controls fit it to your browser; resizing the browser does not change the server desktop. Rendering defaults to Mesa software OpenGL for hosts without a GPU. This route does not qualify physical-pixel zoom, ICC/HDR accuracy, or high-refresh presentation, and the single virtual display has no second-monitor output. Use the native app for display-sensitive inspection.

## Operations

```sh
docker compose logs --tail 100
docker compose down          # retain settings volume
docker compose up -d         # reopen desktop and restore last successful photo
```

The supervisor closes the Qt window through the window manager before stopping its display, allowing normal preference flush and slot release. Closing Glancelot itself ends the container; the Compose restart policy brings it back. Stopping Compose does not erase the settings volume or alter photos.

No cloud service, telemetry or automatic image updates are involved.

## Access from a network

By default the desktop is reachable only from the machine that runs Docker: Compose publishes the browser port on `127.0.0.1`. This needs Docker Engine 28.0.0 or later: with an older version, other devices on the same local network can reach the port too. Raw VNC listens on loopback inside the container and is not published.

Access from a network, a home network included, needs a reverse proxy with its own sign-in. Run the proxy on the same machine, let it forward to `127.0.0.1:6080` with WebSocket support, and serve it over HTTPS. It must pass on the `Host` that the browser sent, or send `127.0.0.1`; its own name for the server is refused. The sign-in must cover every path, the WebSocket (`/websockify`) included. Leave `GLANCELOT_BIND_ADDRESS` unset (if you set it earlier, unset it and run `docker compose up -d` again), so that the proxy is the only way in. A proxy that runs in a container of its own has its own `127.0.0.1`, so it needs host networking for this (not tested).

The desktop accepts browser connections only from the page it delivers. At `http://127.0.0.1` and `http://localhost` that works with any port; for a proxy, set `GLANCELOT_ALLOWED_ORIGINS` to the address that the browser shows, without a path, such as `https://photos.example.com` (several with spaces between them), and run `docker compose up -d` again. Whoever opens the desktop by a LAN address or a name must set it, for example `http://tower.local:6080` on Unraid; without it, the browser shows only "Failed to connect to server", and the reason is in the container log (`docker compose logs`).

The reason for the sign-in is that the desktop's own password is weak by design:

- VNC uses only eight characters of a password.
- The connection between the browser and the desktop is not encrypted.
- Everyone who signs in shares one desktop, with the same access to your photos and settings.

## Build and verification

`docker build -t glancelot-browser .` builds the app with the pinned Qt toolkit and runs all tests before creating the runtime image. The runtime contains its own Qt libraries/plugins and the decoder beside the viewer. Use `docker compose config` to validate local environment settings before starting. Native Windows builds remain documented in [BUILDING.md](../BUILDING.md).

To check which pages a running desktop accepts, use this check. Run it once; after several runs in a row, wait a little before you sign in.

```sh
port="${GLANCELOT_PORT:-6080}"
check() {
  curl -s -o /dev/null --max-time 3 -w '%{http_code}\n' -H 'Connection: Upgrade' -H 'Upgrade: websocket' \
    -H 'Sec-WebSocket-Version: 13' -H 'Sec-WebSocket-Key: Z2xhbmNlbG90LWNoZWNrIQ==' \
    -H "Origin: $1" "http://127.0.0.1:$port/websockify"
}
check "http://127.0.0.1:$port"    # the desktop's own page: 101
check https://other.example       # another page: 403
```
