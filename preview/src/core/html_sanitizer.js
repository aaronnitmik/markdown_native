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
]);

const URL_ATTRS = new Set(['href', 'src']);

// MDN: dangerous URL schemes are dropped (javascript:, vbscript:, data:).
// Whitespace and control characters are stripped before the scheme check so
// "java\nscript:" and " javascript:" cannot slip through.
function safeUrl(value) {
  if (typeof value !== 'string') return null;
  const normalized = value.replace(/[\u0000-\u0020\u007f]+/g, '').toLowerCase();
  if (
    normalized.startsWith('javascript:') ||
    normalized.startsWith('vbscript:') ||
    normalized.startsWith('data:')
  ) {
    return null;
  }
  return value;
}

export function sanitizeSectionHtml(html, { exportMode = false } = {}) {
  const doc = new DOMParser().parseFromString(html, 'text/html');
  const fragment = doc.body;

  const walk = (node) => {
    for (const child of [...node.children]) {
      if (!ALLOWED_TAGS.has(child.tagName.toLowerCase())) {
        // Unwrap: keep the children, drop the tag itself.
        while (child.firstChild) node.insertBefore(child.firstChild, child);
        child.remove();
        continue;
      }
      for (const attr of [...child.attributes]) {
        const name = attr.name.toLowerCase();
        if (!ALLOWED_ATTRS.has(name)) {
          child.removeAttribute(attr.name);
        } else if (URL_ATTRS.has(name)) {
          const safe = safeUrl(attr.value);
          if (safe === null) child.removeAttribute(attr.name);
          else attr.value = safe;
        }
      }
      // MDN: checkboxes stay clickable in preview; disabled in export
      // (taskChange.js behavior — ported via options).
      if (exportMode && child.tagName === 'INPUT' && child.type === 'checkbox') {
        child.setAttribute('disabled', '');
      }
      walk(child);
    }
  };

  walk(fragment);
  return fragment.innerHTML;
}
