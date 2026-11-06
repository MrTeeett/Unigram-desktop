# Encrypted bot settings synchronization

Open **Unigram settings → Cloud settings**. The bot is selected by default.
**Detailed sync settings → Sync method** switches between the bot and your
own server; **Bot settings** contains the password, automatic receiving and
check interval controls. The main dialog offers sync, restore, confirmed
clearing, automatic saving and status without opening the detailed page.
Android also exposes the cloud dialog through the Unigram header icon; Desktop
exposes it through the root row and header menu. This uses
`@NextAloneBot`'s Telegram Mini App CloudStorage, as NagramX does. Unigram pins the bot
user ID `1433866570` and uses the signed-in Telegram account; the bot is not
available on Telegram's test backend. No VPS, bot token or message to a chat is
needed. Unigram writes new snapshots to `unigram_settings_v3` and retains NagramX backups.
If v3 is absent, updated clients try `unigram_settings_v2` and then `unigram_settings_v1`.
Publishing v3 retains both previous snapshots and their chunks for older clients.
Both updated clients are required to exchange Local Premium and quick replies.
Explicit deletion removes all three Unigram namespaces; ordinary cleanup only removes
retired v3 generations. Template texts are individual default-off selections in
Settings transfer → Premium.

Set the same separate password, at least eight characters, on each device. An
existing copy must decrypt and match the current account before Unigram saves that
password or replaces the copy. The password stays in account-scoped OS-protected
storage (Android Keystore; Desktop Windows Credential Manager, macOS Keychain or
Linux Secret Service). It is never uploaded. A forgotten password cannot be
recovered; deleting the cloud copy permits starting over. Encryption or vault
failure stops the operation; there is no plaintext fallback.

The payload is the existing interoperable `NXSET001` encrypted settings file:
Argon2id derives the password key and XChaCha20-Poly1305 authenticates the header
and ciphertext. **Send settings to bot** replaces one account's encrypted copy.
**Restore settings from bot** decrypts it and opens the existing import preview;
only explicitly approved changes are applied through its recovery journal.
Select individual fields with the switches in Settings transfer. Network/resources and every
API key default to off. Each API key needs individual export selection and import
approval. Login sessions, local passcodes, device keys, sync credentials and the
bot password are excluded. Network/resource imports remain staged.

Optional **Automatically save changes to bot** first publishes the selected
settings, then batches edits to the active account with a five-second foreground
debounce. A persisted fingerprint of the selected outgoing projection skips edits
to excluded or receive-only fields. Pending changes can also upload during a
scheduled check. **Automatically receive changes** is a separate explicit opt-in:
only ordinary selected preferences apply automatically through the existing
authenticated preview/recovery journal. API keys, network and resources still
require manual Restore and approval. The same password-encrypted file format is
used for automatic and manual exchange; no plaintext fallback is introduced.

**Check interval** is local to each device/account: 15–1,440 minutes, default 30.
The panel shows the last check time and result. Opening Unigram can check earlier, with
a one-minute cooldown and the same persisted retry limit. Windows checks while Unigram
is running, including in the tray. Android uses the existing system JobScheduler
job, shared with VPS work; background exchange follows the selected active
Telegram account and its local due guard. The bot job is
persisted across reboots and requires network and sufficient battery. Bot work
also skips power-saving mode or a low battery when sharing the VPS job. There is
no added alarm, foreground service, custom wake lock or idle background Handler
polling. The chosen interval is a target, not a deadline: Android sleep, Doze,
quotas, network and battery constraints can postpone it. A system restriction
on Unigram background work blocks jobs even while charging; the Android panel shows
this condition and points to the system app settings. Force-stopping the app
prevents background execution until it is opened again.

Steady-state remote checks read the small head. A persisted unchanged head skips
all parts, password derivation and import. Bot resolution and tracked generation
cleanup may add requests when needed. A changed head downloads and authenticates
the copy once. A separate persisted fingerprint also includes receive-only fields
to protect unsent local edits after restart. If ordinary incoming changes would
overwrite local edits made since the last synchronized baseline, automatic work
stops with a conflict result: use Restore to review/apply, or Send to deliberately
publish the local copy. Repeated failed/conflicting head plus local fingerprint
skips expensive decryption until something changes or a manual action resolves
it. Successful automatic import rebases fingerprints before queued change events,
avoiding an automatic upload echo. Failed checks back off up to one day and honor
Telegram's FLOOD_WAIT duration; cancellation does not impose an error backoff.

The latest published copy remains authoritative; this is not a per-field merge or
an atomic compare-and-swap cloud service. Two writers can publish concurrently.
A changed cloud head detected during reading/publication asks for a retry.

Unigram limits a copy to 225,000 encrypted bytes, at most 100 Base64 parts of 3,000
characters. Telegram permits 1,024 keys per user/bot and values up to 4,096
characters; other bot data consumes that shared quota. Uploads write a fresh
random generation and publish its small head last. Download checks strict counts,
lengths, canonical Base64, SHA-256 and an unchanged head before authenticated
decryption. Cancellation leaves the previous head intact until publication; if
the publication was already sent, it can still complete remotely. Cleanup of
owned abandoned/retired generations is recorded locally and runs with tracked
requests on a subsequent owned operation; it never deletes the current head's
generation. Requests time out after 45 seconds, foreground operations after five
minutes and Android background operations after two minutes. While an actual
background RPC is outstanding, Unigram renews Telegram's partial network window at
eight-second intervals. Reply, cancel and job stop remove that renewal; it does
not run during password derivation or idle. Telegram retains its normal shared
network sleep policy after the last renewal. This permits cold connection
recovery without keeping a permanent connection for bot polling. Only one KDF
runs at a time; cancel does not enqueue more expensive work.

**Delete copy from bot** disables local automatic sending/receiving and removes only Unigram's cloud
keys, including abandoned parts, without requiring the password. Turn off
auto-save on other devices to prevent recreation. **Forget password on this
device** disables automatic sending/receiving and removes only its stored password. App preferences,
NagramX data, VPS synchronization and other devices' password stores are retained.

Verified on Windows x64 Debug (Qt 6.11.1) and a Samsung SM-S938B/API 36 on
2026-10-11: encrypted exchange in both directions with one selected preference;
preview/cancel/apply; wrong-password rejection retaining the previous local
password; remembered passwords after restart; optional auto-save on both clients;
skipping an excluded Android field edit; deletion of a populated Unigram copy from
each client, including Android deletion without a stored password; and password
removal. Default snapshots contained no API keys. Android receive rejected a
missing part, an oversized declared file, an invalid part count, altered
authenticated ciphertext and another account without applying settings. Home
during Android upload cancelled the operation and retained a readable preceding
copy. Original test settings/selections and unconfigured bot password stores were
restored; no cloud test copy remains.

Automatic-sync follow-up verified on the same Windows and physical Android
targets on 2026-10-11/12: interval 14 rejected, custom intervals 45 on Windows
and 37 on Android persisted; phone auto-save reached Windows automatically,
and Windows changes reached Android on opening and through the real system
job while Home was active. With the app process absent and background work
temporarily allowed, the final APK also received a changed preference before
the activity was opened, confirmed by the persisted check timestamp. Android
unchanged-head and cached-conflict checks read only the head, without another
KDF. Conflicting local edits remained intact; cancel/reopen/manual apply
worked. An unrelated local edit made during manual preview remained pending
and was automatically uploaded after applying the selected remote field.
Actual snapshots used only one or two ordinary fields and no API keys.
Long or repeated JDB attachments on this Android 16 device exposed a baseline
ART/JDWP class-tagging deadlock; brief loaded-screen probes and fresh normal
processes were used, with background jobs running without an attached debugger.
The earlier ten-second cold RPC timeout was replaced by the bounded partial
network renewal above. The system background restriction was separately
identified rather than treated as a server or password failure.

After the follow-up, native Delete/Forget removed the test cloud copy and both
stored test passwords. Fresh original sealed settings/selections were restored
and checked after restart; both automatic modes are off and the original
30-minute default is shown. The original Android background restriction was
restored and its warning verified. Private probes, debugger forwarding and
test password files were removed; both apps were left running normally.

Additional acceptance scenarios: individually selected synthetic API-key import,
simultaneous writers, lost publication acknowledgements, quota exhaustion, long
offline recovery and logout/account changes during upload. These have not been
physically exercised in the above runtime run. macOS/Linux vault implementations
were source reviewed; the runtime platforms here are Windows and Android. The
separate Android review included a bounded idle CPU/job/wake-lock capture, which
does not measure battery consumption. Never log payloads or passwords.
