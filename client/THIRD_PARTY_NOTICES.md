# AriVPN client dependency notices

The AriVPN application sources in this repository are provided under the
repository's GNU GPL v3 license. No Quattro or Happ implementation, artwork,
installer, service credential, or server configuration is included.

## Qt

The client dynamically links Qt Core, Network and Widgets. Release packaging
must preserve the license notices, applicable LGPL v3/GPL v3 license texts,
and corresponding source information for the exact Qt build distributed.
Keep replacement of LGPL-covered dynamic libraries possible; do not imply
that the application's license changes the Qt license.

- https://www.qt.io/licensing/open-source-lgpl-obligations
- https://code.qt.io/cgit/qt/qtbase.git/

The distribution toolchain is Qt 6.12.1. Earlier local compilation on Qt 6.8.2
was validation of the C++ changes, not approval to ship that older runtime.

## Xray-core 26.11.9

Xray runs as a separate process and is not modified by this client. Its source
is covered by Mozilla Public License 2.0. The official archive's transitive
dependency notices and applicable licenses must accompany a distribution.

- Release and corresponding source: https://github.com/XTLS/Xray-core/releases/tag/v26.11.9
- License: https://github.com/XTLS/Xray-core/blob/v26.11.9/LICENSE

The downloader pins both archive and executable SHA-256 for each operating
system. It does not execute downloaded files. The application checks the
executable hash again before launch. The installation directory must remain
trusted; updates require a new reviewed release and pin.

The ordinary proxy package does not bundle Wintun. It supplies a local,
authenticated SOCKS5 proxy. The optional system-service candidate is described below.

## Optional Windows system service candidate

The system-service build uses the official Wintun 0.14.1 x64 DLL unchanged,
downloaded from https://www.wintun.net/builds/wintun-0.14.1.zip. Archive SHA-256:
`07c256185d6ee3652e09fa55c0b673e2624b565e02c4b9091c79ca7d2f24ef51`.
DLL SHA-256: `e5da8447dc2c320edc0fc52fa01885c103de8c118481f683643cacc3220dafce`.
The prebuilt distribution license is included as
`licenses/Wintun-prebuilt-LICENSE.txt`. Its permitted API is declared in the
unchanged `third_party/wintun.h` (SPDX GPL-2.0 OR MIT, WireGuard LLC).
The ordinary proxy-only package does not need or install Wintun.
