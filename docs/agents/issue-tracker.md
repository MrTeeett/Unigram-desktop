# Issue tracker: GitHub

Repository: `MrTeeett/Progect-NX-Desktop`.
Issues and specifications live at https://github.com/MrTeeett/Progect-NX-Desktop/issues.

## Operations

Use the connected GitHub tools for supported issue operations. An authenticated
`gh` CLI is the alternative for operations the connection does not expose.
Always pass the repository named above; a bare issue number belongs to it.
An explicit issue URL identifies its own repository.

- Fetch a ticket with its body, labels and comments before implementing it.
- Publish a specification as one issue; publish each implementation ticket as a separate issue.
- Use native sub-issues and blocking relationships when available. Otherwise record
  `Part of #<parent>` and `Blocked by: #<blocker>` in the issue body.
- Apply workflow labels using [triage-labels.md](triage-labels.md).

When using `gh`, write multiline content to a temporary file and pass
`--body-file`; preserve its actual newlines. For example:

```sh
gh issue view 123 --repo MrTeeett/Progect-NX-Desktop --json number,title,body,labels,comments
gh issue create --repo MrTeeett/Progect-NX-Desktop --title 'Task title' --body-file /tmp/issue-body.md
gh issue edit 123 --repo MrTeeett/Progect-NX-Desktop --add-label ready-for-agent
```

## Pull requests as a triage surface

**PRs as a request surface: no.** Review an explicitly requested PR normally.

## Availability

The connected GitHub plugin can access this repository. Repository label
creation is not exposed by the current connection, and an authenticated `gh`
CLI is not available locally. The label names are configured; their existence
on GitHub has not been verified. Complete label creation when that capability
is available, preserving labels that already exist.
