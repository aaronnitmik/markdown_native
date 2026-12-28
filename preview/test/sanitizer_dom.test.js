// MDN: audit fix — DOM-level tests for sanitizeSectionHtml(). The sanitizer
// runs inside WebView2 (real DOMParser); Node 22 has no DOM, so these tests
// need a tiny DOM shim. Rather than adding a dependency (jsdom), the shim
// implements exactly the surface the sanitizer touches: parseFromString with
// element/text nodes, children/attributes/parentNode, insertBefore/remove,
// innerHTML serialization. It is NOT a general HTML parser — only enough to
// verify the unwrap path filters promoted children (the XSS regression).

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { ShimDOMParser } from './dom_shim.js';

// ---- tests ---------------------------------------------------------------

// ---- tests ---------------------------------------------------------------

// Patch the module-level DOMParser the sanitizer references.
globalThis.DOMParser = ShimDOMParser;
const { sanitizeSectionHtml } = await import('../src/core/html_sanitizer.js');

test('unwrap promotes children WITH attribute filtering (XSS regression)', () => {
  const html = '<section><img src=x onerror=alert(1)></section>';
  const out = sanitizeSectionHtml(html);
  assert.ok(!out.includes('onerror'), `onerror survived: ${out}`);
  assert.ok(!out.includes('<section'), 'section was not unwrapped');
  assert.ok(out.includes('<img'), 'img content lost');
});

test('unwrap drops nested disallowed tags and their handlers', () => {
  const html = '<section><script>alert(1)</script><p>text</p></section>';
  const out = sanitizeSectionHtml(html);
  assert.ok(!out.toLowerCase().includes('<script'), 'script tag survived');
  assert.ok(out.includes('<p>text</p>'), 'allowed child lost');
});

test('allowed tags keep whitelisted attributes and drop the rest', () => {
  const html = '<p id="a" class="b" onclick="x()" title="t">hi</p>';
  const out = sanitizeSectionHtml(html);
  assert.ok(out.includes('id="a"'), `id dropped: ${out}`);
  assert.ok(out.includes('class="b"'), `class dropped: ${out}`);
  assert.ok(out.includes('title="t"'), `title dropped: ${out}`);
  assert.ok(!out.includes('onclick'), `onclick survived: ${out}`);
});

test('direct allowed tags with handlers are cleaned (unchanged behavior)', () => {
  const html = '<img src=x onerror=alert(1)>';
  const out = sanitizeSectionHtml(html);
  assert.ok(!out.includes('onerror'), `onerror survived: ${out}`);
});

test('deep nesting: disallowed wrappers promote fully-sanitized content', () => {
  const html = '<aside><section><div><a href="javascript:alert(1)" onclick="x()">link</a></div></section></aside>';
  const out = sanitizeSectionHtml(html);
  assert.ok(!out.toLowerCase().includes('<aside'), 'aside not unwrapped');
  assert.ok(!out.toLowerCase().includes('<section'), 'section not unwrapped');
  assert.ok(out.includes('<div>'), 'div lost');
  assert.ok(!out.includes('javascript:'), `javascript: url survived: ${out}`);
  assert.ok(!out.includes('onclick'), `onclick survived: ${out}`);
  assert.ok(out.includes('>link</a>'), 'link text lost');
});

test('exportMode disables checkboxes (promoted ones too)', () => {
  const html = '<section><p class="mdn-task"><input type="checkbox" checked></p></section>';
  const out = sanitizeSectionHtml(html, { exportMode: true });
  assert.ok(out.includes('disabled'), `checkbox not disabled: ${out}`);
  assert.ok(!out.includes('<section'), 'section not unwrapped');
});
