// MDN: section pipeline — port of StackEdit markdownConversionSvc.js (v5.15.4,
// Apache-2.0). Upstream:
// https://github.com/benweet/stackedit/blob/v5.15.4/src/services/markdownConversionSvc.js
//
// Key ported behavior:
// - text is split into sections by heading boundaries (the split itself is
//   computed C++-side and arrives with the content message);
// - each section's markdown is converted to HTML independently (this is what
//   makes incremental redraw possible);
// - sections are diffed by hash: only changed sections are re-rendered and
//   their DOM nodes replaced in place;
// - every section's HTML is sanitized before insertion (htmlSanitizer.js port).

import { getMarkdownIt } from './markdown_extension.js';
import { sanitizeSectionHtml } from './html_sanitizer.js';

// MDN: section hash — StackEdit used sectionUtils.sectionHash; for the port
// a simple FNV-1a over the section markdown is deterministic and fast.
export function sectionHash(text) {
  let h = 0x811c9dc5;
  for (let i = 0; i < text.length; i += 1) {
    h ^= text.charCodeAt(i);
    h = Math.imul(h, 0x01000193);
  }
  return (h >>> 0).toString(16);
}

// MDN: convert one section's markdown to sanitized HTML.
export async function renderSection(sectionText, presetName) {
  const md = await getMarkdownIt(presetName);
  const rawHtml = md.render(sectionText);
  return sanitizeSectionHtml(rawHtml);
}

// MDN: incremental render — the StackEdit diff-by-hash redraw.
// `sections`: [{id, startOffset, endOffset, text}] (C++ supplies offsets).
// `state`: Map sectionId → {hash, html, el} from the previous render.
// Returns the list of DOM updates to apply: {sectionId, hash, text} for
// changed or new sections and {sectionId, removed: true} for deleted ones.
export function diffSections(sections, previousState) {
  const updates = [];
  const seen = new Set();

  for (const section of sections) {
    seen.add(section.id);
    const hash = sectionHash(section.text);
    const prev = previousState.get(section.id);
    if (!prev || prev.hash !== hash) {
      updates.push({ sectionId: section.id, hash, text: section.text });
    }
  }

  for (const id of previousState.keys()) {
    if (!seen.has(id)) {
      updates.push({ sectionId: id, removed: true });
    }
  }

  return updates;
}

function findSectionElement(container, sectionId) {
  const wanted = String(sectionId);
  for (const el of container.children) {
    if (el.dataset && el.dataset.mdnSection === wanted) {
      return el;
    }
  }
  return null;
}

// MDN: apply updates to the preview DOM. Sections render as
// div.mdn-section siblings inside #mdn-preview-content (mirrors StackEdit's
// div.cl-preview-section).
// `sections`: the complete ordered section list of the current document.
// `previousState`: Map from the previous render (unchanged entries are kept
// and re-ordered, never re-rendered).
// `measure` (optional): called with {renderMs, sections} once all updates
// have been applied — the WYSIWYG budget metric (≤100 ms).
export function applySectionUpdates(
  container,
  sections,
  updates,
  presetName,
  previousState = new Map(),
  measure,
) {
  const startedAt = performance.now();
  const removedIds = [];
  const changed = [];
  for (const update of updates) {
    if (update.removed) {
      removedIds.push(update.sectionId);
    } else {
      changed.push(update);
    }
  }
  for (const id of removedIds) {
    const el = findSectionElement(container, id);
    if (el) el.remove();
  }

  const changedIds = new Set(changed.map((u) => u.sectionId));
  const newState = new Map();
  for (const section of sections) {
    const prev = previousState.get(section.id);
    if (prev && !changedIds.has(section.id)) {
      newState.set(section.id, prev);
    }
  }

  const renderPromises = changed.map((update) =>
    renderSection(update.text, presetName).then((html) => {
      let el = findSectionElement(container, update.sectionId);
      if (!el) {
        el = container.ownerDocument.createElement('div');
        el.className = 'mdn-section';
        el.dataset.mdnSection = String(update.sectionId);
        container.appendChild(el);
      }
      el.innerHTML = html;
      return { sectionId: update.sectionId, hash: update.hash, html, el };
    }),
  );

  return Promise.all(renderPromises).then((results) => {
    for (const r of results) {
      newState.set(r.sectionId, { hash: r.hash, html: r.html, el: r.el });
    }
    // MDN: keep DOM order identical to the section list (new sections used
    // to be appended at the end, which broke the preview order).
    let cursor = container.firstElementChild;
    for (const section of sections) {
      const entry = newState.get(section.id);
      const el = entry && entry.el
        ? entry.el
        : findSectionElement(container, section.id);
      if (!el) continue;
      if (el !== cursor) {
        container.insertBefore(el, cursor || null);
      } else {
        cursor = cursor.nextElementSibling;
      }
    }
    if (measure) {
      measure({
        renderMs: Math.round(performance.now() - startedAt),
        sections: results.length,
      });
    }
    return newState;
  });
}
