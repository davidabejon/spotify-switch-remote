#!/usr/bin/env python3
"""Downloads the third-party sources the build compiles into source/deps.

mbedTLS, stb_vorbis and qrcodegen are pinned to the versions and SHA-256 sums
3DSpotify uses. What is already there is kept: stb_vorbis and qrcodegen are
checked against their sums on every run; an existing mbedTLS tree is only
checked for completeness. Run it once before `make`:

    python tools/fetch_deps.py
"""
import hashlib
import io
import shutil
import sys
import tarfile
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path

MBEDTLS_VERSION = "3.6.7"
MBEDTLS_SHA256 = "a7e8bcbec0e6f761b4af24f25677626b35f762f68eef79c08677a363212d11f6"
STB_VORBIS_COMMIT = "d14d46f6b44456eb88beac58cba833a4135d4c89"
STB_VORBIS_SHA256 = "4c7cb2ff1f7011e9d67950446b7eb9ca044f2e464d76bfbb0b84dd2e23e65636"
QRCODEGEN_VERSION = "1.8.0"
QRCODEGEN_SHA256 = {
    "qrcodegen.c": "300eff07ee25baaa7578f20284411638154716379437391e7e689c0e6ce81403",
    "qrcodegen.h": "e82df4bff37d18b5863b9e7486fe6bda1b6cda8c3b9ecebfec473907265cb589",
}

DEPS = Path(__file__).resolve().parent.parent / "source" / "deps"


def download(url: str, timeout: int = 90) -> bytes:
    """The body of `url`. A rate limit, server error or dropped connection is
    retried: CI runners share addresses, and GitHub limits them."""
    for wait in (5, 15, 45, 90):
        try:
            with urllib.request.urlopen(url, timeout=timeout) as response:
                return response.read()
        except urllib.error.HTTPError as error:
            if error.code != 429 and error.code < 500:
                raise
            after = error.headers.get("Retry-After", "")
            if after.isdigit():
                wait = max(wait, min(int(after), 300))
            reason = error
        except OSError as error:
            reason = error
        print(f"  {reason}; retrying in {wait} s", flush=True)
        time.sleep(wait)
    with urllib.request.urlopen(url, timeout=timeout) as response:
        return response.read()


def pinned(path: Path, url: str, digest: str) -> bytes:
    """The bytes of `path`, downloaded if it is missing, with their sum checked."""
    if path.is_file():
        data = path.read_bytes()
    else:
        print(f"Downloading {path.name}...", flush=True)
        data = download(url)
    if hashlib.sha256(data).hexdigest() != digest:
        raise SystemExit(f"{path.name}: checksum mismatch")
    return data


def write_new(path: Path, data: bytes) -> None:
    if not path.is_file():
        path.write_bytes(data)


def stb_vorbis() -> None:
    data = pinned(DEPS / "stb_vorbis.c",
                  "https://raw.githubusercontent.com/nothings/stb/"
                  f"{STB_VORBIS_COMMIT}/stb_vorbis.c", STB_VORBIS_SHA256)
    header_end = data.find(b"//  HEADER ENDS HERE")
    if header_end < 0:
        raise SystemExit("stb_vorbis.c does not contain its public header")
    write_new(DEPS / "stb_vorbis.c", data)
    (DEPS / "stb_vorbis.h").write_bytes(data[:header_end].rstrip() + b"\n")


def qrcodegen() -> None:
    # Nothing is written unless both match: a half-updated pair would compile
    # against the wrong header.
    files = {name: pinned(DEPS / name,
                          "https://raw.githubusercontent.com/nayuki/"
                          f"QR-Code-generator/v{QRCODEGEN_VERSION}/c/{name}",
                          digest)
             for name, digest in QRCODEGEN_SHA256.items()}
    for name, data in files.items():
        write_new(DEPS / name, data)


def mbedtls() -> None:
    tree = DEPS / "mbedtls"
    if (tree / "include" / "mbedtls" / "ssl.h").is_file() and \
            (tree / "library" / "ssl_tls.c").is_file():
        return
    if tree.exists():
        raise SystemExit(f"Incomplete mbedTLS tree: {tree}; remove it and retry")
    name = f"mbedtls-{MBEDTLS_VERSION}"
    print(f"Downloading {name}...", flush=True)
    url = ("https://github.com/Mbed-TLS/mbedtls/releases/download/"
           f"{name}/{name}.tar.bz2")
    archive = download(url, timeout=180)
    if hashlib.sha256(archive).hexdigest() != MBEDTLS_SHA256:
        raise SystemExit("mbedTLS archive checksum mismatch")
    wanted = (f"{name}/include/", f"{name}/library/", f"{name}/LICENSE")
    # Unpacked aside and moved in at the end: never a half tree.
    with tempfile.TemporaryDirectory(dir=DEPS) as tmp:
        with tarfile.open(fileobj=io.BytesIO(archive), mode="r:bz2") as tar:
            members = [m for m in tar.getmembers() if m.name.startswith(wanted)]
            # Python before 3.11.4, as in the CI image, has no filters. The
            # archive's sum is already checked.
            safe = {"filter": "data"} if hasattr(tarfile, "data_filter") else {}
            tar.extractall(tmp, members=members, **safe)
        shutil.move(str(Path(tmp) / name), str(tree))


def main() -> None:
    DEPS.mkdir(parents=True, exist_ok=True)
    stb_vorbis()
    qrcodegen()
    mbedtls()
    print("Dependencies ready in", DEPS)


if __name__ == "__main__":
    sys.exit(main())
