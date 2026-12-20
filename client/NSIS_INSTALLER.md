# Ordinary Windows proxy installer

`build_nsis_installer.py` packages a verified ordinary AriVPN proxy dist with
official NSIS 3.13. It works with native Windows makensis or with the compiler
built on Linux from the matching official 3.13 source and binary stubs. It does
not start CI. The existing Inno recipe remains available for a Windows build.

The Debian amd64 build of NSIS 3.13-1 is also accepted with the exact compiler
digest pinned in the builder. Use the matching nsis-common 3.13-1 stubs from
the same signed Debian package index.

The package is an unsigned alpha candidate. Cross-compilation does **not** prove
that install, uninstall, tray/DPAPI, or traffic handling work on Windows 10/11.
These are explicit native acceptance steps before a release.

```sh
python3 client/build_nsis_installer.py \
  --dist /absolute/path/to/verified/AriVPN \
  --output /absolute/path/to/artifacts/AriVPN-0.1.4-alpha-Setup-x64.exe \
  --makensis /absolute/path/to/nsis-3.13/makensis \
  --nsis-dir /absolute/path/to/nsis-3.13
```

The input must contain the complete `SHA256.json` and `verification/Build.json`
used by the release candidate, source and license notices, Qt runtime and pinned
Xray. The builder checks every byte against the manifest and rechecks its copied
snapshot. A privileged service, Wintun, secret/credential file, symlink, NTFS
alias, path traversal, case collision, or incomplete manifest aborts packaging.
Only `TCP SOCKS5`, `system_tun:false`, and an exact source commit are accepted.

The installer:

- Uses the current Windows user, requires Windows 10/11 on Intel/AMD x64, and
  fixes its destination at `%LOCALAPPDATA%\Programs\AriGram\AriVPN`.
- Installs no service, firewall rule, route, DNS setting or auto-start entry.
  Launch and connection remain explicit user actions.
- Requires an empty destination and Start Menu folder. In-place upgrades are
  deliberately refused: close and uninstall the previous package first. This
  also prevents mixing an Inno install, portable directory or old plugin set.
- Rejects reparse paths, writes a package-specific ownership marker and creates
  the uninstaller before copying the payload. An interrupted install can be
  cleaned using that uninstaller; an error before creating it requires manual
  inspection of the newly created directory.
- Deletes only its compiled file list and then empty directories. It never uses
  recursive deletion. Added user files and the separate DPAPI profile directory
  remain. The Windows Run entry is removed only if it points to this exact app.
- Does not provide a security boundary against malicious software running as
  the same Windows user. It neither elevates nor modifies another user's data.

The output includes a `.provenance.json` with payload hashes, installer hash,
source commit, compiler hash and explicit acceptance limits, plus the compiler
log. The installer also carries its own three source/documentation files.

## Native acceptance still required

Use a disposable Windows 10 and Windows 11 user profile: install; launch from
Start Menu; reject a second install into the existing directory; verify proxy
connection/expiry/logout against a real test node; close the client; uninstall;
check that app files and the matching startup entry are gone but user-added files
and DPAPI profile data remain; reinstall into an empty path. Check a junction
destination and a directory belonging to another installer are refused. Test
an interrupted copy and a locked executable: cleanup must report failure and
remain retryable. Review SmartScreen/unsigned status honestly. Do not treat
these scenarios as passed until evidence from Windows is recorded.

## Toolchain provenance

Official documentation: https://nsis.sourceforge.io/Docs/AppendixG.html

- NSIS 3.13 source: `nsis-3.13-src.tar.bz2`, SHA256
  `a8ffe024602d46b6d766f9e1ce30c324ad2a24daeacd3efc2642d436a0c157ac`.
- Matching Windows stubs/plugins: `nsis-3.13.zip`, SHA256
  `ba63dffc4410ee89193e1cb5a41989991bd77c61068da17e3156d136b7b0b3d8`.
- Release files: https://sourceforge.net/projects/nsis/files/NSIS%203/3.13/

For Linux use the official matching ZIP layout, then build `install-compiler`
with `VERSION=3.13`, `SKIPSTUBS=all`, `SKIPPLUGINS=all`, `SKIPUTILS=all`,
`SKIPMISC=all`, `NSIS_CONFIG_CONST_DATA_PATH=no`, and `PREFIX` pointing at that
layout. Set `NSISDIR` to it (the builder's `--nsis-dir` does this).
