// MDN: audit fix — DOM-level tests for sanitizeSectionHtml(). The sanitizer
// runs inside WebView2 (real DOMParser); Node 22 has no DOM, so these tests
// need a tiny DOM shim. Rather than adding a dependency (jsdom), the shim
// implements exactly the surface the sanitizer touches: parseFromString with
// element/text nodes, children/attributes/parentNode, insertBefore/remove,
// innerHTML serialization. It is NOT a general HTML parser — only enough to
// verify the unwrap path filters promoted children (the XSS regression).

import { test } from 'node:test';
import assert from 'node:assert/strict';

// ---- minimal DOM shim ----------------------------------------------------

class ShimAttr {
  constructor(name, value) {
    this.name = name;
    this.value = value;
  }
}

class ShimNode {
  constructor(tagName) {
    this.tagName = tagName;
    this.attributes = [];
    this.childNodes = [];
    this.parentNode = null;
  }

  get children() {
    return this.childNodes.filter((n) => n instanceof ShimElement);
  }

  get firstChild() {
    return this.childNodes[0] || null;
  }

  get firstElementChild() {
    return this.children[0] || null;
  }

  get textContent() {
    return this.childNodes
      .map((n) => (n instanceof ShimElement ? n.textContent : n.data))
      .join('');
  }

  get innerHTML() {
    return this.childNodes.map((n) => n.serialize()).join('');
  }

  getAttributeNames() {
    return this.attributes.map((a) => a.name);
  }

  getAttribute(name) {
    for (const a of this.attributes) {
      if (a.name === name) return a.value;
    }
    return null;
  }

  // MDN: the sanitizer reads node.type (DOM reflects the type attribute);
  // the shim exposes the same reflection.
  get type() {
    return this.getAttribute('type') || 'text';
  }

  setAttribute(name, value) {
    this.setAttributeNS(null, name, value);
  }

  setAttributeNS(_, name, value) {
    for (const a of this.attributes) {
      if (a.name === name) {
        a.value = value;
        return;
      }
    }
    this.attributes.push(new ShimAttr(name, value));
  }

  removeAttribute(name) {
    this.attributes = this.attributes.filter((a) => a.name !== name);
  }

  insertBefore(node, ref) {
    if (node.parentNode) node.parentNode.removeChild(node);
    const idx = ref ? this.childNodes.indexOf(ref) : this.childNodes.length;
    this.childNodes.splice(idx < 0 ? this.childNodes.length : idx, 0, node);
    node.parentNode = this;
    return node;
  }

  removeChild(node) {
    const idx = this.childNodes.indexOf(node);
    if (idx >= 0) this.childNodes.splice(idx, 1);
    node.parentNode = null;
    return node;
  }

  remove() {
    if (this.parentNode) this.parentNode.removeChild(this);
  }
}

class ShimElement extends ShimNode {
  serialize() {
    const attrs = this.attributes
      .map((a) => ` ${a.name}="${a.value.replaceAll('"', '&quot;')}"`)
      .join('');
    return `<${this.tagName.toLowerCase()}${attrs}>${this.innerHTML}</${this.tagName.toLowerCase()}>`;
  }
}

class ShimText extends ShimNode {
  constructor(data) {
    super('#text');
    this.data = data;
  }
  serialize() {
    return this.data;
  }
}

// Minimal tag-aware scanner: parses <tag attr="v" ...>, </tag> and text.
// Comments and processing instructions are preserved as text (the sanitizer
// does not treat them as elements either way).
export function parseHtml(html) {
  const body = new ShimElement('body');
  const stack = [body];
  const tagRe = /<\/?([a-zA-Z][a-zA-Z0-9-]*)((?:\s+[^<>]*?)?)\/?>/g;
  let last = 0;
  let match;
  while ((match = tagRe.exec(html)) !== null) {
    if (match.index > last) {
      stack[stack.length - 1].insertBefore(new ShimText(html.slice(last, match.index)), null);
    }
    last = tagRe.lastIndex;
    const [full, tag, attrText] = match;
    if (full.startsWith('</')) {
      for (let i = stack.length - 1; i > 0; i -= 1) {
        if (stack[i].tagName.toLowerCase() === tag.toLowerCase()) {
          stack.length = i;
          break;
        }
      }
      continue;
    }
    const el = new ShimElement(tag.toUpperCase());
    const attrRe = /([a-zA-Z_:][-a-zA-Z0-9_:.]*)(?:\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s"'>]+)))?/g;
    let am;
    while ((am = attrRe.exec(attrText)) !== null) {
      const name = am[1];
      if (!name) continue;
      // Boolean attributes (no =value) deserialize as "".
      const value = am[2] ?? am[3] ?? am[4] ?? '';
      if (name.toLowerCase().startsWith('on')) continue; // handlers dropped at parse time
      el.setAttribute(name, value);
    }
    stack[stack.length - 1].insertBefore(el, null);
    if (!full.endsWith('/>') && !VOID_TAGS.has(tag.toLowerCase())) {
      stack.push(el);
    }
  }
  if (last < html.length) {
    stack[stack.length - 1].insertBefore(new ShimText(html.slice(last)), null);
  }
  return body;
}

const VOID_TAGS = new Set(['br', 'hr', 'img', 'input', 'meta', 'link', 'col', 'wbr']);

class ShimDOMParser {
  parseFromString(html, _type) {
    return { body: parseHtml(html) };
  }
}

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
