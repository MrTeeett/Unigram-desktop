# Local Premium and message editors

Tracking: `LP-DESKTOP-01/02/03/04/06/09/10`; Android and the shared contract are linked in
[the implementation record](../../../nx-shared/docs/local-premium-implementation.md).

Open **Unigram settings → Premium**. The page owns self-profile appearance, emoji
status/expiry, name/profile colors and background emoji, available animated
avatars and optional hiding of sponsored inserts. Local appearance starts off;
expanded editing and the Unigram AI translator are separate switches initially on.
The existing Premium display settings have moved here from Chats, retaining
their original keys. The page links to provider settings, local speech-model
management. Speech settings now appear here in full. Status and colors are
chosen through the existing Telegram profile/settings controls. Sync selection
belongs to the common Settings transfer page.

The native expanded editor authors rich documents without a subscription.
Sending retains the upstream server-entitlement/conversion decision. AI Editor
in local mode only translates with the selected Unigram provider. Rich translation
works on a copy; URLs, media and structural metadata retain their existing
translation-helper semantics. Style/Fix tabs and generation are marked planned;
emojify and remote tone creation are unavailable in this mode. Closing or
changing a request invalidates its callbacks. Provider changes cancel the
current result. Switching the local AI option off restores upstream behavior.

The editor is labeled **Expanded editor (beta)** in settings. Markdown parsing
and table conversion are in beta.
With this option enabled, opening a plain Markdown draft or pasting
Markdown imports ordinary message formatting. Headings become bold paragraphs;
lists retain markers/indentation, links stay clickable, and quotes and fenced
code use the existing Telegram entities. Existing formatted source and code
are not reparsed. Review/edit the result before sending normally.

Plain narrow tables become a monospaced grid up to 36 character positions;
wide tables, uncertain Unicode cell widths, styled cells and tables within
quotes become labeled cards. Cell values and links are retained. Merged cells
use generic column labels; very long repeated headers become a single numbered
legend. Manual tables use the same conversion when choosing an ordinary text
message. The native Markdown importer, clipboard transactions and ordinary
message size limit remain in use. This does not auto-send or split messages.
Formatting runs on the device without an AI provider or sync-server update.
Paragraphs/sections keep a blank line between them; list items stay compact.
The same layout formatter is used for ordinary-editor import, conversion,
returning text to the composer and final ordinary sending. Blank lines inside
code are retained; paragraph spacing inside quotes does not create nested Pre
entities. The final formatted length is checked against the normal UTF-16 limit.

**Auto-convert without Premium** is an initially disabled editor option.
With local editing enabled and no official subscription, pressing Send converts
supported text/table blocks and continues sending without the Premium choice.
Uploads, media/unsupported blocks, ordinary length, scheduling and payment
checks retain their existing guards. This does not send on toggle or paste and
does not change the officially subscribed path. Appearance reset retains it;
it transfers in `premium.State` (bit 128), requiring updated clients.

`Unigram::Premium` stores encrypted account/environment-scoped values in the existing
local settings store. Render getters resolve overrides without modifying the
peer's server flags or serialized profile. Status/color setters return through
the local store before any corresponding Telegram mutation RPC. The atomic
`premium.State` field participates in the existing durable edit/import journals.
**Settings transfer → Premium** has separate switches for appearance,
all quick replies and all folders/pins/tags. Bot snapshots publish in v3 and read preserved v2/v1
snapshots if v3 is absent. Publishing keeps both old namespaces intact.

**Local quick replies** provides 32 named slots. Choose a reply in the input
field menu or send menu to insert text, review it and send normally. Templates
are edited under Premium and retained by an appearance reset. Each slot has its
own encrypted account/environment-scoped value and sync version; transferring
template text requires the single **Quick replies** opt-in. It updates all 32
field selections in one preference write without changing other choices.
Legacy partial selection remains intact and keeps the switch on; switching
off disables all templates and switching on again selects all. Clearing writes a new
empty value, preventing older server updates from resurrecting a cleared slot.

**Local folders, pins and tags** is independent of the appearance switch and
official subscription. The first activation copies the current folders and pins.
Use the native Telegram folder editor, chat pin menus, horizontal/vertical tabs
and drag gestures. There are 32 folder slots and up to 200 explicit included,
excluded or pinned peers per list. Tags are the native colored folder labels
shown beside chats, rather than Saved Messages tags.

The native **Chat tags** switch is also unlocked by the main Local Premium
switch when local folders are currently disabled. Changing it activates the
local folders/pins/tags mode through its existing initialization, then saves the
requested tag value locally. Disabling tags keeps that local mode active.
The native switch lock and explanation update for changes to the current
account's Unigram options and official subscription while the page is open.
`python3 -B .fork/tests/check_local_folder_tags.py` exercises the production
gates and routing with the real RPL library; run it under the verified 4 GiB limit.

Folder changes, colors/tags and pin operations use Unigram storage before Telegram
mutation RPCs. Invite-link creation is hidden for local folders. Mode changes
invalidate old editors/selection actions. Disabling restores the cached server
folder view and pins and requests fresh server data; if no server view has been
loaded in this session, private entries are removed while that read completes.
Private data remains stored separately. Unsupported Android secret-chat
references are retained in the shared value and never mapped to a Desktop chat.

## Runtime acceptance — pending

1. With a non-Premium account, enable the new settings and select status/expiry,
   name/profile colors and background emoji. Inspect the main menu, profile,
   chat headers, search and reply rendering. Disable/reset and restart. Verify
   another user's profile and the server profile on an ordinary client remain
   independent.
2. Switch/log out of accounts, test production/test scope isolation and expiration
   while a view is open. Check themes, interface scales and reduced animation.
3. Enable sponsored hiding while an insert is already visible, reopen the
   channel/bot, then turn it off. Check video avatars with power-saving enabled
   and with absent video files.
4. Open the expanded composer without Premium; author formatted text and table,
   media and other rich blocks, undo/redo and reopen drafts. Verify ordinary
   sends and the explicit conversion path for blocks requiring server Premium.
5. AI: translate plain/rich text, switch target language, dismiss mid-request,
   change provider and simulate failures. Apply and Send must use only a ready
   translation. Check AI shortcuts and captions as well as the rich editor.
   Style/Fix/generation must not send Telegram AI requests in local mode.
   Toggle the local AI/editor settings in another window with the composer
   open; its buttons must update without editing the text or restarting.
6. Run Android ↔ Desktop transfer using the bot and then the server. Cover
   disabling, reset, offline conflicts, restart before confirmation, invalid
   files and wrong accounts. Read v1 bot data, publish v3 and retain v1/v2; delete
   the Unigram copy and verify NagramX keys remain. Read v2 data and retain it after
   publishing v3 as well.
7. Check all speech settings under Premium, parent visibility and saved values;
   the group must be absent from Chats.
8. Edit/clear templates, insert at the caret or replace a selection and undo.
   Change chat/account while a picker is open. Verify per-slot sync opt-in,
   independent offline edits and stale updates after clearing a slot.
9. On free and officially subscribed accounts, create/edit/delete and reorder
   local folders; cover rules, exceptions, colors, emoji titles and multiple
   folder tags on a chat. Pin/unpin and drag in main, archive and folder lists,
   including more pins than the server permits. Verify that corresponding
   Telegram mutation RPCs are absent and another Telegram client is unchanged.
10. Restart offline; disable the mode while editors/menus are open and while
    server reads are pending. Private folder contents and pin order must not
    be published. Test both transports, independent folder edits, stale updates
    after deletion, account/backend isolation and preserving Android-only peers.
11. Keep the main Local Premium switch on and local folders off. Enable Chat
    tags from Telegram's native Folders page: there must be no purchase prompt
    or Telegram tag mutation RPC, and the local Unigram mode must become enabled.
    Disable/re-enable tags and reopen the page. Change Unigram options in another
    window and check that the native lock changes for this account only.
12. Paste the user's Markdown sales report before opening the editor and into
    an already open editor. Check bold headings, nested lists, strikethrough,
    clickable links, quote and literal fenced code. Verify the five-column
    report becomes cards retaining every value, and a small two-column table
    becomes an aligned grid. Repeat with clipboard HTML and manual tables,
    Unicode/emoji, styled cell links, long headers and paste into a code block.
    Undo/redo, reopen drafts and send with free and officially subscribed test
    accounts. Inspect the result in a normal Telegram client. Exercise narrow
    windows, font scales and the ordinary message size boundary; oversized or
    rejected Markdown must remain available for manual editing.
13. Inspect every paragraph gap in `nx-shared/vectors/message-report.v1.json`
    before/after reopening, conversion and sending. Toggle Auto-convert and send
    manual tables as a free user: on must send normally without a purchase
    prompt, off must keep the choice. Cover real Premium, editor-off state,
    pending uploads/media, ordinary size boundary, scheduled/paid messages,
    remote option changes and appearance reset.

The user confirmed the updated Android/Desktop builds compile successfully.
No rebuilt Desktop client has passed these scenarios yet. Shared native checks
and C++ type checks against the installed Qt headers passed under a verified
4 GiB cgroup limit with one worker. These do not replace a full client link
and runtime acceptance.

`python3 -B .fork/tests/check_message_formatting.py` first checks the editor
sources using their own configured target flags (`td_iv` for the widget,
`Telegram` for the session), then compiles the production formatter model with
real Qt/entity types under the verified 4 GiB cgroup. It tests tables, headings,
lists, cell links, UTF-16 offsets and source retention. The full report uses
the native Markdown importer and normal text-tag conversion; extracted native
Trim/Append/Split helpers verify blank lines and the ordinary-editor round trip.
The target check
reproduced the missing `settings_file_crypto.h` error before the fix.
The Unigram CMake hook attaches `unigram_settings_file_crypto` to `td_iv` after that
target is created, supplying its declared include path and dependencies.
Its final block collector is a test boundary; the complete native serializer
and UI remain in runtime
acceptance above. Shared table parity is checked in nx-shared.
