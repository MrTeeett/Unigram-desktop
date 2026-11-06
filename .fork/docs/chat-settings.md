# Chats settings native port

The source of truth is `../nx-shared/catalogs/nagram-chats.v1.json`. Run
`python3 ../nx-shared/tools/unigram_chats.py --check` from this repository to check generated copies.
Donor source hashes are recorded in `.fork/donor-chats.json`; the donor GPL-3.0 text is retained at `.fork/translation/COPYING`. Existing Telegram copyright and license notices remain intact.

The UI uses the native settings section, local preferences, validated choice IDs and the same translation preferences as the existing translator. `implemented` means the control has a runtime integration; it does not mean the following manual checks have passed.

Deleted/edit history, local bookmarks, history clearing and confirmed deletion of own group messages are connected; see [message-history.md](message-history.md). Automatic capture defaults to off. Message hiding remains deferred (P6-CHAT-001). Cloud speech recognition is deferred (P6-CHAT-002); the native Telegram provider remains the default. Local Whisper recognition is now connected; see [local-transcription.md](local-transcription.md). Its build/runtime acceptance is separate from the earlier Chats confirmation below. System sharing is Android-only; Desktop integration is queued as P6-CHAT-003. Recognition audio stays on-device in local mode; model downloads use pinned Hugging Face endpoints after confirmation.

## User confirmation and manual acceptance

On 2026-09-22 the user confirmed that the current changes work and authorized
committing them, after checking the client and reporting the build warnings.
The two warnings introduced by Unigram were fixed and the affected objects compiled
without warnings. Individual results for every extended scenario below were
not recorded.

The missing chat-list presence integration was added on 2026-09-22. Enable
`ShowOnlineStatus`: online uses the theme green, known last-seen <15 minutes
yellow, 15–30 orange, 30–60 red; no recent marker after an hour or for hidden
timestamps. Check setting off, selected rows, themes, TTL, stories, folders,
account changes and threshold transitions without scrolling (up to 30 seconds).
Targeted C++ compilation and `chat_presence_boundaries` pass. The user confirmed
the current fixes as described above. Workspace details: `../docs/PRESENCE_MARKERS_FIX.md`.

On 2026-09-22 the user confirmed that the no-author forwarding action now
appears in both the single-message and selected-message menus. Actual sending,
albums, cancellation and setting-off behavior remain to be checked.

- Enable `NoQuoteForward` and open the context menu for one message, then for selected messages. The action must appear next to native Forward, preselect hidden sender names, keep media captions and the exact selected IDs. Cover albums with grouping on/off, recipient cancellation (selection preserved), successful recipient choice (selection cleared), setting off and restricted messages. This path was corrected on 2026-09-22; previous builds do not validate the fix.
- Run those forwarding checks in both the main chat (`HistoryInner`, text and media menu branches) and a topic/replies view (`HistoryView::ListWidget`). The first fix covered only ListWidget; the screenshot report on 2026-09-22 exposed the missing main-chat integration. Both stacks now use `unigram/settings/chat_forward`.

- Open Unigram → Chats in Russian and English, light/dark themes, narrow window/large font. Verify long titles and descriptions, animated toggles, group ordering and disabled planned rows.
- Change choices and formatting order, reopen settings, restart the client and change accounts. Check that General and translation preferences remain intact; the shared Translate switch must agree with translator settings.
- Toggle chat/header controls, sticker size/time, backgrounds, reactions, previews, full profile description, recent/group/trending stickers and online indicators. Check incoming/outgoing messages, topics, channels, RTL and switching chats.
- Exercise each incoming/outgoing double-tap action and context menu with text, photo, GIF, video and albums. Repeat with protected, paid, view-once, deleted and unavailable media. Native restrictions must remain effective.
- Forward with a comment with the preference off/on, via share selection and compose draft. Cover albums, multiple destinations, scheduled/until-online delivery, rich messages, paid messages, slow mode, errors and retry. Separate sends are not an atomic transaction.
- Reply privately while the target has a draft or edit draft. Verify the reply references the original message and the destination draft stays usable.
- Copy a photo as a sticker and paste/send it; inspect the received message type. Copy a video/GIF frame; scan rotated, mirrored, non-ASCII, multiple and blank QR images. Close the viewer/window or change account while an operation is pending.
- Remove cached photo/document/video data and download it again. An explicitly saved/exported user file must survive. Active viewing/automatic downloading can refill the cache.
- Test moderation in the source and common groups with ban-only and delete-only rights, existing member restrictions, admins/owners, no rights, lost rights, duplicate pages, more than 100 results and partial API errors. Existing restrictions must not be removed.

## Validation boundaries

All compilation must use a verified OS-level process-tree memory limit of at most 4 GiB and one worker/job. Java heap limits alone do not meet this requirement.
The workspace report `../docs/CHAT_SETTINGS_VALIDATION.md` records actual results and outstanding checks. This file lists acceptance scenarios, not claims of having run them.

## Desktop differences

Common-group moderation uses the native single-selected-user dialog. The avatar ring uses visible online/last-seen data, without inferring hidden timestamps. Cache removal targets managed cache keys and in-memory data, not exported filesystem paths. Copy-frame currently handles a direct GIF/video view, not a nested album view. QR decoding supports UTF-8 with a Latin-1 fallback; arbitrary ECI encodings are not promised.

The QR reader vendors quirc at the pinned revision recorded in `Telegram/ThirdParty/unigram_quirc/UPSTREAM.json`, with its ISC license. Native `chat_qr_decoder` and `chat_text_entities` fixtures live in `.fork/tests/native` and must also be built under the 4 GiB limit.
