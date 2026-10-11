# Encrypted bot settings synchronization

Open **NX settings → Settings transfer → Sync through a bot**. This uses
`@NextAloneBot`'s Telegram Mini App CloudStorage, as NagramX does. NX pins the bot
user ID `1433866570` and uses the signed-in Telegram account; the bot is not
available on Telegram's test backend. No VPS, bot token or message to a chat is
needed. NX uses its own `nx_settings_v1` namespace and retains NagramX backups.

Set the same separate password, at least eight characters, on each device. An
existing copy must decrypt and match the current account before NX saves that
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
Field/category directions follow Settings transfer. Network/resources and every
API key default to off. Each API key needs individual export selection and import
approval. Login sessions, local passcodes, device keys, sync credentials and the
bot password are excluded. Network/resource imports remain staged.

Optional **Automatically save changes to bot** first publishes the selected
settings, then batches foreground changes to the active account with a five-second
debounce. It compares the selected plaintext projection in memory, so edits to
excluded fields do not cause a network operation. It does not poll for remote
changes or apply them automatically: use Restore and review on another device.
Several devices writing at once are not a per-field merge; the latest published
copy is authoritative. A changed cloud head during reading/publication asks for
a retry. Failed automatic work retries on a subsequent edit/foreground opportunity,
not a repeating background timer.

NX limits a copy to 225,000 encrypted bytes, at most 100 Base64 parts of 3,000
characters. Telegram permits 1,024 keys per user/bot and values up to 4,096
characters; other bot data consumes that shared quota. Uploads write a fresh
random generation and publish its small head last. Download checks strict counts,
lengths, canonical Base64, SHA-256 and an unchanged head before authenticated
decryption. Cancellation leaves the previous head intact until publication; if
the publication was already sent, it can still complete remotely. Cleanup of
owned abandoned/retired generations is recorded locally and runs with tracked
requests on a subsequent foreground operation; it never deletes the current head's
generation. Requests time out after 45 seconds, operations after five minutes.
Only one KDF runs at a time; cancel does not enqueue more expensive work.

**Delete copy from bot** disables local auto-save and removes only NX's cloud
keys, including abandoned parts, without requiring the password. Turn off
auto-save on other devices to prevent recreation. **Forget password on this
device** disables auto-save and removes only its stored password. App preferences,
NagramX data, VPS synchronization and other devices' password stores are retained.

Verified on Windows x64 Debug (Qt 6.11.1) and a Samsung SM-S938B/API 36 on
2026-10-11: encrypted exchange in both directions with one selected preference;
preview/cancel/apply; wrong-password rejection retaining the previous local
password; remembered passwords after restart; optional auto-save on both clients;
skipping an excluded Android field edit; deletion of a populated NX copy from
each client, including Android deletion without a stored password; and password
removal. Default snapshots contained no API keys. Android receive rejected a
missing part, an oversized declared file, an invalid part count, altered
authenticated ciphertext and another account without applying settings. Home
during Android upload cancelled the operation and retained a readable preceding
copy. Original test settings/selections and unconfigured bot password stores were
restored; no cloud test copy remains.

Additional acceptance scenarios: individually selected synthetic API-key import,
simultaneous writers, lost publication acknowledgements, quota exhaustion, long
offline recovery and logout/account changes during upload. These have not been
physically exercised in the above runtime run. macOS/Linux vault implementations
were source reviewed; the runtime platforms here are Windows and Android. The
separate Android review included a bounded idle CPU/job/wake-lock capture, which
does not measure battery consumption. Never log payloads or passwords.
