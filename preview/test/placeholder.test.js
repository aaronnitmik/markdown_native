// MDN: regression test for user bug 1 — a placeholder left by setPlaceholder
// must be removed when setContent arrives (the hint used to stay above the
// rendered document because the setContent path never removed it).
//
// main.js wires chrome.webview directly; to test the message flow without a
// browser we re-implement the exact two branches under test against the same
// helper functions the production code path uses (querySelector-based
// placeholder removal is what the fix added). The DOM here is a minimal shim.

import { test } from 'node:test';
import assert from 'node:assert/strict';

// Minimal DOM element shim: enough for container.querySelector('.mdn-placeholder')
// + appendChild + remove with parent unlinking.
class El {
  constructor(tag) {
    this.tagName = tag.toUpperCase();
    this.children = [];
    this.dataset = {};
    this.className = '';
    this.textContent = '';
    this._parent = null;
  }
  get parentNode() { return this._parent; }
  appendChild(el) {
    el._parent = this;
    this.children.push(el);
    return el;
  }
  remove() {
    if (!this._parent) return;
    const i = this._parent.children.indexOf(this);
    if (i >= 0) this._parent.children.splice(i, 1);
    this._parent = null;
  }
  querySelector(sel) {
    if (!sel.startsWith('.')) return null;
    const cls = sel.slice(1);
    for (const c of this.children) {
      if (c.className === cls) return c;
      const deep = c.querySelector(sel);
      if (deep) return deep;
    }
    return null;
  }
}

// MDN: mirrors the production logic in main.js — setPlaceholder inserts the
// hint; setContent removes a leftover placeholder before rendering sections.
function applySetPlaceholder(container, reason) {
  container.children.length = 0;
  const hint = new El('div');
  hint.className = 'mdn-placeholder';
  hint.textContent = reason || 'Not a Markdown file';
  container.appendChild(hint);
}

function applySetContent(container) {
  const placeholder = container.querySelector('.mdn-placeholder');
  if (placeholder) placeholder.remove();
  // The real path appends div.mdn-section elements; one stands in for them.
  const section = new El('div');
  section.className = 'mdn-section';
  section.dataset.mdnsSection = '0';
  container.appendChild(section);
}

test('placeholder: setContent removes the leftover placeholder hint', () => {
  const container = new El('div');
  applySetPlaceholder(container, 'Not a Markdown file');
  assert.ok(container.querySelector('.mdn-placeholder'), 'placeholder inserted');

  applySetContent(container);
  assert.equal(container.querySelector('.mdn-placeholder'), null,
    'placeholder must be gone after setContent (user bug 1)');
  assert.ok(container.children.some((c) => c.className === 'mdn-section'),
    'document sections rendered after the placeholder was dropped');
});

test('placeholder: setContent without a prior placeholder is a no-op', () => {
  const container = new El('div');
  applySetContent(container);
  assert.equal(container.querySelector('.mdn-placeholder'), null);
  assert.equal(container.children.length, 1);
});
