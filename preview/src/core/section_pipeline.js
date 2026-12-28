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
import { createSlugRegistry } from './anchors.js';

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
// `sectionStart` (byte offset of the section in the document, optional)
// rides on the render env so token rules can map DOM nodes back to source
// offsets (taskToggle checkboxes, data-mdn-task-offset).
// `slugRegistry` — shared per-document unique-slug registry: sections render
// independently but anchor ids must stay unique ACROSS the document (audit
// fix: two sections with the same heading used to emit duplicate id attrs,
// breaking #anchor navigation for every section after the first).
// `emittedIds` (optional) receives the anchor ids this render emitted
// (section_pipeline stores them per entry to seed later incremental renders).
export async function renderSection(sectionText, presetName, sectionStart = 0, slugRegistry = null, emittedIds = null) {
  const md = await getMarkdownIt(presetName);
  // MDN: audit fix follow-up (CRLF) — markdown-it's `normalize` core rule
  // rewrites \r\n → \n inside state.src, so byte offsets computed FROM
  // state.src drift on CRLF documents. The render env carries the RAW
  // section text (pre-normalization) for token rules that need true byte
  // coordinates (tasklist.js data-mdn-task-offset).
  const env = { mdnSectionStart: sectionStart, mdnSectionText: sectionText };
  if (slugRegistry) env.mdnUniqueSlug = slugRegistry;
  // MDN: Fix 4 — collect the ids this section actually emitted. The
  // registry wraps attrSet in applyAnchors; collecting from it (rather than
  // re-parsing the html) keeps the source of truth in one place.
  const ids = [];
  if (emittedIds && slugRegistry) {
    const inner = slugRegistry;
    const tracking = (text) => {
      const id = inner(text);
      ids.push(id);
      return id;
    };
    // The reserved-set registry is a plain function; nothing else is read here.
    env.mdnUniqueSlug = tracking;
  }
  const rawHtml = md.render(sectionText, env);
  if (emittedIds) {
    emittedIds.push(...ids);
  }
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

  // MDN: audit fix (anchor ids) — one slug registry for the WHOLE document
  // render, shared by every changed section. Previously each renderSection
  // call created its own registry (env.mdnUniqueSlug defaulted inside
  // applyAnchors), so identical headings in different sections collided.
  // MDN: audit follow-up (Fix 4, review-flash-3 re-review) — the registry is
  // seeded with the ids ACTUALLY HELD by unchanged sections (reserved-set,
  // not counters). A re-rendered section therefore cannot emit an id an
  // unchanged section still holds in the DOM, and a freed id (its only
  // holder was re-rendered) is immediately reusable — which also keeps ids
  // STABLE across incremental edits: `["# A", "# B"]` with the body of the
  // first section edited re-emits `a` (the counter variant bumped it to
  // `a-1` even though nothing else held `a`). Uniqueness in every
  // edit-position scenario (edit first/middle/last, delete, rename,
  // insert) is the invariant; suffix assignment now also matches a full
  // re-render for the common unchanged-heading cases.
  const seedIds = [];
  for (const [sectionId, entry] of previousState) {
    if (changedIds.has(sectionId)) continue;
    if (entry && entry.emittedIds) {
      for (const id of entry.emittedIds) seedIds.push(id);
    }
  }
  const slugRegistry = createSlugRegistry(seedIds);
  const renderPromises = changed.map((update) => {
    // MDN: M4 taskToggle — sections need their document start offset so the
    // checkbox marker offsets are absolute, not section-relative.
    const section = sections.find((s) => s.id === update.sectionId);
    const sectionStart = section && section.startOffset !== undefined
      ? section.startOffset
      : 0;
    const emittedIds = [];
    return renderSection(update.text, presetName, sectionStart, slugRegistry, emittedIds).then((html) => {
      let el = findSectionElement(container, update.sectionId);
      if (!el) {
        el = container.ownerDocument.createElement('div');
        el.className = 'mdn-section';
        el.dataset.mdnSection = String(update.sectionId);
        container.appendChild(el);
      }
      el.innerHTML = html;
      // MDN: Fix 4 — keep the ids this section emitted with its entry so
      // the next incremental render can reserve exactly them while this
      // section keeps its DOM node.
      return {
        sectionId: update.sectionId,
        hash: update.hash,
        html,
        el,
        emittedIds,
      };
    });
  });

  return Promise.all(renderPromises).then((results) => {
    for (const r of results) {
      newState.set(r.sectionId, {
        hash: r.hash,
        html: r.html,
        el: r.el,
        emittedIds: r.emittedIds,
      });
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
