// MDN: backlog P1.10 — link-click policy for the preview (pure, DOM-free,
// unit-tested in preview/test/url_safety.test.js). Every click on an <a href>
// in the preview is routed through classifyLinkHref():
//
//   'anchor'   — a fragment link ("#heading"): smooth-scroll inside the
//                preview, never navigate.
//   'external' — a strict absolute http:// or https:// URL (non-empty
//                authority): posted to C++ as linkClick; the C++ side
//                re-validates it with mn::utils::isSafeExternalUrl() before
//                ShellExecuteW and cancels any navigation.
//   'blocked'  — everything else (javascript:, file:, shell:, ms-*, data:,
//                mailto:, protocol-relative "//host", relative paths, empty,
//                control characters, backslashes, quotes/angle brackets):
//                preventDefault and ignore.
//
// The policy mirrors mn::utils::isSafeExternalUrl() on the C++ side: the JS
// classification is UX/clarity, the C++ allowlist is the security gate.

// ASCII control characters and spaces are stripped before the scheme check
// (the same trick as html_sanitizer.js) so "java\nscript:" is not a scheme.
function isControlOrSpace(ch) {
  const code = ch.codePointAt(0);
  return code <= 0x20 || code === 0x7f;
}

export function classifyLinkHref(rawHref) {
  if (typeof rawHref !== 'string') return { kind: 'blocked' };
  // Trim only the ASCII whitespace the C++ gate trims (" \t\r\n"); any other
  // control character is rejected below, exactly as isSafeExternalUrl does.
  const trimmed = rawHref.replace(/^[ \t\r\n]+|[ \t\r\n]+$/g, '');
  if (!trimmed) return { kind: 'blocked' };

  // Fragment link: "#" or "#id". The id itself is decoded by the caller.
  if (trimmed.startsWith('#')) {
    return { kind: 'anchor', id: trimmed.slice(1) };
  }

  for (const ch of trimmed) {
    if (isControlOrSpace(ch)) return { kind: 'blocked' };
    if (ch === '\\' || ch === '"' || ch === '<' || ch === '>') return { kind: 'blocked' };
  }

  const match = /^(https?):\/\//i.exec(trimmed);
  if (!match) return { kind: 'blocked' };
  const rest = trimmed.slice(match[0].length);
  const authority = rest.split(/[/?#]/, 1)[0];
  if (!authority) return { kind: 'blocked' };
  return { kind: 'external', url: trimmed };
}
