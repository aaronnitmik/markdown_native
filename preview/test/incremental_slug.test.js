// MDN: audit Fix 4 — incremental renders must not emit duplicate anchor ids.
// An unchanged section keeps its id in the DOM; a re-rendered section must
// number its duplicate headings AFTER the ids already present.
import test from 'node:test';
import assert from 'node:assert/strict';
import { applySectionUpdates, diffSections } from '../src/core/section_pipeline.js';
import { installDomShim } from './dom_shim.js';

installDomShim();

// Minimal DOM shims: applySectionUpdates touches container.ownerDocument,
// firstElementChild/children iteration, dataset, insertBefore, innerHTML.
class ShimElement {
  constructor(doc) {
    this.ownerDocument = doc;
    this.children = [];
    this.dataset = {};
    this.className = '';
    this.innerHTML = '';
    this._parent = null;
  }
  get firstElementChild() {
    return this.children[0] || null;
  }
  appendChild(el) {
    // MDN: review-flash-3 follow-up — real DOM appendChild/insertBefore
    // DETACH the element from its previous parent first (move semantics).
    if (el._parent && el._parent !== this) {
      const at = el._parent.children.indexOf(el);
      if (at >= 0) el._parent.children.splice(at, 1);
    }
    this.children.push(el);
    el._parent = this;
    return el;
  }
  insertBefore(el, ref) {
    const at = ref ? this.children.indexOf(ref) : this.children.length;
    // MDN: review-flash-3 follow-up — move semantics (see appendChild).
    if (el._parent && el._parent !== this) {
      const prevAt = el._parent.children.indexOf(el);
      if (prevAt >= 0) el._parent.children.splice(prevAt, 1);
    }
    this.children.splice(at < 0 ? this.children.length : at, 0, el);
    el._parent = this;
    return el;
  }
  remove() {
    if (this._parent) {
      const at = this._parent.children.indexOf(this);
      if (at >= 0) this._parent.children.splice(at, 1);
    }
  }
  get nextElementSibling() {
    const sibs = this._parent ? this._parent.children : [];
    const at = sibs.indexOf(this);
    return at >= 0 ? sibs[at + 1] || null : null;
  }
}

function makeContainer() {
  const doc = {
    createElement: () => new ShimElement(null),
  };
  const container = new ShimElement(doc);
  doc.createElement = () => new ShimElement(doc);
  return container;
}

function extractIds(el) {
  const out = [];
  const re = /id="([^"]+)"/g;
  let m;
  while ((m = re.exec(el.innerHTML))) out.push(m[1]);
  return out;
}

test('incremental render numbers duplicate headings after DOM ids', async () => {
  // Full first render: two sections, same heading text.
  const before = [
    { id: '0', startOffset: 0, endOffset: 14, text: '# Dup\nbody a\n' },
    { id: '1', startOffset: 14, endOffset: 28, text: '# Dup\nbody b\n' },
  ];
  const container1 = makeContainer();
  let state = await applySectionUpdates(container1, before, diffSections(before, new Map()), 'default');
  const ids1 = container1.children.flatMap(extractIds);
  assert.deepEqual(ids1, ['dup', 'dup-1']);

  // Section 1 text changes; section 0 unchanged (keeps id=dup in DOM).
  const after = [
    { id: '0', startOffset: 0, endOffset: 14, text: '# Dup\nbody a\n' },
    { id: '1', startOffset: 14, endOffset: 28, text: '# Dup\nbody B\n' },
  ];
  const container2 = makeContainer();
  // Replay the same DOM: rebuild container children from stored state.
  for (const entry of state.values()) container2.appendChild(entry.el);
  state = await applySectionUpdates(
    container2,
    after,
    diffSections(after, state),
    'default',
    state,
  );
  const ids2 = container2.children.flatMap(extractIds);
  // The re-rendered section must NOT emit id=dup again (section 0 has it).
  assert.deepEqual(ids2, ['dup', 'dup-1']);
});

// MDN: audit fix 2026-12-28 (review-flash-3, Fix 4 blocker) — seeding the
// registry per-slug counter DELTAS under-counted when a CHANGED section
// had contributed to an unchanged section's counter: editing the FIRST of
// several `# Dup` sections produced duplicate ids in the DOM. The fix
// seeds a reserved-id SET with the ids unchanged sections actually emitted.
// The invariant is UNIQUENESS (no duplicate ids in the live DOM); suffixes
// may differ from a full re-render, which is fine.

function noDuplicateIds(ids) {
  const seen = new Set();
  for (const id of ids) {
    assert.ok(!seen.has(id), `duplicate id in DOM: ${id} (ids: ${JSON.stringify(ids)})`);
    seen.add(id);
  }
}

async function renderAndCollect(sections) {
  const container = makeContainer();
  const state = await applySectionUpdates(
    container,
    sections,
    diffSections(sections, new Map()),
    'default',
  );
  return { container, state };
}

async function incrementalEdit(beforeSections, afterSections) {
  const { container, state } = await renderAndCollect(beforeSections);
  // Replay the same DOM (rebuild container children from stored state).
  const container2 = makeContainer();
  for (const entry of state.values()) container2.appendChild(entry.el);
  const state2 = await applySectionUpdates(
    container2,
    afterSections,
    diffSections(afterSections, state),
    'default',
    state,
  );
  return { ids: container2.children.flatMap(extractIds), state: state2 };
}

test('editing the FIRST duplicate section keeps ids unique (2 sections)', async () => {
  const before = [
    { id: '0', startOffset: 0, endOffset: 14, text: '# Dup\nbody a\n' },
    { id: '1', startOffset: 14, endOffset: 28, text: '# Dup\nbody b\n' },
  ];
  const after = [
    { id: '0', startOffset: 0, endOffset: 14, text: '# Dup\nbody A\n' },
    { id: '1', startOffset: 14, endOffset: 28, text: '# Dup\nbody b\n' },
  ];
  const { ids } = await incrementalEdit(before, after);
  noDuplicateIds(ids);
  assert.equal(ids.length, 2);
});

test('editing the FIRST duplicate section keeps ids unique (3 sections)', async () => {
  const before = [
    { id: '0', startOffset: 0, endOffset: 14, text: '# Dup\nbody a\n' },
    { id: '1', startOffset: 14, endOffset: 28, text: '# Dup\nbody b\n' },
    { id: '2', startOffset: 28, endOffset: 42, text: '# Dup\nbody c\n' },
  ];
  const after = [
    { id: '0', startOffset: 0, endOffset: 14, text: '# Dup\nbody A\n' },
    { id: '1', startOffset: 14, endOffset: 28, text: '# Dup\nbody b\n' },
    { id: '2', startOffset: 28, endOffset: 42, text: '# Dup\nbody c\n' },
  ];
  const { ids } = await incrementalEdit(before, after);
  noDuplicateIds(ids);
  assert.equal(ids.length, 3);
});

test('editing the MIDDLE duplicate section keeps ids unique (3 sections)', async () => {
  const before = [
    { id: '0', startOffset: 0, endOffset: 14, text: '# Dup\nbody a\n' },
    { id: '1', startOffset: 14, endOffset: 28, text: '# Dup\nbody b\n' },
    { id: '2', startOffset: 28, endOffset: 42, text: '# Dup\nbody c\n' },
  ];
  const after = [
    { id: '0', startOffset: 0, endOffset: 14, text: '# Dup\nbody a\n' },
    { id: '1', startOffset: 14, endOffset: 28, text: '# Dup\nbody B\n' },
    { id: '2', startOffset: 28, endOffset: 42, text: '# Dup\nbody c\n' },
  ];
  const { ids } = await incrementalEdit(before, after);
  noDuplicateIds(ids);
  assert.equal(ids.length, 3);
});

test('editing the LAST duplicate section keeps ids unique (3 sections)', async () => {
  const before = [
    { id: '0', startOffset: 0, endOffset: 14, text: '# Dup\nbody a\n' },
    { id: '1', startOffset: 14, endOffset: 28, text: '# Dup\nbody b\n' },
    { id: '2', startOffset: 28, endOffset: 42, text: '# Dup\nbody c\n' },
  ];
  const after = [
    { id: '0', startOffset: 0, endOffset: 14, text: '# Dup\nbody a\n' },
    { id: '1', startOffset: 14, endOffset: 28, text: '# Dup\nbody b\n' },
    { id: '2', startOffset: 28, endOffset: 42, text: '# Dup\nbody C\n' },
  ];
  const { ids } = await incrementalEdit(before, after);
  noDuplicateIds(ids);
  assert.equal(ids.length, 3);
});

test('editing the FIRST+SECOND duplicate sections keeps ids unique', async () => {
  const before = [
    { id: '0', startOffset: 0, endOffset: 14, text: '# Dup\nbody a\n' },
    { id: '1', startOffset: 14, endOffset: 28, text: '# Dup\nbody b\n' },
    { id: '2', startOffset: 28, endOffset: 42, text: '# Dup\nbody c\n' },
  ];
  const after = [
    { id: '0', startOffset: 0, endOffset: 14, text: '# Dup\nbody A\n' },
    { id: '1', startOffset: 14, endOffset: 28, text: '# Dup\nbody B\n' },
    { id: '2', startOffset: 28, endOffset: 42, text: '# Dup\nbody c\n' },
  ];
  const { ids } = await incrementalEdit(before, after);
  noDuplicateIds(ids);
  assert.equal(ids.length, 3);
});

test('deleting the LAST duplicate section keeps ids unique', async () => {
  const before = [
    { id: '0', startOffset: 0, endOffset: 14, text: '# Dup\nbody a\n' },
    { id: '1', startOffset: 14, endOffset: 28, text: '# Dup\nbody b\n' },
    { id: '2', startOffset: 28, endOffset: 42, text: '# Dup\nbody c\n' },
  ];
  const after = [
    { id: '0', startOffset: 0, endOffset: 14, text: '# Dup\nbody a\n' },
    { id: '1', startOffset: 14, endOffset: 28, text: '# Dup\nbody b\n' },
  ];
  const { ids } = await incrementalEdit(before, after);
  noDuplicateIds(ids);
  assert.equal(ids.length, 2);
});

test('renaming a DIFFERENT heading to Dup keeps ids unique', async () => {
  const before = [
    { id: '0', startOffset: 0, endOffset: 17, text: '# Other\nbody a\n' },
    { id: '1', startOffset: 17, endOffset: 31, text: '# Dup\nbody b\n' },
    { id: '2', startOffset: 31, endOffset: 45, text: '# Dup\nbody c\n' },
  ];
  const after = [
    { id: '0', startOffset: 0, endOffset: 14, text: '# Dup\nbody a\n' },
    { id: '1', startOffset: 14, endOffset: 28, text: '# Dup\nbody b\n' },
    { id: '2', startOffset: 28, endOffset: 42, text: '# Dup\nbody c\n' },
  ];
  const { ids } = await incrementalEdit(before, after);
  noDuplicateIds(ids);
  assert.equal(ids.length, 3);
});

// MDN: audit follow-up (Fix 4, review-flash-3 re-review) — the
// counter-seeded registry renumbered headings whose base slug was never
// taken: editing the body of `# A` in `["# A", "# B"]` produced `a-1`
// (id JITTER), and `["# Chapter", "# Chapter 1"]` produced the duplicate
// `chapter-1`. The reserved-set registry must keep ids stable when the
// changed section's own ids are free, and never collide with a slug that
// merely LOOKS like a numbered duplicate.
test('editing a body keeps ids STABLE when the slug is free (# A / # B)', async () => {
  const before = [
    { id: '0', startOffset: 0, endOffset: 12, text: '# A\nbody a\n' },
    { id: '1', startOffset: 12, endOffset: 24, text: '# B\nbody b\n' },
  ];
  const after = [
    { id: '0', startOffset: 0, endOffset: 12, text: '# A\nbody A\n' },
    { id: '1', startOffset: 12, endOffset: 24, text: '# B\nbody b\n' },
  ];
  const { ids } = await incrementalEdit(before, after);
  assert.deepEqual(ids, ['a', 'b']);
});

test('# Chapter / # Chapter 1 keeps ids unique and stable (no false duplicate)', async () => {
  const before = [
    { id: '0', startOffset: 0, endOffset: 19, text: '# Chapter\nbody a\n' },
    { id: '1', startOffset: 19, endOffset: 39, text: '# Chapter 1\nbody b\n' },
  ];
  const after = [
    { id: '0', startOffset: 0, endOffset: 19, text: '# Chapter\nbody A\n' },
    { id: '1', startOffset: 19, endOffset: 39, text: '# Chapter 1\nbody b\n' },
  ];
  const { ids } = await incrementalEdit(before, after);
  assert.deepEqual(ids, ['chapter', 'chapter-1']);
});

test('# Version / # Version 1 keeps ids unique and stable', async () => {
  const before = [
    { id: '0', startOffset: 0, endOffset: 19, text: '# Version\nbody a\n' },
    { id: '1', startOffset: 19, endOffset: 40, text: '# Version 1\nbody b\n' },
  ];
  const after = [
    { id: '0', startOffset: 0, endOffset: 19, text: '# Version\nbody A\n' },
    { id: '1', startOffset: 19, endOffset: 40, text: '# Version 1\nbody b\n' },
  ];
  const { ids } = await incrementalEdit(before, after);
  assert.deepEqual(ids, ['version', 'version-1']);
});

test('# Dup 2 / # Dup / # Dup — editing the middle keeps ids unique', async () => {
  const before = [
    { id: '0', startOffset: 0, endOffset: 18, text: '# Dup 2\nbody a\n' },
    { id: '1', startOffset: 18, endOffset: 32, text: '# Dup\nbody b\n' },
    { id: '2', startOffset: 32, endOffset: 46, text: '# Dup\nbody c\n' },
  ];
  const after = [
    { id: '0', startOffset: 0, endOffset: 18, text: '# Dup 2\nbody a\n' },
    { id: '1', startOffset: 18, endOffset: 32, text: '# Dup\nbody B\n' },
    { id: '2', startOffset: 32, endOffset: 46, text: '# Dup\nbody c\n' },
  ];
  const { ids } = await incrementalEdit(before, after);
  noDuplicateIds(ids);
  assert.equal(ids.length, 3);
});

test('full render of # Dup / # Dup / # Dup 1 has no duplicate ids', async () => {
  const sections = [
    { id: '0', startOffset: 0, endOffset: 14, text: '# Dup\nbody a\n' },
    { id: '1', startOffset: 14, endOffset: 28, text: '# Dup\nbody b\n' },
    { id: '2', startOffset: 28, endOffset: 45, text: '# Dup 1\nbody c\n' },
  ];
  const { container } = await renderAndCollect(sections);
  const ids = container.children.flatMap(extractIds);
  noDuplicateIds(ids);
  assert.equal(ids.length, 3);
});
