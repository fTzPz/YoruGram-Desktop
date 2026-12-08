# AriVPN Desktop — own client

## 0.1.4-alpha integration candidate

This version combines separate, consent-scoped Cloud preferences with measured
connection health and finite opt-in system-service recovery. The ordinary proxy
build retains the default-OFF system gate and installs no service. The experimental
archive requires the native checks in [CONNECTION_ACCEPTANCE.md](CONNECTION_ACCEPTANCE.md).
Cloud requires a configured own HTTPS backend and browser approval described in
[CLOUD.md](CLOUD.md). No service origin is selected by the source default, and
no bundled credential or production-ready native claim is introduced.


Separate native Cloud consent, supported preferences, recovery and acceptance
are documented in [CLOUD.md](CLOUD.md). Full AriGram messenger patches are unchanged.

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
holds the lock for persistent storage. The tray menu can reopen the window, connect/disconnect and explicitly stop/exit.
Closing the window keeps the client running only when the user has selected that
option; without an available system tray it exits normally. Windows auto-start
is an explicit per-user option and only opens the client, without connecting.
The uninstaller removes only an auto-start entry that points to its own EXE.
QR import, deep links, production system TUN, Windows DNS/routes and a verified
kill switch remain separate acceptance work. Configure SOCKS5 and remote DNS in each app. AriVPN leaves Windows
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
A cancellation checkpoint is now committed **before** the initial HTTP request.
A process exit during start, waiting or exchange therefore resumes cancellation
on restart, including an exchange whose response never reached the old process.
The checkpoint changes to an active credential only after a successful durable
write. If that write fails, the original checkpoint stays available and the
client requests cancellation plus revocation. A pending checkpoint is retried after restart. A network error keeps the action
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

### Interrupted sign-in regression checks (0.1.3)

The local HTTPS suite now has 23 scenarios. New cases destroy and reconstruct
the client during start, while waiting and during exchange, fail the active-token
write, and fail checkpoint deletion. A storage failure before start performs no
HTTP request. These are protocol/lifecycle checks on Linux; the same Windows
DPAPI path still requires the native acceptance run.

## Experimental Windows system service (separate build gate)

`-ExperimentalSystemTunnel` enables a **separate native acceptance candidate**.
The ordinary 0.1.3 proxy package and default CMake build do not include or activate
this service. System readiness in the UI means that the service completed its
HTTPS request bound to the TUN IPv4 address. It does not certify DNS, IPv6,
crash recovery, Windows versions, operators or a commercial release.

The candidate includes an unprivileged Qt UI and `AriVPNService.exe`, installed
only in `%ProgramFiles%\AriVPN`. The Windows service runs as LocalSystem with an
explicit required-privileges list (change notification, impersonation for local
IPC identity, and driver loading). It accepts a bounded versioned named-pipe
protocol containing a validated VLESS profile and route prefixes. It accepts no
executable paths, scripts, configuration snippets, shell commands or log paths.
Only a local active interactive session may connect. A connection is bound to
its owner's SID; another user cannot disconnect it. The client verifies the
named-pipe server's PID against SCM before sending a profile. Client credentials
stay in DPAPI or process memory and are sent to the service only through that
pipe; Xray configuration travels on standard input, not a command line or file.

The service verifies exact Xray and Wintun hashes, rejects reparse paths and
uses only its own Wintun adapter. It resolves a node before applying protection,
rejects local/private uplinks and refuses a physical interface with forwarding
or weak-host send enabled. It does not change those physical-interface settings.
The pinned Xray config supplies addresses, dual-stack routes and system DNS on
the AriVPN adapter. There is one VLESS outbound and no direct fallback. A strict
Windows Filtering Platform policy permits that protected adapter, loopback,
necessary local-link control, DHCP service traffic and the system-owned pinned
core's TCP connection to the selected node IP/port.

Protection is committed as persistent WFP filters before Xray receives its
configuration. A core failure, health failure, expired session, lost UI heartbeat
or service exit stops the core and removes the adapter while retaining those
filters. Explicit disconnect/recovery removes only AriVPN's own filters. The
service and recovery helper share a machine mutex. An unavailable WFP query is
reported as **unknown**, never as confirmed protection. Filters survive process
exit; BFE restart requires the registered auto-start service and is a native
acceptance case. Protection before BFE starts at boot is **not implemented**.

The default route list is `0.0.0.0/0, ::/0`. The experimental split mode accepts up
to 64 CIDR prefixes; other destinations deliberately use the ordinary network.
System DNS and DNS ports are constrained to the tunnel. Application-owned DoH
on HTTPS follows the application's destination routes and can remain direct in
split mode. Application-based exclusions are not implemented. Changing networks
may require explicit disconnect and reconnect; automatic reconnection is not
claimed.

### Build and installation

```powershell
.\build-windows.ps1 -QtRoot C:/Qt/6.12.1/mingw_64 -ExperimentalSystemTunnel `
  -InnoSetupCompiler 'C:/Program Files (x86)/Inno Setup 6/ISCC.exe'
```

This selects `AriVPN.Service.iss`, a different installer ID and fixed machine
location. The installer checks ownership, write ACLs and reparse points before
running an old helper or starting a privileged service; an unsafe existing tree
is refused. No tunnel starts on installation or Windows sign-in. Existing user
DPAPI data is preserved. Upgrade/uninstall stops the service and explicitly
recovers its network filters before replacing/removing binaries. A failed
recovery keeps the existing files. The Inno recipe and PowerShell harness have
not been executed on native Windows in this development environment.

### Recovery on the designated test PC

First try **Отключить** in the owning Windows account. If the service is damaged,
close the client, open an administrator PowerShell and run:

```powershell
Stop-Service AriVPNSystemTunnel
& "$env:ProgramFiles\AriVPN\AriVPNService.exe" --recover-network
```

The helper refuses a running service or a concurrent service/recovery operation,
requires elevation and removes only the AriVPN WFP provider's filters, including
disabled ones. It does not reset Windows Firewall, delete unrelated routes or
change another VPN. Damaged/untrusted metadata is not followed or deleted.
If recovery returns nonzero, preserve the installation and investigate before
removing the service or files. Restart the service with `Start-Service` only
after the explicit recovery has succeeded.

### Native acceptance

The bundle includes `acceptance-windows.ps1`. Basic mode runs the native core/
DPAPI test and renders an empty UI without reading an account or starting a
connection. System mode requires a designated test PC and an owner-controlled
VLESS profile file, with explicit network-change opt-in. The profile is not
copied into the report.

```powershell
.\acceptance-windows.ps1 -OutputDirectory C:/AriVPN-acceptance/basic
.\acceptance-windows.ps1 -OutputDirectory C:/AriVPN-acceptance/system `
  -SystemTunnel -ProfileFile C:/private/test-vless.txt -ConfirmNetworkChanges `
  -TestCoreCrash -RequireIpv6
```

System mode checks a service-owned TUN, IPv4/IPv6 routes, actual system DNS and
HTTPS, optional forced core termination with blocked egress, explicit disconnect,
and route/DNS comparison against the baseline. IPv6 HTTPS is recorded separately
from presence of an IPv6 route. OS boot/BFE restart, service crash, reverse-flow
ALE reauthorization, sleep/network change, malformed IPC flooding and manual
uninstall/upgrade are additional native gates. Cross-compilation, protocol tests
and Xray `-test` configuration validation do not replace them.

### Opt-in finite service recovery

The gated system candidate now offers a default-off checkbox for at most six
retries of the same authorized endpoint, with 5/10/20/40/80/160-second delays.
The existing persistent WFP guard stays installed between attempts; replacement
for a new TUN LUID is a single explicit transaction. Failures abort the transaction.
Expired access, missing heartbeat, unknown guard state, failed core integrity,
explicit disconnect and shutdown cancel the remaining attempts. Fresh TLS probes
use per-socket epochs so stale callbacks cannot restore Ready after recovery/OFF.
The ordinary proxy mode is unchanged.

[Recovery contract and native acceptance](CONNECTION_ACCEPTANCE.md) records the
required WFP/network-switch/late-result tests. The fixed TUN-bound Cloudflare
HTTPS check proves reachability only, not exit IP, DNS, IPv6 or speed. The new
service remains a candidate until these Windows device checks pass.

### Sources and dependencies

- Pinned Xray v26.11.9: <https://github.com/XTLS/Xray-core/tree/v26.11.9/proxy/tun>
- Wintun 0.14.1 (unmodified signed DLL and included distribution license): <https://www.wintun.net/>
- WFP filter weights: <https://learn.microsoft.com/en-us/windows/win32/fwp/filter-weight-assignment>
- WFP provider lifecycle: <https://learn.microsoft.com/en-us/windows/win32/api/fwpmtypes/ns-fwpmtypes-fwpm_provider0>
- WFP condition/reauthorization rules: <https://learn.microsoft.com/en-us/windows-hardware/drivers/network/filtering-condition-identifiers>
