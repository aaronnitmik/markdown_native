// Port of StackEdit src/libs/htmlSanitizer.js (v5.15.4, Apache-2.0).
// Upstream: https://github.com/benweet/stackedit/blob/v5.15.4/src/libs/htmlSanitizer.js
//
// MDN: StackEdit sanitized each rendered section because the 'default'
// preset allows raw HTML. The port uses the same approach — a whitelist
// filter over a parsed DocumentFragment — without DOMPurify (keep the
// bundle lean; WebView2 gives us DOMParser natively).
//
// Whitelist ported from the upstream ALLOWED_TAGS/ALLOWED_ATTR tables with
// Markdown-relevant additions (tasklist inputs, table wrapper, KaTeX classes).

const ALLOWED_TAGS = new Set([
  'a', 'abbr', 'acronym', 'b', 'bdi', 'bdo', 'blockquote', 'br', 'caption', 'cite',
  'code', 'col', 'colgroup', 'dd', 'del', 'details', 'div', 'dl', 'dt', 'em',
  'figcaption', 'figure', 'h1', 'h2', 'h3', 'h4', 'h5', 'h6', 'hr', 'i', 'img',
  'input', 'ins', 'kbd', 'li', 'mark', 'ol', 'p', 'pre', 'q', 'rp', 'rt', 'ruby',
  's', 'samp', 'small', 'span', 'strike', 'strong', 'sub', 'summary', 'sup',
  'table', 'tbody', 'td', 'tfoot', 'th', 'thead', 'time', 'tr', 'u', 'ul', 'var', 'wbr',
  // KaTeX / mermaid containers (classes only survive via class filter)
  'math', 'semantics', 'annotation',
]);

const ALLOWED_ATTRS = new Set([
  'abbr', 'accept', 'align', 'alt', 'checked', 'cite', 'class', 'colspan',
  'datetime', 'disabled', 'href', 'id', 'lang', 'rowspan', 'span', 'src',
  'start', 'summary', 'title', 'type', 'value', 'data-line', 'data-mdn-section',
  // MDN: M4 taskToggle — the checkbox ordinal + source state ride on the
  // input element together with the render-time document byte offset of
  // the marker (audit fix 2026-12-28, Ergo P1-1); main.js posts it on click.
  'data-mdn-task-index', 'data-mdn-task-marked', 'data-mdn-task-offset',
]);

const URL_ATTRS = new Set(['href', 'src']);

// MDN: backlog P1.10 — URL allowlist (was a denylist of javascript:/vbscript:/
// data:, which let file:, shell:, ms-*, ftp:, mailto: and protocol-relative
// URLs through). Policy per attribute kind:
//   href — only fragment links ("#id") and absolute http:// or https:// URLs
//          with a non-empty authority. Everything else is dropped: the
//          preview only opens external http(s) links in the system browser
//          and scrolls to anchors; relative paths would navigate away from
//          the host page (blocked in C++ as well).
//   src  — only relative paths inside the preview directory (local images);
//          any scheme (http:, https:, data:, file:, javascript:, ...),
//          protocol-relative "//host" and backslashes are dropped, so raw
//          HTML cannot start an external network request or load a local
//          file outside the bundle. C++ WebResourceRequested + the CSP meta
//          in index.html enforce the same boundary independently.
// Mirrors the C++ gate (mn::utils::isSafeExternalUrl) for href: surrounding
// ASCII whitespace (" \t\r\n") is trimmed, then any remaining control
// character (U+0000..U+001F, U+007F) or space rejects the URL, so
// "java\nscript:", " javascript:" and "java script:" cannot slip through.
// (Relative src image paths may contain spaces — real filenames do.)
const SCHEME_RE = /^[a-z][a-z0-9+.-]*:/;
const HTTP_URL_RE = /^https?:\/\/[^/?#]+/;

export function safeUrl(value, kind = 'href') {
  if (typeof value !== 'string') return null;
  const trimmed = value.replace(/^[ \t\r\n]+|[ \t\r\n]+$/g, '');
  if (!trimmed) return null;
  for (const ch of trimmed) {
    const code = ch.codePointAt(0);
    if (code < 0x20 || code === 0x7f) return null; // control characters
  }
  const normalized = trimmed.toLowerCase();
  if (kind === 'src') {
    // No scheme at all, no protocol-relative URL, no absolute/UNC path, and
    // no ".." segment (the image must stay inside the preview directory).
    // Spaces inside a relative image path are legitimate filenames.
    if (SCHEME_RE.test(normalized) || normalized.startsWith('//') ||
        normalized.startsWith('/') || normalized.includes('\\') ||
        normalized.split('/').includes('..')) {
      return null;
    }
    return value;
  }
  // href: spaces and other whitespace are rejected too — same rule as the
  // C++ gate (mn::utils::isSafeExternalUrl).
  for (const ch of trimmed) {
    if (ch.codePointAt(0) <= 0x20) return null;
  }
  if (normalized.startsWith('#')) return value; // in-document anchor
  if (HTTP_URL_RE.test(normalized)) return value; // external http(s) link
  return null;
}

export function sanitizeSectionHtml(html, { exportMode = false } = {}) {
  const doc = new DOMParser().parseFromString(html, 'text/html');
  const fragment = doc.body;

  // MDN: audit fix — the old loop iterated a snapshot of node.children and
  // `continue`d after unwrapping a disallowed tag, so the children promoted
  // into the parent were never attribute-filtered or walked (<img onerror=…>
  // lifted out of a disallowed wrapper kept its handler — XSS). New shape:
  // ONE recursive pass, bottom-up. sanitizeNode handles a whole subtree:
  // children first, then the node's own attributes; when the node's tag is
  // disallowed it is unwrapped IN PLACE (children were already sanitized, so
  // promoting them is safe). Every element passes through exactly once,
  // whether it stays in place or is promoted by a parent's unwrap.
  const sanitizeNode = (node) => {
    for (const child of [...node.children]) {
      sanitizeNode(child);
    }
    for (const attr of [...node.attributes]) {
      const name = attr.name.toLowerCase();
      if (!ALLOWED_ATTRS.has(name)) {
        node.removeAttribute(attr.name);
      } else if (URL_ATTRS.has(name)) {
        const safe = safeUrl(attr.value, name === 'src' ? 'src' : 'href');
        if (safe === null) node.removeAttribute(attr.name);
        else attr.value = safe;
      }
    }
    // MDN: checkboxes stay clickable in preview; disabled in export
    // (taskChange.js behavior — ported via options).
    if (exportMode && node.tagName === 'INPUT' && node.type === 'checkbox') {
      node.setAttribute('disabled', '');
    }
    if (!ALLOWED_TAGS.has(node.tagName.toLowerCase())) {
      const parent = node.parentNode;
      while (node.firstChild) parent.insertBefore(node.firstChild, node);
      node.remove();
    }
  };

  // MDN: the body root itself is never unwrapped (its parent is the Document,
  // not an element) — only its children are sanitized.
  for (const child of [...fragment.children]) {
    sanitizeNode(child);
  }
  return fragment.innerHTML;
}
