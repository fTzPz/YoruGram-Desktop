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

Subscriptions are kept in process memory by default. On Windows, **Сохранить
подписку для моей учётной записи Windows** opts into a per-user DPAPI vault in
the app's local data directory. It stores the imported profile and any refresh
URL together. The client checks the saved profile's expiry and the configured
origin at startup. Restore shows the saved server list. Connecting and
refreshing remain manual. Switching off saving removes the vault and keeps the
current subscription for the session. **Удалить из клиента** clears both the
session and the vault. To revoke access on the server, use the AriGram account.
The installer preserves user data during upgrades and uninstall. Use the same
option before uninstalling to remove the saved subscription from this PC.

A second instance can import a profile for its own session. The first instance
holds the lock for persistent storage. Auto-start, tray/background operation,
QR import, deep links, system TUN, Windows DNS/routes and a kill switch are not
implemented. Configure SOCKS5 and remote DNS in each app. AriVPN leaves Windows
and Telegram proxy settings under the user's control.

## Browser-approved AriGram sign-in

On Windows, configure the exact HTTPS AriGram origin at build time with
`-ServiceOrigin`, including its port when the service uses an explicit port.
Choose **Войти через AriGram**, name the profile and open the confirmation page.
In the system browser, sign in through Telegram, enter the displayed code and
verify the profile name, platform and account before approving. The app checks
the confirmation address and sends the proof in JSON and the subscription
token in an authorization header at that same origin. It rejects redirects.

AriVPN stores the account token in a separate per-user DPAPI entry tied to the
configured origin. The app retrieves the list after the server confirms the
node access. Choose a server and connect manually. **Выйти и отозвать профиль**
stops the local connection. The app retries a pending revoke after restart and
removes the saved token after the server accepts the revoke or reports that
access is already invalid. If the network fails, use **Повторить отзыв**.
**Отменить вход** also contacts the server while a code or exchange is pending.
Cancellation invalidates late replies in the client, posts the proof to
`/v1/vpn/pairings/cancel`, and revokes the native bearer as a second step. This
also covers a successful exchange whose reply was lost and a pairing receipt
that expired during an offline period. The proof and bearer are kept in a
separate DPAPI cancellation checkpoint until both responses confirm cleanup.
A pending checkpoint is retried after restart. A network error keeps the action
in **Повторить отмену**; it does not report that cancellation succeeded. A local
storage failure is reported and the in-memory request remains retryable.
After an uncertain exchange, code expiry performs the same cleanup.

The earlier manually imported subscription is available after signing out.
Without a configured origin the app offers the existing manual imports.

## Build

Use the official Qt **6.12.1** desktop kit with a matching C++20 compiler and
CMake. On Windows choose the matching MinGW or MSVC environment.

```powershell
./build-windows.ps1 -QtRoot C:/Qt/6.12.1/mingw_64
```

Optionally pass `-ServiceOrigin https://your-own-service.example` to configure the
subscription source and enable Windows pairing. The script runs unit checks, stages the Qt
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

On Windows 10 and 11, run `ctest` natively to check DPAPI round-trip,
origin/expiry checks, tamper rejection, locking and deletion with test data.
For UI acceptance, import a test subscription with saving off and verify it
disappears on restart. Enable saving, import a test subscription, and reopen
the app to verify manual connection and refresh are still required. In a separate
test Windows account, place a copy of the encrypted test vault in its own local
app data directory and verify it cannot be loaded. Test turning saving off, removing an
unreadable saved subscription and restarting after deletion. Install and
uninstall only with the designated test Windows account.

The pairing protocol also has a Qt client test using a disposable local HTTPS
fixture and an ephemeral test certificate. Run it from the repo root after a
Linux build as follows.

```sh
python3 client/tests/native_pairing_smoke.py --test-binary client/out/arivpn_pairing_test
```

For native Windows pairing acceptance, use a build with the test backend origin
and a designated Telegram test account. Verify a cancelled or expired code, a
successful pairing, pending node access, manual connection, restart, sign-out
while disconnected, and a second account after revocation. Verify that manually
imported subscriptions still work after closing the paired session. The loopback
fixture covers sign-in, lost responses, pending node access, expiry, TLS and
redirect rejection, cancellation before a start response, during exchange,
after an uncertain exchange expires, cancellation retries, and restore of a
pending cancellation. The fixture only tests the client protocol and TLS behavior. Windows UI, production
Telegram sign-in and the owner's external data path need their own checks.

`AriVPN --render-preview /absolute/path/preview.png` renders only the empty
initial UI. It does not import credentials or start the engine; it is intended
for review of the application's own appearance.
