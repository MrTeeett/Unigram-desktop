# Ghost mode — Desktop task, 14 October 2026

Task `ghost-mode-2026-10-14` implements Desktop account storage, settings, chat
exceptions and request enforcement. Cross-repository dependencies:
[shared state/sync](../../../nx-shared/docs/ghost-mode.md) and
[Android](../../../nx-android/.fork/docs/ghost-mode.md).

Open **Unigram → Ghost mode**. Right click an option to pin/unpin it; the main switch
preserves pinned values. Read-after-send has a separate switch and disclosure.
The chat menu → **Ghost mode** configures independent read/typing exceptions.
Existing exceptions are editable/removable from the main section. **Set up
synchronization** opens cloud settings. Enable automatic encrypted server sync
for the same account/profile on both devices. **Detailed sync settings → Ghost
mode** selects `ghost.State`, transferring options, pins and exceptions atomically.

The Unigram entry and chat action use the existing Nagram ghost artwork from Android
`drawable-xxhdpi/ghost.webp`, converted to Desktop's 24/48/72-pixel blue-channel
icon masks. `unigramGhostMenuIcon` uses the native theme foreground color.

Follow-up task `ghost-ui-2026-10-14` adds **Ghost mode** to the native side menu
between Settings and Night mode. Clicking toggles the main switch and preserves
pins; right clicking opens the ghost section. The switch and partial-state caption
follow the current account's local and synchronized changes. Incoming values update
the presentation without writing the setting back.

Chat and forum-topic titles show a small ghost after the name and native peer
badges, reserving space for elision. An accent ghost indicates an enabled mode;
partial settings or relevant chat exceptions dim it. Hover shows the account
state, this chat's exceptions and read-after-send behavior. The native paint
lifecycle clears its hit area during search, selection, reports and hidden titles;
geometry follows RTL, transitions and interface scaling. Related
[Android correction](../../../nx-android/.fork/docs/ghost-mode.md) and
[shared restart handling](../../../nx-shared/docs/ghost-mode.md) use this task ID.

Unread preservation now runs before native history/reply/sublist reads change
counts, read cursors, unread marks or notifications. It uses the same read/exception
policy as request interception. Server updates retain their native path. Confirmed
read-after-send responses call native `History::inboxRead`, which counts remaining
messages or refreshes the dialog if the local history is incomplete.

Sync pulls at startup and periodically even when the events connection is ready.
Local ghost edits queue an immediate cycle and now durably record their value and
version at the toggle; remote imports do not queue a local ghost edit. Task
`sync-durable-edits-2026-10-14` is described in
[durable local edits](../../../nx-shared/docs/sync-local-edits.md). A first
unobserved stored ghost value is deferred throughout pull and native rebasing, so a stale enabled value
cannot override a cloud disable merely because the local clock is larger.
No compilation or client build was run for this follow-up, as requested.

`ghost_requests.cpp` parses actual generated TL types before request registration.
It validates body byte lengths independently of padding, provides boxed typed
responses for suppressed reads/typing/story views, rewrites online status and
retains real view-count fetches with increment off. Content-read batches resolve
loaded nonchannel messages and send only IDs from excepted chats; unknown IDs
stay blocked. Outgoing messages remain byte identical. Successful immediate sends
can grant one read or delayed offline; scheduled sends cannot. Returned read pts
use ApiWrap's existing handler.

The MTP hook keeps request IDs, decoding, cancellation and handlers in the native
registry. Delayed work is session-guarded. Storage uses an account/backend key in
encrypted Core settings and existing journaled import/recovery. Invalid state
blocks privacy requests and disables read-after-send. Server/bot services observe
the account change stream, and open settings refresh on synchronized changes.

## Checks and manual acceptance

Task `ghost-desktop-compile-2026-10-14` fixes the Desktop build diagnostics in
`ghost_ui.cpp`: both account lookups use `Unigram::SettingsTransfer`, and
`styles/style_window.h` declares the native `mainMenuButton` style. The invalid
namespace had also produced secondary `operator|`/filter diagnostics. One Debug
build reproduced the errors with verified memory.max 4294967296, swap zero and
one job. After the fix, the user prohibited another build; static checks passed,
and post-fix compilation remains unverified.

`python3 -B .fork/tests/check_ghost_native.py` compiles the production policy and
SerializedRequest against the configured Debug TL schema/PCH and existing
base/crl objects, without building the full client. Checks cover actual reply
decoders, body bounds/padding, mixed batches, exceptions, presence/views and
unchanged immediate/scheduled sends. Use a verified process-tree cgroup <= 4 GiB,
swap zero, one compiler job. Integration sources need targeted compiler checks.

With updated Android/Desktop clients and automatic encrypted server sync, toggle
on Android while the Desktop section is open, then toggle off on Desktop. Repeat
with pins, partial options, read-after-send and both exception types. Check restart,
offline/reconnect, opt-out and a second account. Use an independent observer for
read/typing/story suppression, exceptions and presence after sends. Cancel
suppressed requests and end a session while a send is pending. Full client builds
and live two-client acceptance remain separate from native tests and syntax checks.

For the follow-up, leave the side menu/chat open while toggling on Android and
check live updates, pins and exceptions. Check long names, verified/Premium peers,
forum topics, narrow windows, RTL/scaling and search/selection/report transitions.
Read a chat without sending: counts and unread marks must remain across reopening.
Verify normal reads when off/excepted and confirmed read-after-send. Close one
client while enabled, disable on the other, reopen and verify the pulled state in
both directions. Also toggle during startup and test reconnect, opt-out and account
switching. These rendered checks require the user's updated builds.
