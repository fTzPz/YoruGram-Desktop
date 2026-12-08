# AriVPN Desktop — own client

A separate Qt client in the existing AriGram Desktop repository. It uses
AriGram's dark/violet visual language and the backend's version 1 subscription
format. It contains no Quattro code, assets, installer or subscription keys.

## Working scope

- Import a managed JSON subscription or a single VLESS + REALITY + Vision URI
  from an explicitly selected file or the clipboard.
- Import/update an HTTPS `/v1/vpn/sub/{token}` link. When the build specifies
  `ARIVPN_SERVICE_ORIGIN`, only that origin is accepted. An unconfigured build
  asks the user to confirm the displayed origin before the first request;
  the secret token is not displayed in that dialog. No redirect, HTTP fallback,
  cookies or implicit connection follows import.
- Filter real imported servers by country or name. Updates validate completely
  before replacing a previous subscription. Limits: 1 MiB, 512 servers, 4096
  characters per URI; unknown fields, duplicate JSON keys/IDs/query parameters,
  unsupported transports and expired manifests are rejected.
- Start a pinned Xray 26.11.9 process. Config goes through standard input;
  neither credentials nor URLs enter process arguments or configuration files.
  Core output is discarded. The local listener is IPv4 loopback only, TCP,
  SOCKS5 with fresh credentials for each connection. There is no direct fallback.
- `Ready` requires a successful HTTPS response through that proxy with normal
  hostname/CA verification. A fresh check runs every 30 seconds; failure or
  subscription expiry stops the child. Displayed milliseconds measure this
  HTTPS request, not server bandwidth or a mobile operator guarantee.
- Windows uses a kill-on-close Job Object before sending config to the child;
  Linux uses parent-death SIGKILL and disables core dumps for the child.
- Copy local proxy settings only on the user's explicit button click. They
  expire when the proxy stops. Closing the client stops its child process.
- Delete the imported subscription from the client without changing the
  server-side subscription. Revoke the device through the AriGram account.

Secrets are kept only in process memory until closing/deleting. Persistent
DPAPI storage, auto-start, tray/background operation, QR import, deep links,
system TUN, Windows DNS/routes and a kill switch are not implemented. Apps
must be configured to use SOCKS5 and remote DNS individually. The client does
not alter Windows proxy settings or Telegram's current proxy selection.

## Build

Use the official Qt **6.12.1** desktop kit with a matching C++20 compiler and
CMake. On Windows choose the matching MinGW or MSVC environment.

```powershell
./build-windows.ps1 -QtRoot C:/Qt/6.12.1/mingw_64
```

Optionally pass `-ServiceOrigin https://your-own-service.example` to pin the
subscription source at build time. The script runs unit checks, stages the Qt
runtime and downloads the hash-verified Windows x64 Xray. It creates a fresh
`dist/` and refuses to overwrite an existing one. The standard directory is
`%LOCALAPPDATA%/Programs/AriGram/AriVPN`; the accompanying AriGram settings
patch opens only `AriVPN/AriVPN.exe` beside AriGram with no arguments.

The Inno Setup 6 recipe `AriVPN.iss` is available for a Windows installer after
the bundle is built. No CI is started by these files. Signing and a real
Windows data-path acceptance check are separate release steps.

For Linux development with a suitable Qt kit:

```sh
cmake -S client -B client/out -DCMAKE_BUILD_TYPE=Debug -DCMAKE_PREFIX_PATH=/path/to/qt
cmake --build client/out --parallel 2
ctest --test-dir client/out --output-on-failure
python3 client/fetch_xray.py --platform linux-x64 --output client/out/core/xray
client/out/AriVPN
```

## Data-path validation

`tests/client_test.cpp` validates parsing, origin restrictions, expiry, fixed
configuration and missing-core failure. `tests/reality_smoke.py` reuses the
backend's local REALITY fixture: real authenticated SOCKS/REALITY/HTTPS,
wrong UUID/key, untrusted TLS, expired profile, unpinned executable and Linux
controller death. All fixtures stay on loopback; their temporary credentials
are unrelated to user subscriptions.

```sh
python3 client/tests/reality_smoke.py --backend ../backend \
  --test-binary client/out/arivpn_client_test --xray client/out/core/xray
```

The backend's pinned test environment and OpenSSL are required. The Windows
Job Object path needs acceptance testing on Windows; a Linux pass is not that
test. No real VPS, t2 connection, paid subscription or throughput claim is
created by these checks.

`AriVPN --render-preview /absolute/path/preview.png` renders only the empty
initial UI. It does not import credentials or start the engine; it is intended
for review of the application's own appearance.
