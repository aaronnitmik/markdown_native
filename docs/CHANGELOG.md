# Changelog

## Unreleased

- Added: the preview panel is now the full §10 StackEdit layout. A vertical ButtonBar (26 px, left edge) carries the six panel toggles plus Export HTML and Print with vector GDI+ icons (panel toggle, reader mode, focus mode, scroll sync, status bar, TOC; 24×24 design grid, 1.8 px stroke, anti-aliased) — toggled buttons show the accent tint with a colored icon, hover shows a neutral fill, a hairline separates the bar from the preview, and the bar scrolls its overflow (wheel with fractional-delta carry) with keyboard navigation (arrows/Home/End/Enter) and per-button tooltips. The preview typography follows the StackEdit design tokens (18 px base, 17/16 px below 1100/950 px, heading scale 2em/1.5em/1.17em). A status bar strip (20 px, bottom) shows `Markdown [selection]: bytes, words, lines, Ln/Col` and `HTML [selection]: characters, words, paragraphs` (preview DOM statistics from the same `sectionsChanged` payload; `[selection]` variants for both sides, Segoe UI tabular figures). A TOC panel (220 px, right) lists the document headings with level indentation, bold level-1, hover highlight and a scroll-spy active row fed by the preview's `activeHeading` (the active TOC row is accent-tinted); clicking a TOC entry scrolls the editor to the heading and the preview to its anchor. The plugin also installs its own toolbar icon on the Notepad++ toolbar (`NPPN_TBMODIFICATION`, `NPPM_ADDTOOLBARICON_FORDARKMODE` with light and dark HICONs) as the return path when the panel and its ButtonBar are closed together.
- Fixed: editor caret/selection moves now update the status bar statistics (previously only typing did — caret moves produce no `SCN_MODIFIED` and N++ does not forward `SCN_UPDATEUI` to plugins; the 16 ms pipeline timer now watches `SCI_GETSELECTIONSTART/END/CURRENTPOS` alongside the existing scroll polling).

- Fixed: the reader-mode window's minimum drag size is DPI-scaled (320x240 was raw pixels, shrinking the window to a 160x120-logical sliver at 200% DPI).
- Fixed: the button bar's `WM_GETOBJECT` no longer references `UiaRootObjectId` (undefined in the pinned SDK headers — the literal `-25` is the documented value); screen readers fall back to the tooltips, which now match the menu item names exactly ("Status Bar", "Table of Contents" instead of "Toggle …").
- Fixed: the button bar's paint path no longer creates and deletes pens/brushes on every repaint (hover moves repaint ~60/s); they are cached per theme and destroyed on theme flip. The TOC panel's wheel handling and the button bar accumulate high-resolution wheel deltas (`remainder / WHEEL_DELTA` with carry), so precision touchpads that send fractional deltas no longer lose motion. Dead `retargetTocSourceLines` removed (the public refresh hook was an empty stub).
- Fixed: long source lines (>100 columns, 19 sites) wrapped to the project's style limit across `src/` (section split, settings store, WebView2 controller, table format, HTML-to-Markdown, URL safety, external launch, content pipeline, string utils).
- Internal: verified the full pipeline live on Notepad++ 8.9.9.1 (x64, Release, deployed to Program Files): render budget `renderMs=8 rttMs=9` on a 100-byte test document (WYSIWYG §2 ≤ 100 ms), incremental typing re-render `renderMs=1`, TOC with pandoc slugs, bidirectional scroll sync init, GDI/USER handle counts stable across scrolling and typing bursts (330→335→333, no leak).

- Changed: plugin menu items renamed for clarity (owner requirement; naming reviewed with two UX subagents — DeepSeek-v4.1-Flash and Ergo): *Toggle Preview* → **Show Preview Panel**, *Enable for Current File* → **Highlight Markdown in This File** (it controls the source highlighting, not the preview), *Synchronize Scrolling* → **Synchronized Scrolling**, *Paste as Markdown* → **Paste HTML as Markdown**, *Auto-show Preview* → **Show Preview Automatically**, *Format Table* → **Format Markdown Table**, *Export HTML...* → **Export as HTML...**, *Print...* → **Print Rendered Document...**, *Heading Folding* → **Fold by Headings**, *Smooth Scrolling* → **Smooth Scrolling in Preview**. Shortcuts, commands and checkmark semantics are unchanged; README command table updated to list every menu item.

- Added: smooth wheel scrolling in the preview panel (menu *Plugins → MarkdownNative → Smooth Scrolling*, default on). Implemented with the Chromium `--enable-smooth-scrolling` browser switch passed via WebView2 environment options; since browser switches are fixed at environment creation, toggling the menu item restarts the preview webview in place (the panel keeps its docking state, and the current document is re-rendered automatically). The scroll-sync contract (§5: instant `window.scrollTo` + animation only from user wheel input) is unchanged.
- Fixed: a UTF-8-codepage buffer containing invalid UTF-8 byte sequences (e.g. pasted raw bytes in a `65001` buffer, or a system with a UTF-8 ANSI code page) no longer reaches the preview. The lenient `utf8ToWide` fallback turned each invalid byte into U+FFFD (3 UTF-8 bytes), drifting every protocol offset by 2 bytes per bad byte — a task-list checkbox click could edit the WRONG marker (verified live: clicking the first checkbox flipped the second). The pipeline now gates on strict UTF-8 validity (`utils::isValidUtf8`, shared with the paste command) and shows the encoding notice instead; `Paste as Markdown` last-resort raw bytes stay gated too.
- Fixed: Export HTML and Print refuse non-renderable buffers. The active buffer is checked against the pipeline's encoding gates before the save dialog opens; previously a deferred print flag could survive the notice state and fire on the NEXT render of any other buffer, and an export would write the notice text as a standalone "document". The preview core also refuses to export while a notice is visible.
- Fixed: `scripts/dev_install.ps1` no longer nests the preview bundle as `preview\preview\...` when the destination `preview` directory already exists (Copy-Item of a directory into an existing folder copies the directory itself, leaving stale files in place).
- Fixed: non-UTF-8 documents no longer render mojibake in the preview. The C++ side now checks `SCI_GETCODEPAGE` before reading a buffer; a non-UTF-8 buffer renders a "This document is not UTF-8 encoded" notice in the preview instead (with the conversion instructions), while `Paste as Markdown` converts clipboard bytes through `codePageToUtf8`. Document offsets stay in source coordinates, so task-list checkbox clicks remain exact.
- Fixed: preview WebView2 failure handling (runtime missing, environment creation failure, process crash). A single `notifyWebviewFailed` channel replaces the ad-hoc paths; failed initializations are retried per WebView2 generation (a controller created after a failure is no longer rejected by an old-generation guard); `ContentPipeline` receives a `contentPipelineOnWebviewFailed` callback and re-pushes the current document when the controller comes back; `ProcessFailed` is fatal only for browser/render process exits, so transient GPU failures no longer kill the panel. The non-UTF-8 and large-document notice gates reset when the webview dies, so the recovered panel re-shows its notice instead of staying blank until the next edit.
- Fixed: heading anchor ids are generated through a reserved-id set instead of per-slug counters. A full render of `# Dup / # Dup / # Dup 1` used to emit the duplicate id `dup-1` twice, and incremental edits could collide with or jitter stable ids (`# Chapter` + `# Chapter 1` both mapped to `chapter-1` after an edit). Uniqueness now holds in every edit-position scenario (edit first/middle/last, delete, rename, insert) and unchanged heading ids stay stable across incremental renders; renumbering matches a full re-render.
- Added: GFM tables render with StackEdit table semantics — `div.table-wrapper` wrapper with horizontal scrolling and `align` attributes translated from the `text-align` marker styles (sanitizer-safe, exported standalone HTML keeps both).
- Fixed: the preview notice channel. `showNotice` host→preview messages (used by the non-UTF-8 notice) are now a first-class message type with a dedicated `div.mdn-notice` element; a notice cancels pending renders and cannot be displaced by a stale in-flight render, and the section list plus statistics are no longer emitted for notice documents.
- Fixed: the preview went permanently silent on documents with task lists (checkbox lists). The markdown-it task-list core rule referenced a bare `env` variable that does not exist in a core rule (the render env is `state.env`), so rendering any task-list section threw `env is not defined` — no `sectionsChanged` was ever posted and the panel appeared dead while ctest stayed green (no golden case rendered a task list). Regression coverage: `preview/test/cases/tasklist.md` golden output for all four presets.
- Changed: host→preview messages are sent with `PostWebMessageAsString` instead of `PostWebMessageAsJson`; `decodeHostMessage` now accepts both parsed objects and JSON strings. (In the live environment the AsJson variant never delivered to the page while page→host `postMessage` worked; string transport was verified end-to-end both ways.)
- Added: render failures in the preview core are reported to the host (`renderError` message) and logged at ERROR level — a silent exception in the render pipeline no longer looks like a dead preview with no diagnostic trail.
- Added: Auto-show Preview setting and menu toggle (backlog P1.3). When enabled, activating a Markdown buffer shows the preview panel if it is hidden; non-Markdown buffers never open the panel.
- Added: strikethrough styling (indicator INDIC_STRIKE) for `~~text~~`.
- Added: separate inline/block code styles (inline code is monospace without a background).
- Added: fence info-string language style.
- Added: GFM table header/separator styling.
- Added: autolink styling for bare `http://` and `https://` URLs.
- Added: Paste as Markdown command (clipboard HTML to Markdown).
- Added: Format Table command for GFM tables (column alignment and padding).
- Added: Export HTML command (backlog P1.4). Renders the active buffer to a standalone UTF-8 HTML file (inline CSS from the preview styles, task-list checkboxes disabled, no BOM, no external requests); the save dialog defaults to the buffer name with `.html`.
- Added: Print command (system print dialog) for the current preview render (`ICoreWebView2_16::ShowPrintUI`, native Windows print dialog); the preview page has a print stylesheet for paper output.
- Security: link clicks restricted to http/https; WebView2 navigation locked to internal document (backlog P1.10). Preview link clicks are routed through one C++ gate (`openExternalUrl`) that accepts only absolute `http://`/`https://` URLs with a non-empty host — `file:`, `shell:`, `ms-*:`, `javascript:`, `data:`, UNC, protocol-relative and relative URLs are ignored and logged. The WebView2 preview can only navigate to the internal `preview/index.html`; every other navigation, subframe navigation and resource request is cancelled (a blocked auto-load returns 403), `window.open`/`target=_blank` popups are cancelled (an http/https popup opened by a user click is handed to the system browser), external-scheme launches are cancelled, browser permissions are denied, and the host page carries a restrictive CSP. DevTools, default context menus, script dialogs and host objects are disabled. The HTML sanitizer now uses a per-attribute URL allowlist (href: fragments + http/https only; src: local preview-relative paths only), so raw HTML cannot start external requests or load local files outside the preview bundle.
- Added: anchor links (`#heading`) inside the preview scroll smoothly (360 ms, `kAnchorScrollMs`) instead of navigating; click and middle-click on any other link in the preview never navigate the WebView.
- Fixed: scroll sync ignores stale section layouts after a buffer switch. A buffer change now invalidates the previous buffer's section ranges until the matching `sectionsChanged` arrives, and a `sectionsChanged` from a buffer that is no longer active (or whose section count does not match the current document) is ignored. This stops the new buffer's editor from being scrolled through the previous buffer's geometry, and stops a stale preview scroll from moving the newly activated buffer's editor.
- Changed: scroll math (section interpolation, clamping, target scroll position) extracted to `preview/src/core/scroll_math.js` and covered by `preview/test/scroll_sync.test.js` (12 tests, also run by ctest as `preview_scroll_sync_js`); the preview target `scrollTop` is now clamped explicitly to the maximum scroll position, and the anti-loop suppress timer no longer lets an earlier timer clear the flag during consecutive programmatic scrolls.
- Fixed: saving a buffer re-rendered the preview for every file type and size (render-on-demand is now gated to Markdown buffers); the "large document paused" notice state resets on buffer switch; switching a buffer's language away from Markdown releases source highlighting instead of leaving stale styles; `file:///` URIs percent-encode the reserved set (`#`, `%`, `?`, backtick, brackets, braces, `^`) so paths with those characters load.
- Internal: scroll sync uses instant `window.scrollTo` (no bezier animation); `kScrollAnimMs` is documented but unused (anchor clicks use `kAnchorScrollMs`, 360 ms). The 500 ms throttle for `skipAnimation` and the image-load re-measure are not implemented (tracked as residual gaps, not regressions).
- Changed: disabled WebView2 browser accelerator keys (`put_AreBrowserAcceleratorKeysEnabled(FALSE)`) — native Notepad++ Find/Replace (Ctrl+F) is the only find mechanism, per AGENTS.md §3; the preview has no find bar of its own. README gains a "Finding text" section.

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
