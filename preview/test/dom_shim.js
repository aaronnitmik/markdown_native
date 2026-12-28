// MDN: audit fix (review follow-up) — shared DOM shim for Node tests.
// Node 22 has no DOM, but sanitizeSectionHtml() runs inside WebView2 where
// DOMParser exists. Extracted from sanitizer_dom.test.js so test files can
// install the shim WITHOUT importing another test module (importing a test
// module registers its tests as a side effect and duplicates them).

export class ShimAttr {
  constructor(name, value) {
    this.name = name;
    this.value = value;
  }
}

export class ShimNode {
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

export class ShimElement extends ShimNode {
  serialize() {
    const attrs = this.attributes
      .map((a) => ` ${a.name}="${a.value.replaceAll('"', '&quot;')}"`)
      .join('');
    return `<${this.tagName.toLowerCase()}${attrs}>${this.innerHTML}</${this.tagName.toLowerCase()}>`;
  }
}

export class ShimText extends ShimNode {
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

export class ShimDOMParser {
  parseFromString(html, _type) {
    return { body: parseHtml(html) };
  }
}

// MDN: install globals only if absent (Node has none).
export function installDomShim(globalObj = globalThis) {
  if (!globalObj.DOMParser) globalObj.DOMParser = ShimDOMParser;
}
