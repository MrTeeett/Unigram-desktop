# NagramX-Privacy translator

Reference revision: `c67c50df153a6a07ac42190f4c32a8fc23268b8c`.
The translator is licensed under GPL version 3; see `COPYING` and the retained
per-file notices. Source provenance and dependency hashes are recorded in
`../donor-translation.json`. No other donor feature is imported.

The user requested donor UI, providers and behavior. This supersedes the
previous NX translation preview/grant workflow. Google is the donor default;
AI retries and its Google fallback are retained. The original foundation
network/telemetry contracts remain separate and unchanged.

Upstream source files contain registered integration hooks. Translator logic,
settings and strings live in NX-owned files. Verify the hook budgets when
rebasing an official client update, then run the translator checks and build.
