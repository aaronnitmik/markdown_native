// MDN: pure scroll-sync math — port of StackEdit scrollSync.js section
// interpolation (v5.15.4, Apache-2.0). Kept DOM-free so the interpolation,
// clamping and target computation are unit-testable under Node
// (preview/test/scroll_sync.test.js). The DOM glue lives in main.js.
//
// Coordinates: `top` is the document-space top of a section (the value of
// `el.getBoundingClientRect().top + window.scrollY`), and `anchor` is the
// document point aligned with the sync anchor. MarkdownNative anchors on the
// TOP of the viewport (anchorFraction = 0), so anchor == window.scrollY and
// target scrollTop == sectionTop + height * pos.

// Clamps `value` into [min, max]. NaN maps to `min` (same as the previous
// Math.min/Math.max chain, which produced NaN and then 0 in scrollTo).
export function clamp(value, min, max) {
  if (!(value >= min)) return min;
  return value > max ? max : value;
}

// Position of `anchor` inside a section starting at `top` with `height`.
// Zero-height (empty) sections map to 0 — no division by zero.
export function posInSection(anchor, top, height) {
  if (!(height > 0)) return 0;
  return clamp((anchor - top) / height, 0, 1);
}

// Finds the section containing the anchor and the position inside it.
// `sections`: [{top, height}] in document scroll coordinates.
// The last section is the fallback for anchors below the document content;
// an anchor before the first section clamps to position 0 of section 0.
// An empty layout returns {sectionIdx: 0, posInSection: 0} (the C++ side has
// the equivalent empty-layout guard).
export function sectionCoordsFromAnchor(sections, anchor) {
  if (!sections || sections.length === 0) {
    return { sectionIdx: 0, posInSection: 0 };
  }
  for (let i = 0; i < sections.length; i += 1) {
    const { top, height } = sections[i];
    if (anchor < top + height || i === sections.length - 1) {
      return { sectionIdx: i, posInSection: posInSection(anchor, top, height) };
    }
  }
  return { sectionIdx: 0, posInSection: 0 };
}

// Target window.scrollTop that places section `sectionIdx` at `pos` on the
// viewport anchor. `anchorOffset` = viewportHeight * anchorFraction (0 here).
// Result is clamped to [0, maxScrollTop]; returns null when there is no
// layout or the index is out of range (caller leaves the scroll untouched).
export function targetScrollTop(
  sections,
  sectionIdx,
  pos,
  anchorOffset = 0,
  maxScrollTop = Number.POSITIVE_INFINITY,
) {
  if (!sections || sections.length === 0) return null;
  if (!Number.isInteger(sectionIdx) || sectionIdx < 0 || sectionIdx >= sections.length) {
    return null;
  }
  const { top, height } = sections[sectionIdx];
  const target = top + height * clamp(pos, 0, 1) - anchorOffset;
  return clamp(target, 0, maxScrollTop);
}
