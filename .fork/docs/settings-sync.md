# Settings transfer and synchronization

> Verified on 2026-10-10 with Windows Qt6 Debug under CDB and a physical
> Android device under JDB. Both client builds and shared native conformance
> checks passed. Runtime coverage includes device enrollment, manual and automatic
> exchange in both directions, offline recovery, updates, forgetting/rejoining,
> VPS removal/reinstallation and restoration of working data and TLS keys.

`Telegram/SourceFiles/nx/contracts/nx_settings_sync.h` is the generated, pure
C++17 settings-transfer policy/value adapter. Its registry and golden cases
are copied under `.fork/contracts/settings-sync-*.v1.json`; the header is
registered in the existing NX CMake source list.

The v1 registry covers 243 canonical General/Chats/translator field IDs and
12 optional API-key slots. Native binding resolution joins the two
`showTranslate` UI entries. Wire enums have stable names and explicit stored
values; sticker size and retention choices are not UI indices. Known mappings
for device-only button fields never allow those fields through the value codec.
Absolute Desktop paths are never accepted as portable resource-profile IDs.

Sync defaults off and content encryption on. Each optional network/resource/
API-key field defaults off even after enabling its category. Network and API
values require payload encryption; TLS alone does not qualify. Local direction
and category gates are checked for send/receive/export/import. Never-transfer values
cannot bypass the policy through the value codec, and ordinary values cannot
contain secret slots. Empty secret updates do not implicitly delete keys.

`ProjectPreferences` validates a local selection independently per field.
It converts native values to wire IDs, or previews wire IDs as native values;
incoming network/resources remain separate from ordinary preferences.
Invalid selected values fail the batch without returning a partial result.
File import/export rules work while sync is disabled. The encrypted fact is
trusted outer-envelope metadata; this adapter does not perform cryptography.

This component does not access the OS vault, apply preferences, send network
requests, create devices or provision a server. Native file adapters, persistence
and UI live in the coordinator below; native server device control and transport are described below.
Historical foundation checks remain separate.

Run `python3 -B .fork/tests/check_settings_sync.py` for local snapshot checks.
Shared Python semantics and Java/C++ conformance are checked in `nx-shared`.
Native compilation must use a verified OS cgroup <= 4 GiB, swap 0 and one job;
the checker refuses to compile outside that limit. Full Desktop Debug/runtime
acceptance remains separate.

## Cloud settings entry point — 13 October 2026

The NX root opens a compact **Cloud settings** dialog: a native cloud header,
**Sync with cloud**, **Restore from cloud**, **Clear cloud data**, an
**Automatic sync** switch, a status footer and **Detailed sync settings**.
The detailed entry opens the existing Settings transfer page with encrypted
file export/import, category counts and individual field switches.

**Sync method** in that page offers **Telegram bot (default)** and **Own
server**. The local choice is scoped to the Telegram account and its
production/test environment; it is not a transferred setting. Selecting a
method pauses the other transport's automatic sending/receiving before saving
the choice. Its connection, stored password and remote data are retained.
Automatic work remains opt-in. The bot switch controls automatic saving;
automatic receiving and the check interval remain in **Bot settings**.
Manual sync/restore use the chosen transport's existing encrypted operations.
Restore opens the existing preview; ordinary fields are preselected and API
keys require individual approval.

**Clear cloud data** is always visible in red and requires confirmation.
For the bot it removes only NX's cloud namespace. For a server it uses the
existing owner-signed control update: advance `mode_epoch` while retaining the
key epoch, E2EE mode, owner and device membership. The server atomically removes
all preceding envelopes. Device credentials, keys and local app preferences
are retained; no server installation or database is removed.

Both clients accept a forward mode epoch only after verifying the pinned
owner's signature, unchanged account/profile/generation/key epoch and their own
writer membership. They discard the preceding synchronization cache, retain
local preferences and pause automatic work. The sealed checkpoint stores its
mode epoch so a restart cannot resurrect preceding envelopes. A pending signed
clear operation is persisted for an idempotent retry after a lost response.
Only the profile's main device has the owner key needed to request clearing.
The server daemon already supports this operation; no daemon rebuild is needed.

Enabling automatic server sync now performs its initial exchange itself when
the local checkpoint needs initialization or the selection changed. It first
publishes the selected local settings through the existing authenticated
exchange, then persists automatic enablement after success. Failure or cancel
leaves automatic work off. A manual sync click is not required beforehand.
Receiving a newer cleared epoch pauses the operation without republishing the
discarded copy; the user can explicitly sync or enable again.
The bot footer shows the real **Last check** time and result.

The source change is reviewed with static contract, resource and integration
checks. The user owns the new Android/Desktop builds and subsequent visual
acceptance. Check both themes and a narrow viewport: open from the root, enter
details, change the method and reopen the cloud dialog; cancel a first-use
password prompt; sync/restore one selected ordinary field; verify the preview,
automatic-switch state and confirmed bot/server clearing. Also enable automatic
server sync on a newly connected device without pressing manual Sync first.
New client compilation and runtime checks, and the server regression test with
compilation, are left to the user at their request.

## Field selection switches — 13 October 2026

Settings transfer groups fields by category and shows the selected/available
count next to each category. Open a category to switch individual settings on
or off. The direction chooser and category-mode control are removed. Selected
fields participate in both sending and receiving after their switch is edited;
unselected fields are excluded from sync and encrypted file transfer.

Short labels identify the setting without showing its current value. Rows use
the normal readable font and a toggle on the right. A long title wraps when it
cannot fit; the row grows and the toggle stays centered beside the title.

Existing local selections remain readable and are not changed by opening the
page. A field edit materializes the category's previous effective directions
before opening its internal gate, then saves the edited field as both/off.
Every other field retains its previous send/receive permissions. Selecting
one API key, network preference or resource cannot select its siblings.
Transport enablement, encryption and manual import approval remain separate.

Run `python3 -B .fork/tests/check_transfer_selection.py` inside a verified
MemoryMax <= 4 GiB / MemorySwapMax=0 cgroup. It checks all transferable fields,
both platform policies, legacy category/field modes, sibling preservation and
rejection of local/unsupported fields. The companion implementation is in
[nx-android](../../../nx-android/.fork/docs/settings-sync.md).

## Encrypted file core

`nx_settings_file.h` adds the shared binary `.nxsettings` codec, authenticated
import preview, merge/category replacement and the apply/recovery state machine.
The common C crypto target lives in `Telegram/ThirdParty/nx_settings_file` and
is linked by `Telegram/cmake/nx.cmake`. The pinned libsodium 1.0.22 source
archive, verified minisign signature, provenance and ISC license live under
`Telegram/ThirdParty/nx_sodium`.

Export through the snapshot/local-selection entry point. Import through
`ImportEncrypted`: raw `Decode` output cannot enter preview. Account ID and
test/production environment must match. Network/resources stay staged and are
refused by ordinary apply; secret previews are masked, absent keys are retained
and only explicitly approved fields are eligible for replacement.

The native `Store` must exclusively coordinate settings writers, persist an
encrypted checkpoint, suppress notifications during durable writes and recover
before settings consumers start. Those preference/vault adapters, journal and
UI are now connected in source below. Controlled-store fault tests establish state-machine
behavior; they do not establish Core::Settings/OS-vault crash durability.

`python3 -B .fork/tests/check_settings_file.py` checks the local engine and pinned
crypto snapshots. Shared native checks test actual AEAD/KDF on Linux, canonical
C++/Java payloads and encrypted round trips. Complete Desktop builds and
Windows/macOS linkage/runtime acceptance remain separate gates.

## Native file transfer

`settings_transfer_section` adds NX → Settings transfer with native file pickers,
separate password/confirmation, persistent category/field directions and
merge/replace previews. The approved subset excludes unchecked API-key rows by
default. Keys are masked; staged network/resource rows cannot apply ordinary
preferences. One background file/KDF job runs per process and callbacks are
guarded by the session controller's lifetime. General preferences are app-wide.

`settings_transfer` coordinates synchronous main-thread native setters, holds
back reactive changes and verifies settings writes/readback plus file/directory
sync before commit. OS-vault writes preserve other provider slots. Its private
journal uses an independent DeviceKey and AES-GCM, regardless of profile encryption.
The NXR1 checkpoint contains only supported ordinary/secret fields; a bounded
local sidecar preserves hidden native font/tabs/video/translation values for an
exact rollback. These local records never enter the exported file format.

Pending and committed records are purpose-authenticated separately; commit binds
the encrypted pending bytes by SHA-256. Each write/rollback durably invalidates
the marker before changing preferences. The latest encrypted checkpoint remains
until the next import, including after uncertain commit failures. Local startup
recovery runs before consumers; damaged/missing-key journals are preserved and
block startup. Reading existing records never creates a replacement key.
An unresolved apply/recovery failure exits the current Desktop process after
blocking settings writes; the next launch must complete recovery before consumers.

Full file-transfer acceptance is incomplete. Follow the
current file-slice acceptance checklist in [the plan](../../../docs/SETTINGS_SYNC_PLAN.md) after
building: encrypted round trips, stale/subset/per-key previews, unchanged staged
values, vault/disk failures and restart at every persistence boundary. Verify
rollback of a custom font, Default tab mode and native video quality; skip languages
remain unchanged, including an empty list. Linux/Windows/macOS native vault and crash durability remain runtime gates.

## Native server synchronization

The **Sync server** button in Settings transfer opens the native server screen.
The coordinator uses the shared `NxSyncClient` / `nx_sync_client.h` per-field
Lamport merge and the pinned libsodium sync crypto implementation. XChaCha20-
Poly1305 context 1 protects envelopes; context 2 wraps enrollment keys; context
3 protects the independent local checkpoint. Ed25519 owner/writer signatures
bind profile, generation, epochs, operation, revision/sequence and payload hash.
Root/owner/device/token/checkpoint keys remain in the native private vault.

Exchange starts off. Connect using QR or a five-minute server code and select
individual settings. Restore the server copy if desired, or enable automatic
sync directly: it performs the initial exchange and publishes selected local
values before enabling background work. Connecting alone does not upload local
defaults. A second device generates its own request, which
the main app approves; it receives a private, short-lived invitation and keeps
its own writer key/token. Enrollment operations are persisted before network
I/O so an exact retry preserves identity. Adding a device again renews an unused
invitation when no more than one minute remains. QR pairing uses this same
enrollment protocol.

The foreground coordinator maintains an authenticated SSE connection on the
configured pinned HTTPS port. Hints carry only a state cursor. A hint or
reconnect triggers an atomic state request and only changed envelopes are read,
verified and decrypted. Coalescing and backoff bound failed retries. Local edits
made during a request queue another cycle and are observed again before applying
remote values. Native import journals protect the apply; a baseline update
prevents sending received values back as local edits. Changed field policy or
an interrupted apply requires review again before automatic exchange.

**Ping** checks `/health`, TLS identity/readiness and total HTTPS request time.
It does not verify delivery of any setting. **Forget this device's connection**
removes its local sync keys/checkpoint, keeps app settings/server data and does
not revoke the server's token. Forgetting the main device loses its owner key;
restoring management requires a new profile. Invalid identity, authorization,
generation or epochs pause exchange instead of applying unverified data.

**Set up server over SSH** supports a password or identity file, a separate sudo
password, explicit or automatic sync port, and a default-on prohibition of 80/443.
It confirms/pins the SSH host key and downloads the matching CPU archive directly
on the VPS from `MrTeeett/nx-sync-server`. Stable is the default; **Use development
version** explicitly selects dev. A missing stable release never selects dev.
The VPS needs curl or wget, tar, gzip, sha256sum and trusted HTTPS CA certificates;
no compiler or local bundle picker is needed. Private SSH credentials are not
persisted or transferred as settings. The helper owns its systemd/firewall
objects and does not modify existing nginx or other services. Provider firewall
ingress may still require an administrator. The advanced online path is
`nx-sync-server/scripts/setup-online`; `scripts/setup` remains for offline CLI
bundles. Detailed commands are in `nx-sync-server/docs/OPERATIONS.md`.

Desktop resolves the system proxy for the VPS's SSH endpoint. System mode with
a direct route works; an actual proxy route is rejected rather than bypassed.
It prefers Ed25519 for the first host-key confirmation and finds an existing
pin among all returned keys on subsequent connections, regardless of keyscan
response order. A missing or changed pinned key still stops the connection.
Setup errors identify the failed stage and recognized authentication, routing,
release and memory failures without displaying remote stderr. Password fields
are cleared when an attempt starts; enter them again before retrying.

Before installer execution, **Cancel / Continue** explains that unsigned packages
cannot identify their author and administrator execution may compromise the VPS.
No publisher-key field is required for current unsigned releases. Present invalid
signatures remain rejected; target, expiry, sequence and hashes are still checked.
**Update sync server** opens SSH maintenance with manual updates, the same explicit
dev checkbox, opt-in automatic updates and an interval of 1–720 hours (default 24).
Saving an enabled automatic policy explicitly authorizes future unsigned packages
from that selected channel. Automatic updating defaults off. Root management runs
through SSH/local CLI and a separate owned timer, never through the public API.
Updates keep port, TLS key and data. Retained compatible schema-3 executables can
be restored on a failed health check or explicit rollback without restoring an old
SQLite snapshot. Legacy manifests without release metadata cannot roll back their
first upgrade; schema-1/2 executables cannot open a migrated schema-3 database.
Current protocol version 1 remains supported. These management commands
require compatible nx-syncctl release assets.
Bot transport, plaintext mode transitions, owner-transfer/revocation/key-rotation
screens and dedicated network/resource application remain future work.

The verified scenarios above do not cover every failure boundary. The
checklist below retains additional cases for vault/disk failures, lost replies,
account changes, hostile inputs and platform scheduling. Battery consumption
was not measured; the mobile review used source inspection and CPU/job proxies.

The pinned `Telegram/lib_ui` dependency uses the owned
[`MrTeeett/lib_ui`](https://github.com/MrTeeett/lib_ui) fork. Its checkbox
accessibility adapter supports the native Toggle action; the exact tested
revision is recorded by the submodule gitlink.

## QR enrollment without entering a server address

Both devices must already use the same Telegram account and environment.
On the new device, select **Connect this device by QR**. On the main Android
device, select **Scan QR — on the main device**, scan the screen and approve
the connection. The new device receives the server address, TLS pin and its
invitation automatically, then joins using the existing signed enrollment
protocol. Select settings to sync; restore the server copy first if its values
should replace the local settings before automatic exchange starts.

QR requests expire after five minutes and carry a fresh request ID and a
32-byte reply key. The invitation is encrypted with the existing AEAD using
separate QR associated data bound to the account, environment, device ID,
public key, request ID and expiry. A silent temporary Saved Messages message
carries only the encrypted reply. The receiver deletes its exact message ID;
the sender also persists that ID for expiry cleanup and restores cleanup after
restart. Closing the QR stops its listener and cancels an unfinished join.
There is no continuous pairing poll or additional rendezvous server.

When the main device has no camera or camera permission is denied, use
**No camera — manual code** and the existing request/invitation code flow.
Desktop owners can use **Add a device using a code**. Manual codes remain
compatible with the existing version-1 sync server; no server update is needed
for QR enrollment.

## SSH server removal and setup progress

Setup, update and removal keep one progress view throughout host-key approval,
release confirmation, preflight, execution and the final result. Cancelling or
leaving the view closes its transports safely.

**Remove the sync service from the VPS** uses the installed management helper
over SSH. A preview and explicit confirmation precede removal; the installation
identity and TLS pin are checked again before execution. Removal retains data
and TLS keys by default. The separate purge option also removes owned data,
keys and backups. Other VPS services are preserved. Retained installations can
be reinstalled with their existing device credentials; purge creates a fresh
database and TLS identity. Account ownership, audit and antirollback metadata
remain available for guarded reinstallation.

Issued removal pauses automatic exchange for the matching server independently
of the progress view's lifetime. Android also reconciles the returned switch
and status after leaving setup. Actual retained removal, full purge, reinstall,
cancel-after-issue and backup restoration were exercised on the test VPS.

## Additional acceptance and fault-injection coverage

1. Use the same Telegram account/environment on Android and Desktop. Start with
   exchange disabled and all optional fields off; connect by bootstrap/invitation.
   A mismatched account, wrong code/key/pin or expired code must change no settings.
2. Select ordinary fields and enable automatic exchange without first pressing
   manual Sync. Confirm initial publication and that cancel/failure leaves it off.
   Also restore a server copy before enabling. Change one ordinary setting on each
   app. Confirm two-way convergence and no unchecked API-key upload or remote echo.
3. Disconnect one app, edit both, reconnect and verify deterministic convergence.
   Edit during an active request; it must reach the next cycle. Drop an accepted
   write/enrollment response, retry and restart; no duplicate identity/write results.
4. Disable/re-enable a field, leave preview unchecked, or change selection after
   preview. Review again; unavailable/staged network/resource values stay unchanged.
   Approved secret edits and explicit deletions work without displaying key text.
5. Verify SSE arrival with both apps open, stream reconnection/fallback and no
   constant state requests while the stream is healthy and nothing changes.
   Test Android foreground/background transitions, Doze and OS-scheduled jobs.
6. Reset the server generation/revoke access, tamper with ciphertext/signatures,
   change SAN/SPKI or expire the certificate. Exchange pauses without applying data;
   a network outage retries with backoff. Forget/re-enroll uses a fresh identity.
7. Test vault/disk failures and terminate the client at checkpoint/apply/commit/ack
   boundaries. Recovery must complete before consumers or remain visibly blocked.
   Switch/logout accounts during requests; values must not apply to another account.
8. On a supported VPS, check host fingerprint, downloaded signature/target/expiry,
   manual/busy/automatic ports and the 80/443 checkbox. Cancel/reconnect SSH around
   each operation, inspect the owned journal, test provider ingress with Ping and
   confirm that existing nginx/SSH/firewall rules work before and after install.
9. With stable missing, observe an error and no automatic dev fallback. Enable dev
   explicitly. Check an unchanged release, a corrupted/expired/incompatible archive,
   changed automatic policy during download, configured intervals and disabling
   checks. Test a failed health check and explicit compatible rollback with newer
   settings/revocations still in SQLite. Existing services must remain available.

Desktop keeps one event stream while running for the active primary account.
Ordinary HTTPS follows the compatible selected SOCKS5/HTTP/system route. The
SSH wizard downloads on the VPS and requires system
`ssh`/`ssh-keyscan`; it currently refuses an active app/system proxy. Passwords
reach OpenSSH through a private user-only local socket/askpass helper, never
through process arguments, environment values or credential files.

The deleted-message archive uses the separate server-only, per-chat protocol
from [message-history.md](message-history.md#server-archive-synchronization--13-october-2026).
Its consent and local memory budget never travel as ordinary preferences; selecting
the bot disables archive exchange. Cloud clear also removes staged/committed
archives on the new schema-3 server.

## Account-wide server management

The first admitted account owns the installation on all its trusted enrolled
devices. Native server/account pages show the authenticated role, daemon version,
automatic-update policy, and connected accounts with their devices. The owner
can revoke an entire other account or all others. Returning requires a fresh
invitation and a fresh profile.

SSH credentials, portable private keys, and verified host fingerprints are retained
in the encrypted account store and shared only inside account-encrypted management
packets. They are excluded from settings exports and bot sync. Forget access removes
the local SSH record. Legacy installations with several profiles require explicit
owner confirmation over verified SSH. The daemon and downloaded update helpers
must support management; client builds alone do not update the installed server.
