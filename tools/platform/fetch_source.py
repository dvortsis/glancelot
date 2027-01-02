"""Download one pinned source archive into a cache folder. Nothing unchecked is ever left under the final name.

Only HTTPS, for redirects too, and only with --allow-redirect (download.qt.io hands each request to a mirror). The
pins live in cmake/TiffSources.cmake, which is the only caller.
"""
import argparse
import hashlib
import http.client
import os
import sys
import tempfile
import time
import urllib.parse
import urllib.request
from pathlib import Path

ATTEMPTS = 4
SECONDS = 180  # for one attempt; the socket limit alone would let a slow server hold a build for hours


class Redirects(urllib.request.HTTPRedirectHandler):
    def __init__(self, allowed):
        self.allowed = allowed

    def redirect_request(self, request, stream, code, message, headers, url):
        if not self.allowed:
            raise ValueError(f"unexpected redirect to {url}")
        if urllib.parse.urlsplit(url).scheme != "https":
            raise ValueError(f"redirect that isn't HTTPS: {url}")
        return super().redirect_request(request, stream, code, message, headers, url)


def download(url, target, size, sha256, allow_redirect):
    if urllib.parse.urlsplit(url).scheme != "https":
        raise ValueError(f"not HTTPS: {url}")
    opener = urllib.request.build_opener(Redirects(allow_redirect))
    deadline = time.monotonic() + SECONDS
    digest, received = hashlib.sha256(), 0
    with opener.open(urllib.request.Request(url, headers={"User-Agent": "source-fetch"}), timeout=30) as stream, open(target, "wb") as output:
        while block := stream.read(65536):
            received += len(block)
            if received > size:
                raise ValueError(f"larger than the pinned {size} bytes")
            if time.monotonic() > deadline:
                raise TimeoutError(f"not complete after {SECONDS} seconds")
            digest.update(block)
            output.write(block)
        source = stream.geturl()
    if received != size or digest.hexdigest() != sha256:
        raise ValueError(f"{source} sent {received} bytes with SHA-256 {digest.hexdigest()}; pinned are {size} bytes and {sha256}")


def fetch(url, output, size, sha256, allow_redirect=False, wait=5):
    output = Path(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    for attempt in range(1, ATTEMPTS + 1):
        handle, partial = tempfile.mkstemp(prefix=output.name + ".", suffix=".part", dir=output.parent)
        os.close(handle)
        try:
            download(url, partial, size, sha256, allow_redirect)
            os.replace(partial, output)  # atomic, so builds that share the cache never see a partial file
            return
        except (OSError, ValueError, http.client.HTTPException) as error:
            print(f"attempt {attempt} of {ATTEMPTS}: {url}: {error}", file=sys.stderr, flush=True)
        finally:
            Path(partial).unlink(missing_ok=True)
        if attempt < ATTEMPTS:
            time.sleep(wait * attempt)
    raise SystemExit(f"Could not download {url}. Nothing was kept.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--url", required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--size", type=int, required=True)
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--allow-redirect", action="store_true")
    args = parser.parse_args()
    fetch(args.url, args.output, args.size, args.sha256, args.allow_redirect)
