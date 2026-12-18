// MDN: section pipeline unit tests — diff-by-hash incremental render logic
// on pure data (no DOM; the DOM part of applySectionUpdates runs in WebView2).

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { sectionHash, diffSections } from '../src/core/section_pipeline.js';
import { slugify, createSlugRegistry } from '../src/core/anchors.js';

test('sectionHash is deterministic and distinguishes content', () => {
  const a = sectionHash('# one\n\nbody');
  const b = sectionHash('# one\n\nbody');
  const c = sectionHash('# one\n\nbody changed');
  assert.equal(a, b);
  assert.notEqual(a, c);
});

test('diffSections: first render marks everything new', () => {
  const sections = [
    { id: 's0', startOffset: 0, endOffset: 10, text: '# a' },
    { id: 's1', startOffset: 10, endOffset: 20, text: '# b' },
  ];
  const updates = diffSections(sections, new Map());
  assert.equal(updates.length, 2);
  assert.ok(updates.every((u) => !u.removed && u.hash));
});

test('diffSections: only changed sections re-render', () => {
  const before = new Map([
    ['s0', { hash: sectionHash('# a'), html: '<h1>a</h1>' }],
    ['s1', { hash: sectionHash('# b'), html: '<h1>b</h1>' }],
  ]);
  const sections = [
    { id: 's0', startOffset: 0, endOffset: 10, text: '# a' },
    { id: 's1', startOffset: 10, endOffset: 20, text: '# b CHANGED' },
  ];
  const updates = diffSections(sections, before);
  assert.equal(updates.length, 1);
  assert.equal(updates[0].sectionId, 's1');
});

test('diffSections: deleted sections are reported removed', () => {
  const before = new Map([
    ['s0', { hash: sectionHash('# a'), html: '' }],
    ['s1', { hash: sectionHash('# b'), html: '' }],
  ]);
  const sections = [{ id: 's0', startOffset: 0, endOffset: 10, text: '# a' }];
  const updates = diffSections(sections, before);
  assert.equal(updates.length, 1);
  assert.equal(updates[0].sectionId, 's1');
  assert.equal(updates[0].removed, true);
});

test('slugify: pandoc-style slugs', () => {
  assert.equal(slugify('Hello, World!'), 'hello-world');
  assert.equal(slugify('  Multiple   Spaces  '), 'multiple-spaces');
  // MDN: em-dash is punctuation and gets REMOVED (not replaced by '-'),
  // surrounding spaces collapse into a single '-'.
  assert.equal(slugify('Заголовок — с тире'), 'заголовок-с-тире');
});

test('createSlugRegistry: duplicates get -1, -2 suffixes', () => {
  const unique = createSlugRegistry();
  assert.equal(unique('Heading'), 'heading');
  assert.equal(unique('Heading'), 'heading-1');
  assert.equal(unique('Heading'), 'heading-2');
  assert.equal(unique('Other'), 'other');
});
