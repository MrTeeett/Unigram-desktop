# Triage labels

These are GitHub issue labels. GitHub's open/closed issue state remains separate.

| Role | GitHub label | Meaning |
| --- | --- | --- |
| Needs triage | `needs-triage` | A maintainer must evaluate the task. |
| Needs information | `needs-info` | Requirements or evidence are missing. |
| Ready for agent | `ready-for-agent` | The task is specified and ready for an agent. |
| Ready for human | `ready-for-human` | The task requires human implementation. |
| Will not fix | `wontfix` | The task will not be implemented. |

Use the matching label when a skill names a workflow role. Labels record readiness;
applying one does not itself start an agent or create a commit.

## Initial label setup

The five names are configured here. Their existence in GitHub is still unverified:
the current connection does not expose repository label management, and local
GitHub CLI authentication is unavailable. Create only missing labels when an
authenticated label-management capability becomes available.
