# Settings transfer and synchronization

## Server settings interactions — 19 October 2026

Forget closes its confirmation before removing local enrollment and no longer
opens a success dialog. Removal emits the state-change event so the open page
immediately drops the endpoint, role, version and update information. Ping
shows its elapsed milliseconds on the right of the existing row. Automatic
settings exchange and archive exchange use the same toggle component; successful
changes are silent, while failures stay on the server page. The page stays open
when automatic exchange is requested without a connection.

Acceptance after the owner's build: forget while server information is loading,
check that no confirmation remains underneath, try automatic exchange while
disconnected, reconnect, ping, and toggle both exchanges on and off with and
without network access. Check that failed enable attempts leave the toggle off.
Source checks passed; these UI changes have not been built or exercised in a
running client. Related work: [Android](../../../nx-android/.fork/docs/settings-sync.md).

> Verified on 2026-10-10 with Windows Qt6 Debug under CDB and a physical
> Android device under JDB. Both client builds and shared native conformance
> checks passed. Runtime coverage includes device enrollment, manual and automatic
> exchange in both directions, offline recovery, updates, forgetting/rejoining,
> VPS removal/reinstallation and restoration of working data and TLS keys.

`Telegram/SourceFiles/unigram/contracts/unigram_settings_sync.h` is the generated, pure
C++17 settings-transfer policy/value adapter. Its registry and golden cases
are copied under `.fork/contracts/settings-sync-*.v1.json`; the header is
registered in the existing Unigram CMake source list.

The v1 registry covers 244 canonical General/Chats/translator/ghost field IDs and
12 optional API-key slots. Native binding resolution joins the two
`showTranslate` UI entries. Wire enums have stable names and explicit stored
values; sticker size and retention choices are not UI indices. Known mappings
for device-only button fields never allow those fields through the value codec.
Absolute Desktop paths are never accepted as portable resource-profile IDs.

[Ghost mode](ghost-mode.md) is one atomic account field in its own default-shared
category. Options, pins and exceptions require encrypted transfer; automatic
sync services observe its edits alongside existing preferences.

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

The Unigram root opens a compact **Cloud settings** dialog: a native cloud header,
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
For the bot it removes only Unigram's cloud namespace. For a server it uses the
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

`unigram_settings_file.h` adds the shared binary `.nxsettings` codec, authenticated
import preview, merge/category replacement and the apply/recovery state machine.
The common C crypto target lives in `Telegram/ThirdParty/unigram_settings_file` and
is linked by `Telegram/cmake/unigram.cmake`. The pinned libsodium 1.0.22 source
archive, verified minisign signature, provenance and ISC license live under
`Telegram/ThirdParty/unigram_sodium`.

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

`settings_transfer_section` adds Unigram → Settings transfer with native file pickers,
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

### Recovering a missing local checkpoint — 16 October 2026

The OS-vault connection is scoped to the Telegram account, while synchronization
checkpoints live under the chosen data directory. A fresh data directory can
therefore retain the enrolled device keys without its last processed sequence.
An authenticated server now includes `resume.device_id` and that device's
committed `resume.head` in `/state`, from the same authorization transaction.
Desktop checks that hint against the heads list and restores an empty checkpoint
only after validating current signed membership and the complete signed,
account-bound, decryptable envelope. The existing verified heads list supports
older deployed servers too; manual checkpoint copying is not required.

The restored checkpoint retains review before native application and keeps
queued local edits. Known counters are never lowered; unresolved uploads and
unexpected advancement of an established checkpoint retain strict handling.
The next upload is newly signed with the recovered revision and a greater
sequence. `.fork/tests/native/sync_resume_tests.cpp` exercises production wire
verification, recovery, account/key isolation, tampering, queued edits and lost
acknowledgements. Server API/store tests cover authenticated recovery and CAS.

The **Sync server** button in Settings transfer opens the native server screen.
The coordinator uses the shared `UnigramSyncClient` / `unigram_sync_client.h` per-field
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

## QR-first device enrollment

The server page separates connection, synchronization, server administration and
local connection data. Both QR directions are normal enrollment actions. The
obsolete older-client screen and three-step raw device-code workflow are removed;
manual entry accepts the code from a current QR or an account invitation.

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

A changed TLS public key is reported as `tls_pin_mismatch`, including when a
fresh server installation replaces the pinned key. The HTTPS adapter still
rejects that peer before sending credentials; ordinary certificate renewal
with the same key retains trust. Verify a replacement key over trusted SSH.
Return to the existing encrypted profile through an enrolled-device invitation
or **Connect through VPS** with a configured root recovery copy. The VPS action
selects the group by the current Telegram account and never bootstraps a separate
profile when a recovery copy is missing.
Missing owner credentials after forgetting a connection produce a visible
authorization error, including after asynchronous SSH host-key confirmation.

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

## Durable local edits

Task `sync-durable-edits-2026-10-14` records local general/chat/translation key
changes, ghost toggles and approved manual imports immediately in an encrypted
account `.edits` queue. Typed local-key streams distinguish edits from native
server imports. Queue versions survive shutdown and are replayed unchanged
before pull and before native apply; older upload acknowledgements cannot erase
later edits. The checkpoint is flushed before clearing the queue. Ghost native
storage also flushes immediately when toggled.
See the [shared contract and acceptance cases](../../../nx-shared/docs/sync-local-edits.md)
and [Android implementation](../../../nx-android/.fork/docs/settings-sync.md).
No compilation or client build was run for this task, as requested.

## Automatic exchange responsiveness

Checkpoint loading, state observation, encoding, encryption and durable saves
for automatic settings/history exchange run on one serial worker. Native
snapshot/preview/apply and immediate local-edit journaling retain their main-thread
contracts. A mutex serializes checkpoint files with local journaling, and a
local-edit revision refresh prevents a captured snapshot from overwriting an
edit made during worker processing. Cancellation retains operation ownership
until the worker returns; disable/forget requests then complete before another
exchange can use those files. Unchanged snapshots parse field overrides once.

After rebuilding, repeat the same foreground idle/slow-scroll capture with Unigram
server synchronization enabled. Verify a healthy event stream has no repeating
two-second state requests, one remote change converges without callback echo,
and local edits during pull/upload keep their versions. Disable settings/history,
forget or switch account while a worker is saving; no stale continuation may
publish/apply or recreate a forgotten checkpoint. Exercise disk failure and
restart at save/queue-clear/upload-ack boundaries. These runtime checks remain
pending; source checks do not establish a measured improvement.


## Connecting another device of the same Telegram account

Use either direction from **Sync server**:

- On the enrolled device, choose **Show QR for a new device**. On the new phone,
  choose **Scan another device's QR**, then approve the new device on the enrolled
  client.
- On the new device, choose **Show this device's QR**. On the enrolled phone,
  choose **Scan a new device's QR** and approve it. The new device completes
  enrollment automatically; no reply code needs to be copied.

Desktop can **Read QR from an image**, using a file or clipboard image, in either
direction. PNG, JPEG, WebP and BMP are bounded to 16 MB and 16 megapixels; use one
QR per image. Without image access or a camera, **Enter QR or invitation code**
accepts the code copied from the other device's QR window. Scanning or entering a
code cannot silently replace an enrolled device's current server connection.

Use the same Telegram account and keep both clients open. QR and code expire
after five minutes; closing or pausing the waiting view cancels enrollment.
The enrolled-device confirmation shows the device and current server endpoint.
After connection, review server changes before enabling automatic sync if the
existing server copy should be restored. SSH credentials are not transferred.

**Invite another Telegram account** remains a separate administrator action and
gives that account its own encrypted profile. SSH setup/recovery, administration
rights, individual field selection and automatic-sync opt-in remain available.

The Desktop and Android implementations use the same `nxpair-offer1:` format.
It contains the account/environment, endpoint, profile/generation, an ephemeral
request ID, a 32-byte transport key and expiry. It never contains the server
authorization token, root encryption key or owner signing seed. The new device
creates its own existing `nxdevice1:` request and sends it encrypted as
`nxpair-request1:<offer-id>:<ciphertext>` through its own Saved Messages. The
receiver consumes one matching request, asks for explicit confirmation and uses
the existing signed AddDevice/join protocol and `nxpair-reply1:` response. The
server HTTP API and deployment do not change.

On Desktop, **Connect** closes the device confirmation before starting approval.
After dismissing the result, the sync settings are visible directly; the old
confirmation is no longer underneath. Rebuilt-client acceptance: approve via QR
and pasted pairing code, dismiss the success message, and verify no second close
is needed. Canceling the device confirmation must not start approval.

Offer AEAD binds account/environment, profile, generation, endpoint, request ID
and expiry under `NX-SYNC-QR-OFFER\0v1\0`. The request carries those target fields;
AddDevice checks them against the current protected connection before changing
membership. The new client checks the reply against the scanned offer. A closed,
expired or logged-out waiting session cannot continue. Only exact temporary
message IDs are deleted; sent requests and replies retain the existing durable
five-minute cleanup. No continuous pairing poll is introduced.

Related implementation: `../nx-desktop` (Qt settings and pairing),
`../nx-android` (Android settings and pairing). Both clients need rebuilding for
the updated controls. Live acceptance should cover both directions with PC and
Android, QR images and pasted codes, phone-to-phone scanning, cancellation,
expiry, wrong account/QR role, replay and a server switch during confirmation.
Do not perform these on a real
account automatically.


Local verification (no real accounts or network): build `unigram_sync_pairing_tests`
from the Desktop `.fork/tests/native` with `UNIGRAM_SYNC_CRYPTO_BUILD_DIR` pointing to
an existing native settings crypto build. Run it with a fixture output path as
its only argument. Then run Android `.fork/tests/check_sync_pairing.py` with
`JAVA_HOME`, the same `UNIGRAM_SYNC_CRYPTO_BUILD_DIR`, and `UNIGRAM_PAIRING_VECTORS` set to
that fixture. The script needs the existing Gradle Gson cache. Both steps must
run under a verified total 4 GiB cgroup, swap 0 and one compiler job. Tests use
real production pairing/wire code and JNI crypto; Android framework JSON/Base64,
Telegram transport and the existing HTTPS enrollment are replaced by local host
adapters. This checks transport/state transitions and Qt/Java cryptographic
interoperability, not camera rendering or live server enrollment.


## Root account recovery

Task `root-account-recovery-2026-10-19` adds **Connect and recover through VPS**
for both enrolled and fresh devices. Root SSH (including sudo) saves an
account-bound encrypted key copy on an enrolled device, or restores it and adds
a fresh device to the same signed group. It also grants account-wide server
administration without replacing an existing installation owner. The live TLS
SPKI pin is read through verified SSH; HTTPS certificate validation stays active.
New installations save their first copy after HTTPS bootstrap.

The copy contains group encryption/signing keys; enabling it explicitly trusts
VPS root to recover settings. The HTTPS daemon cannot read the wrapping secret.
A legacy group needs its first copy from an enrolled device; missing copies do
not create replacement profiles. Generation reset, owner-key/encryption-key
rotation requires refreshing the copy from a device holding the current keys.
Mode-epoch-only settings clearing adopts the current signed state. Root recovery
restores access to existing encrypted settings; use ordinary server review/import
to apply the selected fields. It does not publish fresh local defaults.

The pending fresh device/token/control are persisted in the native vault before
admission. Retried acknowledgements preserve its identity, and other enrolled
devices keep their tokens. Root grants use the additive `access.administrator`
role for native management and encrypted administration exchange. Enrolled
accounts can open the VPS action even before receiving a management role.

See [server protocol](../../../nx-sync-server/docs/PROTOCOL.md#root-account-recovery),
[trust decision](../../../nx-sync-server/docs/adr/0001-root-account-recovery.md),
and [Android](../../../nx-android/.fork/docs/settings-sync.md#root-account-recovery).
The native `sync_recovery` test exercises real crypto, restored settings,
account/environment isolation, tampering and retry. It emits synthetic
`recovery-vectors.json` for Android/JNI interoperability replay. These new tests
and the application were not compiled/run by the agent, per the user's request
to build themselves; real-device and VPS acceptance remains pending.
