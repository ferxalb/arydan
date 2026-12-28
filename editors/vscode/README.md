# Erydan VS Code Extension

Minimal VS Code-compatible integration for `.ery` files (Classic and Edition 2026):

- Language recognition and indentation rules (`language-configuration.json`)
- TextMate syntax highlighting (`syntaxes/erydan.tmLanguage.json`)
- Code snippets (`snippets/erydan.json`)
- On-save diagnostics via `ery check <file> --diagnostics json`
- Document formatting via `ery fmt`

Zero npm dependencies are required. Project code is never executed automatically when opening a file, and CLI invocations (`ery check` and `ery fmt`) run only in trusted workspaces using argument vectors with `shell: false` and a bounded timeout.

## Local Use

Copy or symlink this directory into your editor's local extensions directory, or launch VS Code with `--extensionDevelopmentPath` pointing at this folder. Ensure `ery` is on `PATH` or configure `erydan.command`.
