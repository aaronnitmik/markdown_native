// MDN: standalone HTML export (backlog P1.4) — pure document assembly.
// The export request handler clones the live preview DOM, disables task-list
// checkboxes, and hands the pieces to buildExportDocument(), which wraps them
// in a self-contained UTF-8 HTML document: inline <style> (the same CSS the
// preview uses), no scripts, no external requests. Pure (no DOM APIs) so the
// shape is unit-tested in Node; the DOM step lives in main.js.

// MDN: file name stem used as the exported document title.
// "C:\docs\Мой файл.md" -> "Мой файл"; no extension -> whole name;
// no path -> fallback ("Untitled").
export function exportTitleFromPath(filePath, fallback = 'Untitled') {
  if (typeof filePath !== 'string') return fallback;
  const trimmed = filePath.trim();
  if (!trimmed) return fallback;
  const base = trimmed.split(/[\\/]/).pop() || '';
  if (!base) return fallback;
  const dot = base.lastIndexOf('.');
  const stem = dot > 0 ? base.slice(0, dot) : base;
  return stem || fallback;
}

export function escapeHtml(text) {
  return String(text)
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;');
}

// MDN: full standalone document. `theme` only selects the light/dark token set
// (data-theme); the clone of the preview CSS carries both. `#mdn-status` is
// deliberately not included — the export is the rendered document only.
export function buildExportDocument({
  bodyHtml = '',
  css = '',
  title = 'Untitled',
  theme = 'light',
} = {}) {
  const safeTheme = theme === 'dark' ? 'dark' : 'light';
  return [
    '<!DOCTYPE html>',
    `<html lang="en" data-theme="${safeTheme}">`,
    '<head>',
    '<meta charset="utf-8">',
    '<meta name="viewport" content="width=device-width, initial-scale=1">',
    `<title>${escapeHtml(title)}</title>`,
    '<style>',
    String(css),
    '</style>',
    '</head>',
    '<body>',
    '<div id="mdn-preview-content">',
    String(bodyHtml),
    '</div>',
    '</body>',
    '</html>',
    '',
  ].join('\n');
}
