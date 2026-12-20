#!/usr/bin/env python3
"""Build the ordinary proxy installer from a verified, complete dist snapshot.

Requires official NSIS 3.13 (native Windows or its Linux makensis compiler).
The installer is per-user, has no privileged service and accepts fresh installs
only. This build does not provide Windows runtime or Authenticode acceptance.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import tempfile


REQUIRED = {
    "AriVPN.exe", "core/xray.exe", "Qt6Core.dll", "Qt6Gui.dll",
    "Qt6Widgets.dll", "Qt6Network.dll", "plugins/platforms/qwindows.dll",
    "plugins/tls/qschannelbackend.dll", "LICENSE.txt", "THIRD_PARTY_NOTICES.md",
    "source/LICENSE", "source/client/CMakeLists.txt", "source/client/engine.cpp",
    "licenses/qt-source.json", "licenses/qt-binary-manifest.json",
    "licenses/Xray-third-party-manifest.json", "licenses/mingw/source-manifest.json",
    "verification/Build.json", "SHA256.json",
}
DENIED_SUFFIXES = {".pfx", ".p12", ".pem", ".key", ".jks", ".keystore", ".db", ".sqlite", ".sqlite3"}
MAX_BYTES = 512 * 1024 * 1024
MAX_FILES = 2000


def digest(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def unique_json(path: Path):
    def pairs(items):
        result = {}
        for key, value in items:
            if key in result:
                raise ValueError(f"duplicate JSON key: {key}")
            result[key] = value
        return result
    return json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=pairs)


def safe_relative(name: str) -> None:
    # All staged names enter NSIS source. Strict validation also avoids Windows
    # aliases, NTFS streams, DOS devices, case collisions and path traversal.
    if not name or len(name) > 200 or "\\" in name:
        raise ValueError(f"unsafe payload path: {name!r}")
    for part in name.split("/"):
        if not re.fullmatch(r"[A-Za-z0-9_.][A-Za-z0-9_. +()@-]*", part) or part.endswith((".", " ")):
            raise ValueError(f"unsafe payload component: {part!r}")
        if part.lower() == ".git" or part.lower() == ".env" or part.lower().startswith(".env."):
            raise ValueError(f"repository metadata or environment file: {part!r}")
        if re.fullmatch(r"(?i)(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:\..*)?", part):
            raise ValueError(f"reserved Windows name: {part}")


def inventory(root: Path) -> dict:
    if root.is_symlink() or not root.is_dir():
        raise ValueError("dist must be a regular directory")
    result, seen, size = {}, set(), 0
    for current, dirs, files in os.walk(root, followlinks=False):
        for name in sorted(dirs + files):
            path = Path(current) / name
            relative = path.relative_to(root).as_posix()
            safe_relative(relative)
            key = relative.casefold()
            if key in seen:
                raise ValueError(f"case-insensitive collision: {relative}")
            seen.add(key)
            mode = path.lstat().st_mode
            if not (stat.S_ISDIR(mode) or stat.S_ISREG(mode)):
                raise ValueError(f"non-regular payload item: {relative}")
            if stat.S_ISDIR(mode):
                continue
            if path.suffix.lower() in DENIED_SUFFIXES or name.lower() in {
                "arivpnservice.exe", "wintun.dll", "uninstall-arivpn.exe", "unins000.exe",
            } or name.lower().startswith("arivpn-setup"):
                raise ValueError(f"secret, privileged or installer file in ordinary dist: {relative}")
            size += path.stat().st_size
            if size > MAX_BYTES or len(result) >= MAX_FILES:
                raise ValueError("payload exceeds packaging limits")
            result[relative] = {"bytes": path.stat().st_size, "sha256": digest(path)}
    return dict(sorted(result.items()))


def validate_dist(root: Path) -> tuple[dict, dict]:
    files = inventory(root)
    missing = REQUIRED - files.keys()
    if missing:
        raise ValueError(f"incomplete dist: {sorted(missing)}")
    manifest = unique_json(root / "SHA256.json")
    expected = {name: data for name, data in files.items() if name != "SHA256.json"}
    if manifest != expected:
        raise ValueError("SHA256.json does not exactly match the complete dist")
    build = unique_json(root / "verification/Build.json")
    if (build.get("application") != "AriVPN" or build.get("mode") != "TCP SOCKS5"
            or build.get("system_tun") is not False):
        raise ValueError("only an explicitly ordinary proxy build can use this installer")
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+-alpha", build.get("version", "")):
        raise ValueError("the current installer is restricted to alpha candidates")
    if not re.fullmatch(r"[0-9a-f]{40}", build.get("commit", "")):
        raise ValueError("missing exact source commit")
    return files, build


def nsis_string(value: str) -> str:
    if any(c in value for c in "\r\n\x00"):
        raise ValueError("newline or NUL in NSIS value")
    return value.replace("$", "$$").replace('"', '$\\"')


def write_json(path: Path, data) -> None:
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def check_compiler_version(version: str, checksum: str) -> None:
    # Debian's signed amd64 nsis 3.13-1 package includes the packaging revision.
    if version == "v3.13" or (version == "v3.13-1" and checksum ==
            "44f04f4049dc8ef479ed4da1479f14214998e0883c8e54e56eedaeec8a1ab732"):
        return
    raise ValueError(f"expected NSIS 3.13 or the pinned Debian build, got {version!r}")


def build_installer(dist: Path, output: Path, compiler: Path, nsis_dir: Path | None) -> dict:
    if dist.is_symlink():
        raise ValueError("dist cannot be a symbolic link")
    dist = dist.resolve(strict=True)
    output = output.absolute()
    if output.exists() or output.is_symlink() or output.suffix.lower() != ".exe":
        raise ValueError("choose a fresh .exe output path")
    if output.is_relative_to(dist):
        raise ValueError("installer output must be outside the input dist")
    if output.with_suffix(".provenance.json").exists():
        raise ValueError("provenance output already exists")
    compiler = compiler.resolve(strict=True)
    env = os.environ.copy()
    if nsis_dir:
        env["NSISDIR"] = str(nsis_dir.resolve(strict=True))
    version = subprocess.check_output([str(compiler), "-VERSION"], env=env, text=True).strip()
    check_compiler_version(version, digest(compiler))
    source_files, build = validate_dist(dist)
    output.parent.mkdir(parents=True, exist_ok=True)
    source = Path(__file__).resolve().parent
    with tempfile.TemporaryDirectory(prefix="arivpn-nsis-", dir=output.parent) as temp:
        work = Path(temp)
        payload = work / "payload"
        shutil.copytree(dist, payload, symlinks=True)
        copied, _ = validate_dist(payload)
        if copied != source_files:
            raise ValueError("dist changed while creating the packaging snapshot")
        installer_source = payload / "installer-source"
        installer_source.mkdir()
        for name in ("AriVPN.nsi", "build_nsis_installer.py", "NSIS_INSTALLER.md"):
            shutil.copyfile(source / name, installer_source / name)
        packaged_manifest = inventory(payload)
        packaged_manifest.pop("SHA256.json")
        write_json(payload / "SHA256.json", packaged_manifest)
        payload_files = inventory(payload)
        owner_token = "AriVPN-Proxy-NSIS-v1:" + hashlib.sha256(
            json.dumps(payload_files, sort_keys=True).encode()).hexdigest()
        stage_setup = work / "AriVPN-Setup.exe"
        defines = {
            "APP_VERSION": build["version"],
            "NUMERIC_VERSION": build["version"].removesuffix("-alpha"),
            "SETUP_FILE": str(stage_setup),
            "PAYLOAD_ROOT": str(payload),
            "OWNER_TOKEN": owner_token,
            "PAYLOAD_KIB": str((sum(item["bytes"] for item in payload_files.values()) + 1023) // 1024),
        }
        (work / "build-defines.nsh").write_text("".join(
            f'!define {key} "{nsis_string(value)}"\n' for key, value in defines.items()), encoding="utf-8")
        install, delete, validate, directories = [], [], [], set()
        for name in payload_files:
            windows = name.replace("/", "\\")
            parent = str(Path(name).parent).replace("/", "\\")
            destination = "$INSTDIR" if parent == "." else "$INSTDIR\\" + parent
            install.extend([f'SetOutPath "{destination}"', "IfErrors install_failed",
                            f'File "{nsis_string(str(payload / name))}"', "IfErrors install_failed"])
            delete.append(f'!insertmacro DeleteOwned "$INSTDIR\\{windows}"')
            validate.extend([f'Push "$INSTDIR\\{windows}"', "Call un.CheckPath"])
            for directory in Path(name).parents:
                if str(directory) != ".":
                    directories.add(directory.as_posix())
        for path in ("$INSTDIR\\Uninstall-AriVPN.exe", "$SMPROGRAMS\\AriVPN Proxy\\AriVPN.lnk"):
            validate.extend([f'Push "{path}"', "Call un.CheckPath"])
        directory_lines = ['RMDir "$INSTDIR\\' + name.replace("/", "\\") + '"'
                           for name in sorted(directories, key=lambda x: (-x.count("/"), x))]
        for name, lines in (("install-files.nsh", install), ("delete-files.nsh", delete),
                            ("validate-uninstall.nsh", validate), ("delete-directories.nsh", directory_lines)):
            (work / name).write_text("\n".join(lines) + "\n", encoding="utf-8")
        shutil.copyfile(source / "AriVPN.nsi", work / "AriVPN.nsi")
        command = [str(compiler), "-V3", "-NOCD", "AriVPN.nsi"]
        result = subprocess.run(command, cwd=work, env=env, text=True, capture_output=True)
        log = result.stdout + result.stderr
        output.with_suffix(".build.log").write_text(log, encoding="utf-8")
        if result.returncode or not stage_setup.is_file():
            raise RuntimeError(f"NSIS compilation failed: see {output.with_suffix('.build.log')}")
        if "warning " in log.lower():
            raise RuntimeError("NSIS emitted a warning; review the build log before releasing")
        with stage_setup.open("rb") as stream:
            if stream.read(2) != b"MZ":
                raise RuntimeError("compiler output is not a Windows executable")
        # Exclusive destination avoids replacing an existing artifact.
        with output.open("xb") as target, stage_setup.open("rb") as stream:
            shutil.copyfileobj(stream, target)
        provenance = {
            "application": "AriVPN", "version": build["version"], "application_commit": build["commit"],
            "source_dist_manifest_sha256": source_files["SHA256.json"]["sha256"],
            "mode": "TCP SOCKS5", "system_tun": False, "installer_scope": "current Windows user",
            "fresh_install_only": True, "native_windows_executed": False, "authenticode_signed": False,
            "compiler": {"version": version, "sha256": digest(compiler)},
            "installer": {"file": output.name, "bytes": output.stat().st_size, "sha256": digest(output)},
            "payload_files": payload_files,
            "verification_limits": ["NSIS compilation and manifest verification only",
                                    "Windows install, launch, upgrade/uninstall and data-path acceptance pending"],
        }
        write_json(output.with_suffix(".provenance.json"), provenance)
        return provenance


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dist", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--makensis", type=Path, required=True)
    parser.add_argument("--nsis-dir", type=Path)
    args = parser.parse_args()
    result = build_installer(args.dist, args.output, args.makensis, args.nsis_dir)
    print(json.dumps({key: value for key, value in result.items() if key != "payload_files"}, indent=2))


if __name__ == "__main__":
    main()
