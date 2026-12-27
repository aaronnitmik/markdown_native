// Unit tests for the M4 taskToggle click→offset mapping: the preview-side
// scan that turns a checkbox ordinal into a UTF-8 byte offset of the
// "[ ]"/"[x]" marker inside its section. Mirrors main.js
// nthTaskMarkerByteOffset (kept in sync by hand — main.js is a bundled
// module, so the test re-implements the pure scan from the same spec).
import { test } from 'node:test';
import assert from 'node:assert/strict';

const TASK_MARKER_RE = /^(\s*(?:[-*+]|\d+[.)])\s+)\[([ xX])\]/gm;

function nthTaskMarkerByteOffset(sectionText, ordinal) {
  TASK_MARKER_RE.lastIndex = 0;
  let seen = -1;
  let m = null;
  while ((m = TASK_MARKER_RE.exec(sectionText)) !== null) {
    seen += 1;
    if (seen === ordinal) {
      const markerStartUtf16 = m.index + m[1].length;
      let bytes = 0;
      for (let i = 0; i < markerStartUtf16; i += 1) {
        const codePoint = sectionText.codePointAt(i);
        bytes += codePoint <= 0x7f ? 1 : codePoint <= 0x7ff ? 2 : codePoint <= 0xffff ? 3 : 4;
        if (codePoint > 0xffff) i += 1;
      }
      return { byteOffset: bytes, length: m[0].length - m[1].length };
    }
  }
  return null;
}

test('first unchecked task marker in an ASCII section', () => {
  const text = '# Heading\n\n- [ ] first task\n- [x] second task\n';
  const marker = nthTaskMarkerByteOffset(text, 0);
  assert.ok(marker);
  // The marker '[' sits right after "- ".
  assert.equal(marker.byteOffset, text.indexOf('['));
  assert.equal(marker.length, 3); // "[ ]"
});

test('ordinal picks the Nth marker across bullets and ordered lists', () => {
  const text = '- [ ] a\n1. [x] b\n* [ ] c\n';
  const second = nthTaskMarkerByteOffset(text, 1);
  assert.ok(second);
  const expected = text.indexOf('[', text.indexOf(']') + 1);
  assert.equal(second.byteOffset, expected);
  const third = nthTaskMarkerByteOffset(text, 2);
  assert.ok(third);
  assert.equal(third.byteOffset, text.lastIndexOf('['));
});

test('non-ASCII text before the bullet shifts the byte offset', () => {
  // Cyrillic heading (12 UTF-8 bytes for 6 UTF-16 units) before the bullet:
  // marker '[' at UTF-16 index 10, but byte offset 16 (12 + 1 + 1 + 2).
  const text = 'Привет\n\n- [x] done\n';
  const marker = nthTaskMarkerByteOffset(text, 0);
  assert.ok(marker);
  assert.equal(text.indexOf('['), 10); // UTF-16 index
  assert.equal(marker.byteOffset, 16); // UTF-8 byte offset
  assert.notEqual(marker.byteOffset, text.indexOf('[')); // byte ≠ UTF-16 index
});

test('emoji (surrogate pair) before the bullet counts as 4 bytes', () => {
  // '🚀 header\n\n- [ ] launch': rocket = 4 bytes / 2 UTF-16 units.
  // Marker '[' at UTF-16 index 13, byte offset 15 (4 + 7 + 1 + 1 + 2).
  const text = '🚀 header\n\n- [ ] launch\n';
  const marker = nthTaskMarkerByteOffset(text, 0);
  assert.ok(marker);
  assert.equal(text.indexOf('['), 13); // UTF-16 index
  assert.equal(marker.byteOffset, 15); // UTF-8 bytes
});

test('markers inside indented or nested content are not skipped', () => {
  const text = '  - [ ] indented task\n';
  const marker = nthTaskMarkerByteOffset(text, 0);
  assert.ok(marker);
  assert.equal(marker.byteOffset, text.indexOf('['));
});

test('a paragraph that merely mentions [x] is not a marker', () => {
  const text = 'Some text mentioning [x] inline.\n\n- [ ] real task\n';
  const first = nthTaskMarkerByteOffset(text, 0);
  assert.ok(first);
  // The paragraph mention must NOT match: no list bullet precedes it.
  assert.equal(first.byteOffset, text.indexOf('[', text.indexOf('inline')));
});

test('unknown ordinal returns null', () => {
  const text = '- [ ] only one\n';
  assert.equal(nthTaskMarkerByteOffset(text, 1), null);
  assert.equal(nthTaskMarkerByteOffset('', 0), null);
});
