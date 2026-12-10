# Cloud in the standalone AriVPN Windows client

This module changes `client/`, not the complete AriGram messenger patches.
It requires the Backend `/v1/cloud/native/*` protocol, an explicit trusted HTTPS
origin and an existing browser-approved native VPN login. An imported manual
VPN profile does not authorize Cloud.

## Two distinct consents

Open Cloud, request separate approval, and enter the displayed code in the
browser account that owns this VPN profile. The browser displays the device,
platform, account and only `settings:read` / `settings:write`. Approving a new
grant replaces the previous Cloud grant of the same VPN profile. Return to the
client and check permission. The permanent bearer is never displayed.

Approving the application does not enable/resume global Cloud synchronization.
The settings form has a separate consent checkbox and Save button. Remote pause
or deletion clears stale draft consent. Global pause/deletion remain browser
operations; the native scope cannot perform them. Cloud changes no VPN keys,
subscription links, payment rights, message data, routes or connection settings.

The native client applies confirmed `system/light/dark/amoled` themes and marks
favorite account servers with a star. It preserves the currently selected
server and never connects automatically because of a Cloud change. Manual
profiles are not matched to account catalog identifiers. Accent, text size,
compact and reduce_motion are preserved in the document but not applied by this
native UI. The system theme follows the application/OS palette.

## Separate storage and recovery

The client generates a new 256-bit capability and saves it before the first
request in a separate `cloud.dpapi` envelope protected for the Windows user.
The proposed token's SHA-256 is sent using VPN authorization only to create the
approval request. Subsequent Cloud operations use only the Cloud bearer. The
record is bound to the exact VPN token digest and trusted origin. No server
endpoint accepts an arbitrary scope list.

On restart, a pending or revoking record is canceled before another request can
start. An active record is revalidated before settings apply. Account switch or
sign-out clears applied preferences, aborts stale callbacks and revokes the old
Cloud record. Unconfirmed revoke and failed local removal remain recoverable.
Unreadable DPAPI data blocks new authorization until the user reviews/revokes
the grant in the cabinet and explicitly removes the unusable local record.

Before a PUT, the draft and original revision are durably saved. Lost responses,
network errors and 409 preserve that draft, including across restart. Consent
is not restored automatically with a draft after restart. Edits that have not
yet been submitted with Save remain in process memory. Conflict resolution
requires either accepting the remote document or explicitly replacing it with
the local draft on the current revision. Known preferences unsupported by the
native UI remain unchanged.

Refresh occurs on recovery of the bound login, opening the Cloud dialog and
explicit refresh. Continuous background synchronization is not claimed. A web
revoke prevents all subsequent API access immediately; cached presentation can
remain until the next check. Previously downloaded preferences are not claimed
to be remotely erased instantaneously.

## Verification

`arivpn_cloud_test` is part of CTest. The strict document/editor tests cover
unknown secret fields, duplicate JSON keys/IDs, revision type, consent, conflicts
and preservation of unsupported fields. To exercise the actual Qt controller
over local TLS:

```bash
python3 client/tests/native_cloud_smoke.py /absolute/path/to/arivpn_cloud_test
```

The fixture checks distinct bearers, fixed routes, no cookies/redirects, lost
start/save responses, idempotent retry, durable draft recovery, pending process
death, cancel while starting, account switch, expiry, scope escalation,
malformed documents, vault failure, failed removal and untrusted TLS. It uses
only disposable local identities, never a production account.

Windows-only `arivpn_client_test` also checks the independent DPAPI Cloud file,
ciphertext, bounded payload, round-trip and removal that leaves VPN login intact.
Those branches are cross-compiled but need native execution. Linux Qt tests and
Windows cross-compilation do not establish DPAPI or device acceptance.

On Windows 10 and 11, accept all four themes, preserved server selection and
favorite markers; browser approval for the same owner; separate sync consent;
web pause/delete and conflict resolution; lost network responses; process kill
during start/PUT/revoke; account switch; web revoke; DPAPI round-trip/corruption
and restart. Ordinary proxy and experimental system-tunnel builds retain their
separate original acceptance gates.
