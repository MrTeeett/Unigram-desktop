# Local message history

## Use

Open **NX → Chats → Local message history** and enable **Save deleted messages**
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
enabled. The standalone history viewer does not insert deleted messages into
the native chat timeline. Media uses Telegram's existing viewer.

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

- Each account has its own `nx-history.db` next to its native cache. Versioned
  archive data, message IDs and dialog metadata are encrypted and authenticated
  using Telegram's native local storage key and encrypted descriptor format.
  The root key file now also requires a per-profile random key from the OS vault.
  Writes use `QSaveFile` with owner-only permissions and no direct-write fallback.
- Archive I/O, filtering and encryption run on a serial `crl::queue`. Message
  observations are batched for up to 300 ms/100 records. Session callbacks use
  native lifetime guards. Logout marks the old state inactive and queues removal
  after preceding work; a new session cannot reuse its pending state.
- Retention is 30 days by default, with 7, 30, 90 and 365 days available. Expiry
  and quotas are applied on reads and writes. The account quota is 4096 records
  and 16 MiB of serialized archive data, including observed messages. Individual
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
  This feature cannot recover messages the device never received or saved.

The bounded whole-file archive replaces the donor's plaintext Room database;
it keeps metadata encrypted along with message content without a new DB library.
Version 1 validates account identity and rejects unsupported/corrupt data without
silently overwriting it. Donor DB import and message hiding remain deferred.
History and bookmarks are device-local; they are not exported or synchronized.

## Source and verification

Behavior was inspected in local unpacked `NagramX-Privacy-dev`, including Ayu
capture/DAO/view code and Nagram delete-own/bookmark helpers. Exact source hashes
and attribution are in [donor-history.json](../donor-history.json). This is an NX
rewrite; the donor GPL-3.0 text remains at `.fork/translation/COPYING`.

The native `nx_history_archive_tests` target checks restart serialization, owner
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
