# NagramX-Privacy translator

Reference revision: `c67c50df153a6a07ac42190f4c32a8fc23268b8c`.
The translator is licensed under GPL version 3; see `COPYING` and the retained
per-file notices. Source provenance and dependency hashes are recorded in
`../donor-translation.json`. No other donor feature is imported.

The user requested donor UI, providers and behavior. This supersedes the
previous Unigram translation preview/grant workflow. Google is the donor default;
AI retries and its Google fallback are retained. The original foundation
network/telemetry contracts remain separate and unchanged.

Upstream source files contain registered integration hooks. Translator logic,
settings and strings live in Unigram-owned files. Verify the hook budgets when
rebasing an official client update, then run the translator checks and build.

Desktop translation feedback (2026-09-23):

- Keyless Google avoids the credential store entirely when preparing its
  request. DeepL and other credential-aware providers preload secrets on a
  worker, sharing one pending read between requests. Missing keys are cached;
  unavailable or invalid storage is retried after 30 seconds. An explicit
  secret save retries immediately. A late worker cannot replace newer values.
- Legacy keys remain readable without deleting their original records.
  Migration is persisted when a secret is explicitly saved; translating with
  no key no longer tries to create an empty vault record.
- Pending manual and automatic plain-message translations use a moving text
  highlight through the native text renderer and chat gradient. Paused or
  disabled animations use a static tint. Text selection and link ripples keep
  priority, and completion, failure and cancellation repaint the message.

DeepL follow-up (2026-09-24): the user confirmed the Google/loading fixes,
but reports roughly three seconds per new keyless DeepL message on Desktop
versus half a second on Android under the same network conditions. Desktop
now retains a hyphenated DeepL instance UUID for the process lifetime and
sends the complete request headers from the pinned Android translator 1.6.1.
Previously the instance UUID was regenerated without hyphens for every request
and seven headers were omitted. Configured-key requests keep their API routes
and authorization.

A standalone Qt 6.11.2 probe with synthetic text received valid HTTP 200 replies
in 1.224/1.011 seconds with the previous request format and 1.025/0.938 seconds
with the Android format. This does not reproduce or explain the reported
three-second client delay. The request contract fixtures were extended;
compilation and client runtime verification are left to the user as requested.

Runtime acceptance: test Google and DeepL without keys, both from a message
menu and from automatic chat translation. Include a slow/unavailable keyring,
provider errors, switching chats/providers during a request, text edits,
light/dark themes, RTL and formatted text. Confirm that the highlight stops
after completion/failure and that existing configured keys still work.
