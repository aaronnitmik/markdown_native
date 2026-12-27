// MDN: scroll-sync math unit tests — pure interpolation / clamping /
// target-scrollTop logic from src/core/scroll_math.js (no DOM; the DOM glue
// in main.js reads live section heights and delegates here).

import { test } from 'node:test';
import assert from 'node:assert/strict';
import {
  clamp,
  posInSection,
  sectionCoordsFromAnchor,
  targetScrollTop,
} from '../src/core/scroll_math.js';

test('clamp: bounds and NaN', () => {
  assert.equal(clamp(5, 0, 10), 5);
  assert.equal(clamp(-1, 0, 10), 0);
  assert.equal(clamp(11, 0, 10), 10);
  // NaN (e.g. a missing height) maps to the minimum, never propagates.
  assert.equal(clamp(Number.NaN, 0, 10), 0);
});

test('posInSection: linear interpolation inside a section', () => {
  assert.equal(posInSection(100, 100, 200), 0);
  assert.equal(posInSection(200, 100, 200), 0.5);
  assert.equal(posInSection(300, 100, 200), 1);
  // Above the section start / below its end clamp into [0, 1].
  assert.equal(posInSection(50, 100, 200), 0);
  assert.equal(posInSection(400, 100, 200), 1);
});

test('posInSection: zero-height section has no division by zero', () => {
  assert.equal(posInSection(100, 100, 0), 0);
  assert.equal(posInSection(999, 100, 0), 0);
});

const layout = [
  { top: 0, height: 100 },
  { top: 100, height: 200 },
  { top: 300, height: 100 },
];

test('sectionCoordsFromAnchor: anchor inside each section', () => {
  assert.deepEqual(sectionCoordsFromAnchor(layout, 0), { sectionIdx: 0, posInSection: 0 });
  assert.deepEqual(sectionCoordsFromAnchor(layout, 50), { sectionIdx: 0, posInSection: 0.5 });
  assert.deepEqual(sectionCoordsFromAnchor(layout, 200), { sectionIdx: 1, posInSection: 0.5 });
  assert.deepEqual(sectionCoordsFromAnchor(layout, 350), { sectionIdx: 2, posInSection: 0.5 });
});

test('sectionCoordsFromAnchor: boundary anchor goes to the next section', () => {
  // anchor == top + height of section 0 == top of section 1 → section 1 at 0.
  assert.deepEqual(sectionCoordsFromAnchor(layout, 100), { sectionIdx: 1, posInSection: 0 });
});

test('sectionCoordsFromAnchor: anchor below the content clamps into the last section', () => {
  assert.deepEqual(sectionCoordsFromAnchor(layout, 500), { sectionIdx: 2, posInSection: 1 });
});

test('sectionCoordsFromAnchor: empty layout returns zeros', () => {
  assert.deepEqual(sectionCoordsFromAnchor([], 120), { sectionIdx: 0, posInSection: 0 });
  assert.deepEqual(sectionCoordsFromAnchor(null, 120), { sectionIdx: 0, posInSection: 0 });
});

test('targetScrollTop: places the section position at the viewport anchor', () => {
  // section 1 starts at 100, height 200, pos 0.25 → 100 + 50 = 150.
  assert.equal(targetScrollTop(layout, 1, 0.25, 0, 1000), 150);
  // pos is clamped into [0, 1].
  assert.equal(targetScrollTop(layout, 1, 2, 0, 1000), 300);
  assert.equal(targetScrollTop(layout, 1, -1, 0, 1000), 100);
});

test('targetScrollTop: clamps to [0, maxScrollTop]', () => {
  assert.equal(targetScrollTop(layout, 0, 0, 0, 1000), 0);
  // last section end = 400 → clamp to maxScrollTop = 250.
  assert.equal(targetScrollTop(layout, 2, 1, 0, 250), 250);
  // negative target (anchorOffset larger than the position) clamps to 0.
  assert.equal(targetScrollTop(layout, 0, 0, 50, 1000), 0);
});

test('targetScrollTop: anchorOffset shifts the target (non-zero anchor)', () => {
  assert.equal(targetScrollTop(layout, 1, 0.5, 30, 1000), 170);
});

test('targetScrollTop: invalid layout or index returns null', () => {
  assert.equal(targetScrollTop(layout, -1, 0, 0, 1000), null);
  assert.equal(targetScrollTop(layout, 3, 0, 0, 1000), null);
  assert.equal(targetScrollTop(layout, 1.5, 0, 0, 1000), null);
  assert.equal(targetScrollTop([], 0, 0, 0, 1000), null);
});

test('round-trip: editor→preview→editor mapping is stable', () => {
  // Section [100, 300) at anchor 150 → pos 0.25; back to the anchor: 150.
  const { sectionIdx, posInSection: pos } = sectionCoordsFromAnchor(layout, 150);
  assert.equal(sectionIdx, 1);
  assert.equal(targetScrollTop(layout, sectionIdx, pos, 0, 1000), 150);
});
