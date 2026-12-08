"""Download the fixed official core; never execute it or overwrite a file."""
import argparse
import hashlib
import io
import os
from pathlib import Path
import urllib.request
import zipfile

RELEASE = "26.11.9"
BUILDS = {
    "windows-x64": ("Xray-windows-64.zip", "xray.exe",
        "1262522266337b824f07beb8e1375786b437683b3890105469088f8e17e0a69d",
        "1ca7a2cf61ba2c5d20b21a80d405b57933939751081cb289f07bd8ddf7cc3185"),
    "linux-x64": ("Xray-linux-64.zip", "xray",
        "b651f7e1d9966ee2c1b1ee1bf8b52c72771824d3065dce96bbc8bcc19ed95f82",
        "e87bce586acdb9136aa5b1f1d9c8db9f1ea1d145b6d86368c7f6f662f9f6a66d"),
}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--platform", choices=BUILDS, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    archive_name, member, archive_hash, executable_hash = BUILDS[args.platform]
    if args.output.exists() or args.output.is_symlink():
        raise SystemExit("Destination already exists; choose a fresh path.")
    url = f"https://github.com/XTLS/Xray-core/releases/download/v{RELEASE}/{archive_name}"
    with urllib.request.urlopen(url, timeout=30) as response:
        archive = response.read(64 * 1024 * 1024 + 1)
    if len(archive) > 64 * 1024 * 1024 or hashlib.sha256(archive).hexdigest() != archive_hash:
        raise SystemExit("Official archive failed its pinned integrity check.")
    with zipfile.ZipFile(io.BytesIO(archive)) as bundle:
        info = bundle.getinfo(member)
        if info.file_size > 128 * 1024 * 1024:
            raise SystemExit("Executable exceeds the size limit.")
        executable = bundle.read(member)
    if hashlib.sha256(executable).hexdigest() != executable_hash:
        raise SystemExit("Executable failed its pinned integrity check.")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, "O_NOFOLLOW", 0)
    fd = os.open(args.output, flags, 0o700)
    with os.fdopen(fd, "wb") as destination:
        destination.write(executable)
    print(f"Verified Xray {RELEASE} / {args.platform}; SHA-256 {executable_hash}")


if __name__ == "__main__":
    main()
