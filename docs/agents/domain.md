# Domain documentation

This repository has a single domain documentation context:

- `GLOSSARY.md` at the repository root defines domain terms.
- `docs/adr/` records architectural decisions relevant to this repository.

Before exploring or changing domain behavior, read the glossary and relevant
ADRs if they exist. If they are absent, continue with the existing documentation
below. Create a glossary only when the first term is resolved; create an ADR
only for a consequential decision with real alternatives and lasting context.

Use the glossary's established terms in specifications, tickets, tests and code.
Surface conflicts with accepted ADRs before implementing a different decision.
Keep implementation plans and task progress outside the glossary.

## Existing sources

- `AGENTS.md` is the canonical repository guide; `REVIEW.md` defines C++ conventions.
- `.fork/docs/`, `.fork/features/` and `.fork/hooks.yml` describe fork behavior and ownership.
