# Changelog

## Unreleased

- Documentation only: README badges, quick start, architecture diagram,
  safety model, limits, and troubleshooting; a demo recording and
  transcript under `docs/`; examples and design notes brought in line
  with the code. No behavior changes.

## 1.0.0

- Scan folders by content and preview a copy plan without writes. One-way
  sync copies and updates from source, leaves destination-only files alone,
  and detects changes against its last-success record.
- Apply repeatable exclusions. On supported POSIX builds, explicitly opt in
  to copying ordinary regular-file permissions.
- Reconcile an ordered pair in both directions. Unresolved conflicts stop
  application; an opt-in preservation mode keeps both versions without
  choosing a winner. Explicit two-way deletes retain private recovery data.
- Stage replacements before publishing each file, keep a private operation
  journal, and resume interrupted syncs without intentionally reapplying
  file copies that already match.
- Record a sync for one later undo. Undo refuses changed affected paths or
  damaged recovery state instead of overwriting newer edits.

The [README](README.md) describes platform and safety limits. The
[examples](docs/EXAMPLES.md) use synthetic folders rather than real backups.
