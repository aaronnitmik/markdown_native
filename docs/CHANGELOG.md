# Changelog

## 0.6.11 — 2026-12-23

- Put the plugin DLL at the ZIP root for Notepad++ Plugins Admin. For manual installation, extract the archive into `plugins\MarkdownNative`.
- Check the DLLs and preview files in each ZIP before publishing.
- Packaging now lists the exact files in the Plugins Admin ZIP and rejects any explicit directory entries (GUP cannot decompress archives that contain them).
- Validated the full Plugins Admin flows live on Notepad++ 8.9.9.1 (x64 and x86): install and uninstall via GUP with SHA-256 verification, restart, and menu checks.

## 0.6.10 — 2026-12-23

- Fixed section boundaries in documents containing Cyrillic, emoji and other non-ASCII characters. Unchanged sections now keep their place when neighboring sections change.
- Fixed preview startup for paths that need URL encoding and prevented duplicate WebView2 initialization.
- Applied the Notepad++ theme at startup and corrected scroll mapping for empty sections.
- Restored automatic highlighting as the third state of the per-file toggle. Highlighting now handles embedded NUL characters and refreshes after Replace All.
- Refresh the preview on save for documents over 2 MiB. Diagnostic logging is off by default in Release builds.
- Blocked `data:` URLs in preview content.
- Added JavaScript tests to CTest and bundled the preview in the installable ZIP for x64 and x86.

## 0.6.9 — 2026-12-20

- Added **Ctrl+Alt+P** for Toggle Preview. Reassign it in the Notepad++ Shortcut Mapper.

## 0.6.8 — 2026-12-20

- Fixed a closed preview panel reopening when Notepad++ restarted.

## 0.6.7 — 2026-12-20

- Restored normal line spacing immediately after disabling Markdown highlighting.

## 0.6.6 — 2026-12-19

- Fixed **Ctrl+Alt+M** for Markdown content in files with other extensions.

## 0.6.5 — 2026-12-19

- Made preview independent of source highlighting. The preview can now render any active text buffer.
- Fixed automatic highlighting when opening Markdown files.

## 0.6.4 — 2026-12-19

- Fixed a crash when repeatedly toggling highlighting and corrected scrolling back to the top of a document.

## 0.6.3 — 2026-12-19

- Cleared stale preview content when opening empty documents and improved scroll alignment.

## 0.6.2 — 2026-12-19

- Fixed stale content after switching tabs and synchronized the menu checkmark with the restored panel.

## 0.6.1 — 2026-12-19

- Fixed highlighting on startup and section detection with Windows line endings.

## 0.6.0 — 2026-12-19

- Added section-based scrolling from editor to preview, a scroll sync toggle and persistent per-file settings.

## 0.5.0 — 2026-12-19

- Updated changed sections while typing and added preview timing diagnostics.

## 0.4.0 — 2026-12-19

- Added Markdown source highlighting in Scintilla and fixed WebView2 startup under Program Files.

## 0.3.0 — 2026-12-19

- Connected the markdown-it renderer to the docked WebView2 panel.

## 0.2.0 — 2026-12-18

- Added the Notepad++ plugin interface, docking support, section splitting and Windows builds.

## 0.1.0 — 2026-12-18

- Selected a StackEdit-based preview with Scintilla as the source editor.
