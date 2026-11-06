# Message history

## Telegram 7.4 upgrade compatibility

The archive reader accepts the preceding reply-header constructor when its flags
use only the old fields. It retries once in a private copy, retains strict full
payload validation and never rewrites the encrypted archive. The network TL
parser remains the upstream version. `check_history_payload_native.py` tests the
production reader against the real generated Telegram schema, including current
and older replies, message identity and malformed payload rejection.

## Main chat and Saved Messages menu — 20 October 2026

The main chat menu now calls the same local-copy removal handler as the generic
history list, including **Saved Messages**. The archive action is added before
the regular-message guard because saved deleted copies use synthetic local IDs.
Text selection retains the action; whole-message multiselection keeps its native
menu. For an album, the action targets the clicked part rather than its leader.

The production-extracting `.fork/tests/check_history_context_menu.py` covers both
menu routes, selection states and album parts, with confirmation, original-ID
mapping, account/peer/record isolation and failed-write retention. Visual
acceptance needs a rebuilt client: right-click a deleted copy marked with a trash
icon in Saved Messages, choose **Remove local copy**, confirm, and verify it
disappears while other copies remain. Repeat with text selected and cancel once.

The native Windows host fixture passed with this route and failed at the missing
main-chat action against the preceding source. This is isolated archive/menu
validation; the full Desktop build and visual checks remain with the user.

## Local copy context actions — 18 October 2026

Right-click an inline saved deleted message and choose Remove local copy, also
when its text is selected. Whole-message multiselection keeps its native menu.
The confirmation removes the original server-ID snapshot only from this local
account/dialog archive; it sends no Telegram deletion request. Other messages,
revisions and bookmarks remain, and a failed write retains the snapshot.
The history viewer's text context menu also offers Remove from storage alongside
its usual copy actions. Confirmation and successful persistence keep the current
search/pagination/scroll; the existing visible remove link uses the same action.

Acceptance: `.fork/tests/check_history_context_menu.py` exercises text-selection
visibility, original-ID deletion, confirmation, archive serialization,
other account/dialog/record isolation and failed-write retention. Windows uses
the same extracted production functions and fixture under a monitored Job.

## Inline deletion history — 13 October 2026

The `deleted-inline-2026-10-13` task adds deleted snapshots to the ordinary chat
with a 🗑 marker beside the original time. Native text, entities, media references,
sender, date and outgoing/incoming layout are preserved. Telegram's normal
server deletion handling still runs; the archive is the source of the local copy.
Copies survive reopening and restart, and disappear when removed from storage,
expired, pruned or reset. A failed archive write cannot retain an unconfirmed copy.

**Messages to save** selects **All messages** (existing default) or **Incoming
only**. Incoming means messages from the interlocutor, independent of contact-list
membership. This controls subsequent capture; changing the mode does not erase
previously saved history. Saving itself remains off until explicitly enabled.

**History storage limit** accepts a whole number from 1 to 256 MB, default 16 MB
(1 MB = 1048576 bytes). It is the per-account encrypted archive budget shared by
deleted messages, revisions, observations where used, and bookmarks. It stays on
this device and is excluded from file transfer and cloud sync. Shrinking the
budget prunes old non-bookmark history. A limit that cannot fit the protected
bookmarks of a signed-in account is rejected without changing the preference.
Native media files remain in Telegram's separate cache.

Read-only copies cannot be edited, replied to, pinned, reacted to, deleted from
Telegram again or forwarded by their removed server ID. Copying text and opening
cached media remain available; the history viewer can remove the saved entry.

The native chat context menu also offers **Remove local copy** for an inline
deleted snapshot. It remains available when automatic saving is off and asks for
confirmation. Removal targets the original peer/message ID in this account's
encrypted archive; the synthetic display ID is never sent to Telegram. The
inline bubble disappears after a successful archive write. Failure keeps the
copy and reports the storage error. Other messages, edit revisions and bookmarks
are preserved. The RAM snapshot is discarded after the write succeeds. Text and
multi-message selection menus retain their usual actions.

`python3 -B .fork/tests/check_history_context_menu.py` exercises the production
menu route and action against the real archive codec, including confirmation,
original-ID mapping, account/peer isolation and failed writes. Run it with one
compiler in a verified 4 GiB cgroup with swap disabled. Visual acceptance remains
a separate rebuilt-client check; server archive restoration follows the local
removal policy documented below.

Cross-repository implementation and shared preference classification:
[Android](../../../nx-android/.fork/docs/message-history.md) and [nx-shared](../../../nx-shared/README.md).

Desktop recreates native client-side items with separate local IDs and keeps the
original message ID for ordering and display. Full history and topic slices reuse
the existing client-side item insertion path; copies do not add unread counts.

Source/catalog and transfer-policy checks run without compilation. Client builds,
host JVM/native archive tests and visual runtime acceptance remain with the user.
Extend acceptance with both capture modes, deleted albums, topic and migrated-chat
pages, a chat containing only deleted snapshots, narrowing the storage budget,
bookmark-protected limit rejection, restart, per-entry removal/reset and account
switch/logout while a page or archive write is pending.

## Server archive synchronization — 13 October 2026

The same `deleted-inline-2026-10-13` task adds an **off-by-default**, per-account
**Sync message archive** switch. Select **Own server** in cloud synchronization
and enable saving deleted messages before enabling it. With the bot selected,
the row is disabled and explains that it is available only through the server.
Switching to the bot cancels work and turns off archive authorization. The bot
never receives message snapshots or archive keys.

The server exchange uses the existing enrolled profile, pinned HTTPS transport,
root key and device signing key. It uploads chat snapshots separately. Only the
chat currently displayed in the active window/fragment is downloaded; other
chats' message contents are not fetched. Members' snapshots are merged by
chat/message ID, preserving any existing local copy and attachment paths.
Revisions and bookmarks remain local. Imported messages obey the receiving
client's capture mode, retention and memory budget. Changing those policies
allows a fresh read of an unchanged cloud snapshot for the open chat.

Each page is at most 768 KiB before encryption. The client encrypts it with the
shared profile root and the existing authenticated data cipher, under a separate
history AAD domain binding profile, device, generation, upload, opaque chat name,
epochs, sequence and part index. A writer-signed manifest authenticates ordered
ciphertext hashes and sizes. The server stages parts and atomically commits a
complete snapshot; interrupted uploads leave the previous copy readable. A
changed snapshot during download is retried. No plaintext staging file is made.

The real chat ID, sender, text, entities and native media metadata are inside
ciphertext. Server routing uses a 128-bit HMAC-SHA256 name derived from the profile
root, Telegram account, environment and canonical peer. The server sees grouping,
writer identities and sizes, but neither Telegram peer IDs nor message contents.
Current Android/Desktop network message TL is interoperable (layer 229); Android
local attachment-path tails are excluded from transfer. Actual media file bytes
remain in Telegram's ordinary cache and are not uploaded to this archive.

The local reset/removal controls act on this device. They do not propagate global
per-message tombstones: a later changed peer snapshot can restore that message.
Use the owner's **Clear cloud data** action to erase settings and all server
archive copies together, retaining enrolled devices and local archives. Signed
mode-epoch advancement rejects stale pending writes and pauses both automatic
settings exchange and archive authorization on updated clients. Expiry and quota
pruning of local history do not delete another device's cloud snapshot.

The server's configured profile quota includes archive ciphertext, signed
manifests, staged reservations, settings and invitation boxes. A quota rejection
leaves the previous cloud snapshot and local archive intact. Client storage limits
do not automatically change the server administrator's quota.

Implementation/protocol and checks: [server](../../../nx-sync-server/docs/PROTOCOL.md#message-history-archives),
[shared wire fixture](../../../nx-shared/vectors/message-history-server.v1.json).
A server built from the new schema-3 sources is required. Native/JVM and Go
regression tests are added but not run by the agent because builds belong to the
user. Python contract and SQL checks do not establish runtime acceptance.

Extend manual acceptance: opt-in on both clients; bot-disabled row and backend
switch during upload; upload on one client and lazy restore on the other; IDs
hidden in HTTP/database payloads; incomplete upload/restart/retry; quota failure;
cloud clear during pending work; changing the local budget/capture mode; account
switch/logout; and text, formatted text, albums, topics and unavailable media.

## Use

Open **Unigram → Chats → Message history** and enable **Save deleted messages**
and/or **Save edit history**. Both default to off. Menu visibility switches are
separate from saving. Received ordinary messages are observed while saving is
enabled so that deletions can be captured even after the message leaves memory.

The chat header menu offers **Deleted messages**, **Clear history** and,
in groups, **Delete my messages**. History opened inside a topic is filtered to
that topic. Clearing removes deletion and edit history for the entire chat and
its migrated group, and preserves bookmarks.

Enable **Add to bookmarks** in message menu items. A message's context menu then
saves its local snapshot; **Bookmarks** in the chat menu lists saved entries.
The list supports text/author search, pages of 50, selectable text, opening the
chat/original bookmark message, available media and removing individual entries.
**History** in the message menu displays previous versions when edit saving is
enabled. Deleted snapshots also appear in the native chat timeline. Media uses Telegram's
existing viewer.

**Delete my messages** searches the current group or topic, including a migrated
group, for the signed-in user's outgoing messages before the job starts.
Channel identities and anonymous posts are excluded. After irreversible-action
confirmation, batches of at most 100 are sent to Telegram. Local native removal
and PTS updates follow a successful server acknowledgment. Closing/canceling
the progress box cancels outstanding requests and stops further pages; a request
already accepted by Telegram cannot be undone. API errors stop the job and show
the completed count.

## Storage and limits

The client profile is additionally protected against copying without the original
OS vault/Keystore key. See [device-profile.md](device-profile.md) for key creation,
migration, backup exclusions and security limits.

- Each account has its own `unigram-history.db` next to its native cache. Versioned
  archive data, message IDs and dialog metadata are encrypted and authenticated
  using Telegram's native local storage key and encrypted descriptor format.
  The root key file now also requires a per-profile random key from the OS vault.
  Writes use `QSaveFile` with owner-only permissions and no direct-write fallback.
- Archive I/O, filtering and encryption run on a serial `crl::queue`. Message
  observations are batched for up to 300 ms/100 records. Session callbacks use
  native lifetime guards. Logout marks the old state inactive and queues removal
  after preceding work; a new session cannot reuse its pending state.
- Retention is 30 days by default, with 7, 30, 90 and 365 days available. Expiry
  and quotas are applied on reads and writes. The configured account budget is
  1–256 MiB, default 16 MiB, including observed messages. A separate decoder safety
  bound allows at most 65536 records. Individual
  native payloads are capped at 256 KiB. Oldest non-bookmark records are evicted
  first. Bookmarks do not expire by time; a bookmark-only full archive rejects
  further writes. Encryption adds a small fixed overhead.
- Saving off stops future persistent capture. Existing history remains viewable.
  A bounded RAM cache of received snapshots supports explicitly saved bookmarks
  when automatic saving is off. **Reset local history** removes all history and
  bookmarks for the account, including corrupt storage; future capture remains
  controlled by its switches.
- Scheduled, service, TTL, disappearing and view-once messages are excluded.
  Media files are references to the ordinary Telegram cache and are not copied
  into the archive. Viewing availability depends on that cache and Telegram.
  Recovery requires a snapshot saved locally or by another enrolled device.

The bounded whole-file archive replaces the donor's plaintext Room database;
it keeps metadata encrypted along with message content without a new DB library.
Version 1 validates account identity and rejects unsupported/corrupt data without
silently overwriting it. Donor DB import and message hiding remain deferred.
Revisions and bookmarks stay local. Deleted snapshots can use the explicitly enabled server archive.

## Source and verification

Behavior was inspected in local unpacked `NagramX-Privacy-dev`, including Ayu
capture/DAO/view code and Nagram delete-own/bookmark helpers. Exact source hashes
and attribution are in [donor-history.json](../donor-history.json). This is an Unigram
rewrite; the donor GPL-3.0 text remains at `.fork/translation/COPYING`.

The native `unigram_history_archive_tests` target checks restart serialization, owner
and topic separation, malformed data, revision deduplication, expiry and quotas.
Run it via `ctest -R '^history_archive$' --output-on-failure`. All compilation
must use a verified process-tree limit of at most 4 GiB, swap disabled and one
job. Actual compilation/test results and remaining manual checks are recorded
in the workspace `docs/MESSAGE_HISTORY_PORT.md`.

Manual acceptance on a signed-in test account is still required:

1. Check saving off/on with text, photo, video, documents and edits. Restart
   between reception and remote deletion, then view/search/page the history.
2. Cover private chats, groups, channels, topics and migration; add/remove
   bookmarks, open media and confirm individual revisions remain distinct.
3. Exercise retention/quotas, per-chat clear, full reset and corrupt archive
   recovery; bookmarks must survive chat clear and time expiry.
4. Switch accounts with colliding message IDs and close windows while reads or
   writes are pending. Logout/relogin to the same account must not revive work.
5. Delete own messages with more than 100 results, topic/migrated history,
   anonymous/channel posts, lost rights, cancellation and partial server errors.
   Messages sent after the job starts must survive.
6. Verify TTL/view-once/scheduled exclusions, unavailable media, narrow windows,
   large text and light/dark themes. No decrypted temporary file may be produced.

Compilation results reported before profile protection do not verify the new
profile integration. The user requested no further compilation.
