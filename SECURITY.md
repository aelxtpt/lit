# Security Policy

OIT interacts with privileged operating-system APIs and can perform administrative actions.
Security reports are taken seriously.

## Reporting

Report security issues through GitHub's private vulnerability reporting when it
is enabled for the repository. If that is unavailable, open a minimal public
issue that asks for a private contact channel without disclosing exploit
details.

Please include:

- Affected version or commit.
- Distribution and kernel version.
- Whether OIT was running as root/admin or unprivileged.
- Steps to reproduce.
- Expected and observed behavior.

## Scope

Security-sensitive areas include Polkit elevation, process actions, service
management, startup entry edits, eBPF collectors, and parsing of privileged
system files.
