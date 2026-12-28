// MDN: Fix 5 (review-ergo-5 blocker 2) — showNotice protocol channel.
// The old encoding notice was a fake setContent{sections:[]}: the preview
// rendered zero sections, so the notice text was lost. showNotice clears the
// rendered sections/DOM, shows `text` in one .mdn-notice element and emits NO
// sectionsChanged/stats. These tests drive the REAL main.js boot() listener
// through a minimal DOM/bridge shim (Node has no DOM).
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { installDomShim } from './dom_shim.js';

// The real render pipeline (section_pipeline → sanitizeSectionHtml) parses
// HTML through DOMParser, which Node does not provide.
installDomShim();

// ---------------------------------------------------------------------------
// Minimal DOM shim: only what main.js boot()/render/showNotice touch.
// ---------------------------------------------------------------------------
class TestElement {
  constructor(tag, doc) {
    this.tagName = String(tag).toUpperCase();
    this.ownerDocument = doc;
    this.children = [];
    this.parentNode = null;
    this.dataset = {};
    this.attributes = {};
    this._className = '';
    this._text = '';
    this._innerHTML = '';
  }
  get className() {
    return this._className;
  }
  set className(v) {
    this._className = String(v);
  }
  get firstElementChild() {
    return this.children[0] || null;
  }
  get nextElementSibling() {
    const p = this.parentNode;
    if (!p) return null;
    const i = p.children.indexOf(this);
    return i >= 0 ? p.children[i + 1] || null : null;
  }
  get offsetHeight() {
    return 0;
  }
  get textContent() {
    return this._text + this.children.map((c) => c.textContent).join('');
  }
  set textContent(v) {
    // Browser semantics: assigning textContent drops all child nodes.
    this._text = String(v == null ? '' : v);
    this.children = [];
  }
  get innerHTML() {
    return this._innerHTML;
  }
  set innerHTML(v) {
    this._innerHTML = String(v == null ? '' : v);
  }
  appendChild(el) {
    return this.insertBefore(el, null);
  }
  insertBefore(el, ref) {
    if (el.parentNode) el.parentNode.removeChild(el);
    let idx = ref ? this.children.indexOf(ref) : this.children.length;
    if (idx < 0) idx = this.children.length;
    this.children.splice(idx, 0, el);
    el.parentNode = this;
    return el;
  }
  removeChild(el) {
    const i = this.children.indexOf(el);
    if (i >= 0) {
      this.children.splice(i, 1);
      el.parentNode = null;
    }
    return el;
  }
  remove() {
    if (this.parentNode) this.parentNode.removeChild(this);
  }
  setAttribute(name, value) {
    this.attributes[name] = String(value);
  }
  getAttribute(name) {
    return name in this.attributes ? this.attributes[name] : null;
  }
  contains(node) {
    if (node === this) return true;
    return this.children.some((c) => c.contains(node));
  }
  querySelectorAll(selector) {
    const self = this;
    const all = [];
    const walk = (el) => {
      for (const c of el.children) {
        all.push(c);
        walk(c);
      }
    };
    walk(self);
    if (selector === '.mdn-section') {
      return all.filter((e) => e._className.split(/\s+/).includes('mdn-section'));
    }
    if (selector === 'p') return all.filter((e) => e.tagName === 'P');
    if (selector === 'h1,h2,h3,h4,h5,h6') {
      return all.filter((e) => /^H[1-6]$/.test(e.tagName));
    }
    return [];
  }
}

function makeContainer() {
  const doc = {
    documentElement: { dataset: {} },
    createElement: (tag) => new TestElement(tag, doc),
  };
  const container = new TestElement('div', doc);
  return { container, doc };
}

function waitFor(predicate, timeoutMs = 4000) {
  return new Promise((resolve, reject) => {
    const started = Date.now();
    const tick = () => {
      if (predicate()) return resolve(true);
      if (Date.now() - started > timeoutMs) {
        return reject(new Error('waitFor timed out'));
      }
      setTimeout(tick, 10);
    };
    tick();
  });
}

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

// One shared booted preview per file: the listener and the DOM are captured.
const handlers = {};
globalThis.window = {
  addEventListener() {},
  scrollY: 0,
  innerHeight: 800,
  scrollTo() {},
};
globalThis.chrome = {
  webview: {
    addEventListener(type, fn) {
      handlers[type] = fn;
    },
  },
};

const { boot } = await import('../src/main.js');
const { hostMessages, decodeHostMessage, PROTOCOL_VERSION } = await import('../src/api.js');

const { container } = makeContainer();
const posted = [];
const bridge = {
  postMessage(json) {
    posted.push(JSON.parse(json));
  },
};
const api = boot(container, bridge, { theme: 'light' });
assert.equal(typeof handlers.message, 'function', 'boot() must register the message listener');

function send(msg) {
  handlers.message({ data: JSON.stringify(msg) });
}

async function renderDocument(text, sections, instant) {
  posted.length = 0;
  send(hostMessages.setContent({
    text,
    filePath: 'doc.md',
    preset: 'default',
    theme: 'light',
    sections,
    instant,
  }));
  // Wait for the async section render to put the sections into the container.
  await waitFor(() => container.querySelectorAll('.mdn-section').length === sections.length);
}

// ---------------------------------------------------------------------------
// Schema (api.js is the single source of truth for the protocol).
// ---------------------------------------------------------------------------
test('showNotice schema: dedicated C++→JS message, no sections field', () => {
  const msg = hostMessages.showNotice('plain text', 'encoding');
  assert.deepEqual(msg, {
    type: 'showNotice',
    v: PROTOCOL_VERSION,
    text: 'plain text',
    kind: 'encoding',
  });
  assert.equal('sections' in msg, false, 'a notice is not a document render');
  // The JS receiver (decodeHostMessage) accepts the already-parsed shape
  // (PostWebMessageAsJson) and rejects a wrong version.
  assert.equal(decodeHostMessage(msg).type, 'showNotice');
  assert.equal(decodeHostMessage(JSON.stringify(msg)).text, 'plain text');
  assert.equal(decodeHostMessage({ ...msg, v: 99 }), null);
});

test('showNotice wire JSON decodes escaped newlines and the UTF-8 arrow', () => {
  // The exact byte shape the C++ builder emits (see
  // tests/cpp/test_show_notice.cpp): \n escapes inside the JSON string and a
  // literal UTF-8 "→" (U+2192) in the text.
  const wire =
    '{"type":"showNotice","v":1,"text":"This document is not UTF-8 encoded.\\n\\n' +
    'The preview requires UTF-8 to map edits back to the source.\\n\\n' +
    'Convert: Encoding → Convert to UTF-8, then save.","kind":"encoding"}';
  const msg = decodeHostMessage(wire);
  assert.ok(msg, 'the wire message must decode');
  assert.equal(msg.type, 'showNotice');
  assert.equal(msg.kind, 'encoding');
  assert.ok(msg.text.includes('Convert: Encoding → Convert to UTF-8, then save.'));
  assert.ok(msg.text.includes('\n\n'), 'newlines are data, not raw JSON bytes');
});

// ---------------------------------------------------------------------------
// DOM behavior of the handler.
// ---------------------------------------------------------------------------
test('showNotice clears rendered sections, inserts one .mdn-notice, emits no sectionsChanged', async () => {
  // Seed the DOM with a real non-instant render: sections appear AND a
  // debounced sectionsChanged (kMeasureDebounceMs = 500) is armed.
  await renderDocument('# Alpha\n\nbody alpha\n', [{ id: 0, startOffset: 0, endOffset: 19 }], false);
  assert.equal(container.querySelectorAll('.mdn-section').length, 1);
  assert.equal(api.sectionsState.size, 1);

  // Drop the sectionsChanged armed by the render (we only care about what the
  // notice does next) and send the notice.
  posted.length = 0;
  const noticeText = 'This document is not UTF-8 encoded.\n\nConvert: Encoding → Convert to UTF-8, then save.';
  send({ type: 'showNotice', v: 1, text: noticeText, kind: 'encoding' });

  assert.equal(container.children.length, 1, 'old section nodes are gone');
  const el = container.children[0];
  assert.equal(el.className, 'mdn-notice');
  assert.equal(el.tagName, 'DIV');
  assert.equal(el.textContent, noticeText);
  assert.equal(el.getAttribute('data-mdn-notice-kind'), 'encoding');
  assert.equal(container.querySelectorAll('.mdn-section').length, 0);
  assert.equal(api.sectionsState.size, 0, 'section state was reset');

  // Give the 500 ms measure debounce time to fire — it must have been
  // cancelled: no sectionsChanged, no stats message of any kind.
  await sleep(600);
  assert.deepEqual(posted, [], 'showNotice must not emit sectionsChanged or stats');
});

test('showNotice inserts text as plain text, never as HTML', () => {
  const htmlish = '<b>bold</b> & <script>alert(1)</script>';
  send({ type: 'showNotice', v: 1, text: htmlish, kind: 'encoding' });
  assert.equal(container.children.length, 1);
  const el = container.children[0];
  assert.equal(el.textContent, htmlish);
  assert.equal(el.children.length, 0, 'no child elements parsed from the notice text');
  assert.equal(el.innerHTML, '', 'innerHTML is never used for notice text');
});

test('a pending non-instant setContent is cancelled by showNotice', async () => {
  posted.length = 0;
  // Set content (debounced 25 ms) and immediately clear it with a notice.
  send(hostMessages.setContent({
    text: '# Should not render\n',
    filePath: 'x.md',
    preset: 'default',
    theme: 'light',
    sections: [{ id: 0, startOffset: 0, endOffset: 20 }],
    instant: false,
  }));
  send({ type: 'showNotice', v: 1, text: 'notice wins', kind: 'encoding' });

  await sleep(150);
  assert.equal(container.children.length, 1);
  assert.equal(container.children[0].className, 'mdn-notice');
  assert.equal(container.children[0].textContent, 'notice wins');
  assert.equal(container.querySelectorAll('.mdn-section').length, 0);
  assert.deepEqual(posted, []);
});

test('an in-flight render superseded by showNotice does not restore sections or emit', async () => {
  posted.length = 0;
  // Instant setContent starts rendering immediately (render pump)...
  send(hostMessages.setContent({
    text: '# Fast\n\nbody\n',
    filePath: 'fast.md',
    preset: 'default',
    theme: 'light',
    sections: [{ id: 0, startOffset: 0, endOffset: 11 }],
    instant: true,
  }));
  // ...and the notice arrives before the async markdown-it render completes.
  send({ type: 'showNotice', v: 1, text: 'superseded', kind: 'encoding' });

  await sleep(200);
  assert.equal(container.children.length, 1, 'stale render sections were stripped');
  assert.equal(container.children[0].className, 'mdn-notice');
  assert.equal(container.children[0].textContent, 'superseded');
  assert.equal(container.querySelectorAll('.mdn-section').length, 0);
  assert.deepEqual(posted, [], 'the superseded render must not emit sectionsChanged');
});

test('the next setContent replaces the notice with rendered sections', async () => {
  // Still showing the notice from the previous test.
  assert.equal(container.children[0].className, 'mdn-notice');
  await renderDocument('# Back\n\nnormal document\n', [{ id: 0, startOffset: 0, endOffset: 24 }], true);
  assert.equal(container.querySelectorAll('.mdn-section').length, 1);
  assert.equal(container.children.length, 1, 'notice element was removed');
  assert.equal(container.children[0].className, 'mdn-section');
  assert.equal(posted.some((m) => m.type === 'sectionsChanged'), true);
});
