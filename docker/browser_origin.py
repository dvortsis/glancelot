"""websockify plugin: accept a browser connection only from the page that this server delivers.

A browser names the page that opens a WebSocket in Origin and the address it connects to in Host. On this machine
both must be the same loopback address, with whatever port is published. Behind a reverse proxy the browser's address
is one that GLANCELOT_ALLOWED_ORIGINS names, and Host is that name or, if the proxy rewrites it, a loopback one.
websockify asks before it opens the connection to the VNC server. Its own ExpectOrigin plugin doesn't look at Host,
needs to know the published port, and can't say which setting to change.
"""
import re

from websockify.auth_plugins import AuthenticationError

SETTING = 'GLANCELOT_ALLOWED_ORIGINS'
LOOPBACK = ('127.0.0.1', 'localhost')
AUTHORITY = r'([a-z0-9._-]+|\[[0-9a-f:.]+\])(?::([0-9]{1,5}))?'
DEFAULT_PORT = {'http': '80', 'https': '443'}


def parse_origins(text):
    """The allowed addresses, separated by spaces or commas, as a browser writes them in Origin."""
    origins = []
    for entry in text.replace(',', ' ').split():
        match = re.fullmatch(rf'(https?)://{AUTHORITY}/?', entry.lower())
        if not match:
            raise ValueError(f'{SETTING} must hold addresses such as https://photos.example.com, not {entry!r}')
        scheme, name, port = match.groups()
        origins.append(f'{scheme}://{name}' + (f':{port}' if port and port != DEFAULT_PORT[scheme] else ''))
    return origins


def is_allowed(origins, hosts, allowed):
    """origins and hosts are all the Origin and Host headers of the request; there must be one of each."""
    if len(origins) != 1 or len(hosts) != 1:
        return False
    origin, host = origins[0].lower(), hosts[0].lower()
    match = re.fullmatch(AUTHORITY, host)
    if not match:
        return False
    name = match.group(1)
    if origin in allowed:
        return name in LOOPBACK or name in [re.fullmatch(rf'https?://{AUTHORITY}', a).group(1) for a in allowed]
    return name in LOOPBACK and origin == f'http://{host}'


class BrowserOrigin:
    def __init__(self, src=None):
        self.allowed = parse_origins(src or '')

    def authenticate(self, headers, target_host, target_port):
        origins, hosts = headers.get_all('Origin', []), headers.get_all('Host', [])
        if not is_allowed(origins, hosts, self.allowed):
            raise AuthenticationError(
                response_msg='Address not allowed',
                log_msg=f'Refused a browser connection: page {", ".join(origins)[:200]!r}, '
                        f'server address {", ".join(hosts)[:200]!r}. If the page is your own address for Glancelot, '
                        f'set {SETTING} to it (docs/DOCKER.md).')
