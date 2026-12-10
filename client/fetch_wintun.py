"""Fetch the unchanged official signed x64 Wintun DLL; never load it here."""
import argparse
import hashlib
import io
import os
from pathlib import Path
import urllib.request
import zipfile

URL = "https://www.wintun.net/builds/wintun-0.14.1.zip"
ARCHIVE_SHA256 = "07c256185d6ee3652e09fa55c0b673e2624b565e02c4b9091c79ca7d2f24ef51"
DLL_SHA256 = "e5da8447dc2c320edc0fc52fa01885c103de8c118481f683643cacc3220dafce"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    if args.output.exists() or args.output.is_symlink():
        raise SystemExit("Choose a fresh Wintun destination.")
    with urllib.request.urlopen(URL, timeout=30) as response:
        archive = response.read(4 * 1024 * 1024 + 1)
    if len(archive) > 4 * 1024 * 1024 or hashlib.sha256(archive).hexdigest() != ARCHIVE_SHA256:
        raise SystemExit("Wintun archive integrity check failed.")
    with zipfile.ZipFile(io.BytesIO(archive)) as bundle:
        dll = bundle.read("wintun/bin/amd64/wintun.dll")
    if hashlib.sha256(dll).hexdigest() != DLL_SHA256:
        raise SystemExit("Wintun DLL integrity check failed.")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    fd = os.open(args.output, os.O_CREAT | os.O_EXCL | os.O_WRONLY | getattr(os, "O_NOFOLLOW", 0), 0o600)
    with os.fdopen(fd, "wb") as stream:
        stream.write(dll)
    print("Verified official Wintun 0.14.1 x64; SHA-256 " + DLL_SHA256)


if __name__ == "__main__":
    main()
