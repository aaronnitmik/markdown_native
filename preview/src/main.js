// MDN: preview entry point — wires the ported core to the host page.
// The WebView2 host document loads this bundle and gets:
//  - mdnPreview.boot(container, hostBridge) → starts the pipeline
//  - hostBridge is how the core sends messages back (chrome.webview in
//    WebView2; tests inject a fake bridge)

import { applySectionUpdates, diffSections } from './core/section_pipeline.js';
import { sliceSectionsByUtf8Offsets } from './core/utf8_offsets.js';
import { buildExportDocument, exportTitleFromPath } from './core/export_document.js';
import { sectionCoordsFromAnchor, targetScrollTop } from './core/scroll_math.js';
import { classifyLinkHref } from './core/link_policy.js';
import { hostMessages, coreMessages, decodeHostMessage } from './api.js';
import {
  kRenderDebounceMs,
  kMeasureDebounceMs,
  kScrollThrottleMs,
  kPreviewIgnoreAfterRefreshMs,
  kAnchorScrollMs,
} from './core/constants.js';

// MDN: tiny debounce (no lodash; StackEdit used utils.debounce).
function debounce(fn, wait) {
  let timer = null;
  let lastArgs = [];
  const debounced = (...args) => {
    lastArgs = args;
    clearTimeout(timer);
    timer = setTimeout(() => {
      timer = null;
      fn(...lastArgs);
    }, wait);
  };
  debounced.cancel = () => {
    clearTimeout(timer);
    timer = null;
  };
  debounced.flush = () => {
    if (timer === null) return;
    clearTimeout(timer);
    timer = null;
    fn(...lastArgs);
  };
  return debounced;
}

// MDN: pipeline state.
const state = {
  container: null,
  bridge: null, // {postMessage(json)}
  sectionsState: new Map(), // sectionId → {hash, html, el}
  preset: 'default',
  theme: 'light',
  filePath: '', // MDN: last setContent filePath — export document title (P1.4)
  lastRefreshAt: 0,
  lastRenderMs: undefined,
  lastRttMs: undefined,
  suppressPreviewScrollReports: false, // anti-loop guard for scroll sync
  suppressPreviewScrollTimer: null,
  lastPreviewScrollReportAt: 0,
  // MDN: M4 taskToggle — the last rendered content item keeps the section
  // list (id → {startOffset, endOffset, text}) so a checkbox click can be
  // mapped back to a source byte offset.
  lastContent: null,
  // MDN: Fix 5 (review-ergo-5 blocker 2) — the active showNotice element (null
  // while a document render is on screen). state.sectionsState is reset and
  // the container holds only this element until the next setContent.
  noticeEl: null,
};

function applyTheme(theme) {
  state.theme = theme === 'dark' ? 'dark' : 'light';
  const doc = state.container && state.container.ownerDocument;
  const root = (doc && doc.documentElement) ||
    (typeof document !== 'undefined' ? document.documentElement : null);
  if (root) root.dataset.theme = state.theme;
}

function emitSectionsChanged() {
  const sections = [];
  const toc = [];
  state.container.querySelectorAll('.mdn-section').forEach((el) => {
    sections.push({ id: el.dataset.mdnSection, height: el.offsetHeight });
    el.querySelectorAll('h1,h2,h3,h4,h5,h6').forEach((h) => {
      toc.push({
        level: Number(h.tagName.slice(1)),
        title: h.textContent,
        slug: h.id,
      });
    });
  });
  const text = state.container.textContent || '';
  const previewStats = {
    characters: text.length,
    words: (text.match(/\S+/g) || []).length,
    paragraphs: state.container.querySelectorAll('p').length,
  };
  // MDN: budget fields ride the sectionsChanged message (consumed by the
  // C++ side for the DoD §15.3 log line; harmless for older hosts).
  if (state.lastRenderMs !== undefined) {
    previewStats.renderMs = state.lastRenderMs;
    previewStats.rttMs = state.lastRttMs;
  }
  state.bridge.postMessage(
    JSON.stringify(coreMessages.sectionsChanged({ sections, toc, previewStats })),
  );
}

const debouncedEmitSections = debounce(emitSectionsChanged, kMeasureDebounceMs);

// MDN: scroll-sync helpers (port of StackEdit scrollSync.js).
// Section DOM elements in document order; heights come from the live layout.
function sectionElements() {
  return Array.from(state.container.querySelectorAll('.mdn-section'));
}

// The anchor point used by BOTH legs of the scroll sync: the TOP of the
// viewport (the first visible line ↔ the top pixel of the preview).
// MDN: StackEdit anchored a third of the viewport down — valid there
// because both of its panes measured in PIXELS. Here the editor anchor is
// in LINES (~9 lines for a third of the screen) while the preview anchor
// in PIXELS (~250px) — different document points, and the asymmetric
// offsets stacked up: with the editor scrolled fully to the top, the
// editor leg still reported posInSection ≈ 0.39 and the preview never
// returned to the top of the document. Syncing the top makes both legs
// agree exactly.
const kScrollAnchorFraction = 0;

// MDN: the linear interpolation / clamping math is pure and lives in
// core/scroll_math.js (unit-tested in preview/test/scroll_sync.test.js);
// the helpers below only measure the live DOM. `sectionLayout` returns
// [{top, height}] in document scroll coordinates relative to the container.
function sectionLayout() {
  const els = sectionElements();
  const container = state.container;
  if (!container || !els.length) return [];
  const containerTop = container.getBoundingClientRect().top + window.scrollY;
  return els.map((el) => ({
    top: el.getBoundingClientRect().top + window.scrollY - containerTop,
    height: el.offsetHeight,
  }));
}

// MDN: maximum window.scrollY — the browser clamps scrollTo to this too;
// compute it here so scroll_math can clamp the target explicitly.
function maxScrollTop() {
  const doc = state.container && state.container.ownerDocument;
  const root = (doc && doc.documentElement) ||
    (typeof document !== 'undefined' ? document.documentElement : null);
  const scrollHeight = root ? root.scrollHeight : 0;
  return Math.max(0, scrollHeight - window.innerHeight);
}

// Maps a preview scrollTop to {sectionIdx, posInSection} — the same linear
// interpolation StackEdit uses (section containing the offset, position
// relative inside it). The anchor is the top of the viewport.
function scrollTopToSectionCoords(scrollTop) {
  const anchor = scrollTop + window.innerHeight * kScrollAnchorFraction;
  return sectionCoordsFromAnchor(sectionLayout(), anchor);
}

// Applies {sectionIdx, posInSection} from the editor to the preview scroll.
// The target places the anchor point (the section position the editor's
// first visible line maps to) at the TOP of the preview viewport —
// symmetric with the C++ leg, which anchors on the first visible line.
function applyPreviewScroll(sectionIdx, posInSection) {
  const target = targetScrollTop(
    sectionLayout(),
    sectionIdx,
    posInSection,
    window.innerHeight * kScrollAnchorFraction,
    maxScrollTop(),
  );
  if (target === null) return;
  // Suppress the scroll-report leg while we scroll programmatically
  // (anti-loop; C++ applies its own settle window on the editor side).
  // MDN: one timer at a time — a second programmatic scroll extends the
  // window instead of letting the first timer clear the flag early.
  state.suppressPreviewScrollReports = true;
  if (state.suppressPreviewScrollTimer !== null) {
    clearTimeout(state.suppressPreviewScrollTimer);
  }
  state.suppressPreviewScrollTimer = setTimeout(() => {
    state.suppressPreviewScrollTimer = null;
    state.suppressPreviewScrollReports = false;
  }, kPreviewIgnoreAfterRefreshMs);
  window.scrollTo(0, target);
}

// Reports the current preview scroll position to C++ (preview→editor leg).
function reportPreviewScroll() {
  if (!state.bridge || state.suppressPreviewScrollReports) return;
  const now = performance.now();
  if (now - state.lastPreviewScrollReportAt < kScrollThrottleMs) return;
  state.lastPreviewScrollReportAt = now;
  const { sectionIdx, posInSection } = scrollTopToSectionCoords(window.scrollY);
  // MDN: §10 full — scroll-spy: the last heading at/above the viewport
  // anchor drives the TOC's active-row highlight (empty string = none).
  const anchorY = window.scrollY + window.innerHeight * kScrollAnchorFraction;
  let activeHeading = '';
  state.container
    .querySelectorAll('h1,h2,h3,h4,h5,h6')
    .forEach((h) => {
      if (h.id && h.getBoundingClientRect().top <= anchorY) {
        activeHeading = h.id;
      }
    });
  state.bridge.postMessage(
    JSON.stringify(
      coreMessages.previewScrolled(sectionIdx, posInSection, activeHeading),
    ),
  );
}

// MDN: backlog P1.10 — link clicks in the preview. The preview never navigates:
// a fragment link scrolls inside the preview (animated, kAnchorScrollMs),
// an http(s) link is posted to C++ as linkClick (the C++ allowlist is the
// security gate and opens it in the system browser), and anything else
// (javascript:, file:, shell:, ms-*, relative paths, ...) is cancelled and
// ignored. See core/link_policy.js and preview/test/url_safety.test.js.
let anchorScrollFrame = null;

function anchorTargetElement(container, rawId) {
  if (!container || !rawId) return null;
  const doc = container.ownerDocument;
  if (!doc) return null;
  let id = rawId;
  try {
    id = decodeURIComponent(rawId);
  } catch (err) {
    // malformed percent escape: keep the raw fragment
  }
  const el = doc.getElementById(id);
  if (el && (el === container || container.contains(el))) return el;
  return null;
}

function scrollToAnchor(container, rawId) {
  const el = anchorTargetElement(container, rawId);
  if (!el) return;
  const doc = container.ownerDocument;
  const root = (doc && doc.documentElement) ||
    (typeof document !== 'undefined' ? document.documentElement : null);
  const maxTop = Math.max(0, (root ? root.scrollHeight : 0) - window.innerHeight);
  const target = Math.max(0, Math.min(el.getBoundingClientRect().top + window.scrollY, maxTop));
  const start = window.scrollY;
  const distance = target - start;
  const duration = Math.max(0, kAnchorScrollMs);
  if (anchorScrollFrame !== null) {
    cancelAnimationFrame(anchorScrollFrame);
    anchorScrollFrame = null;
  }
  if (duration === 0 || typeof requestAnimationFrame !== 'function') {
    window.scrollTo(0, target);
    return;
  }
  const startedAt = performance.now();
  const step = (now) => {
    anchorScrollFrame = null;
    const progress = Math.min(1, (now - startedAt) / duration);
    // ease-out cubic: fast start, soft landing
    const eased = 1 - (1 - progress) ** 3;
    window.scrollTo(0, start + distance * eased);
    if (progress < 1) anchorScrollFrame = requestAnimationFrame(step);
  };
  anchorScrollFrame = requestAnimationFrame(step);
}

// MDN: M4 taskToggle — a checkbox click in the preview rewrites the source.
// MDN: audit fix 2026-12-28 (Ergo P1-1) — the checkbox now carries the REAL
// document byte offset of its '[' marker (data-mdn-task-offset, computed at
// render time from markdown-it token positions in tasklist.js). The old
// ordinal → regex re-scan (TASK_MARKER_RE / nthTaskMarkerByteOffset)
// diverged from markdown-it: task items inside blockquotes matched the
// regex but not the parser, markers inside fenced/indented code blocks
// matched the regex as if they were real task items, and every divergence
// rewrote the WRONG character in the source. taskToggle{offset, checked}
// goes to C++, which applies the edit inside one undo action. The DOM
// checkbox is NOT flipped here: C++ pushes the updated text back and the
// re-render moves the checkbox. The offsets must be UTF-8 BYTES (C++
// coordinates) — the conversion happens in tasklist.js at render time.

function routeTaskClick(event) {
  const target = event.target;
  const input = target && target.tagName === 'INPUT' && target.type === 'checkbox'
    ? target
    : null;
  if (!input || !state.container || !state.container.contains(input)) return;
  if (!state.lastContent) return;
  // MDN: audit fix 2026-12-28 (Ergo P1-1) — the click no longer needs the
  // section text (offsets are computed at render time), but the section
  // lookup stays: it proves the checkbox belongs to the CURRENT document
  // render (stale DOM after a fast re-render cannot post an edit), AND it
  // supplies the CURRENT section start: data-mdn-task-offset is
  // SECTION-RELATIVE (review-flash-3 blocker 1 — an absolute offset baked
  // at render time went stale when an earlier section changed length and
  // this one kept its old DOM; the click flipped a neighboring marker).
  const sectionEl = input.closest('.mdn-section');
  const sectionId = sectionEl && sectionEl.dataset ? sectionEl.dataset.mdnSection : null;
  const section = state.lastContent.sections.find((s) => String(s.id) === String(sectionId));
  if (!section) return;
  const rawOrdinal = input.getAttribute('data-mdn-task-index');
  const ordinal = rawOrdinal === null ? NaN : Number(rawOrdinal);
  const wasMarked = input.getAttribute('data-mdn-task-marked') === '1';
  if (!Number.isInteger(ordinal) || ordinal < 0) return;
  // MDN: getAttribute returns null when the attribute is absent (offset
  // could not be verified at render time) — Number(null) is 0 and would
  // silently post a bogus edit candidate; the explicit null check keeps
  // the promised warning real.
  const rawOffset = input.getAttribute('data-mdn-task-offset');
  const sectionRelative = rawOffset === null ? NaN : Number(rawOffset);
  if (!Number.isInteger(sectionRelative) || sectionRelative < 0) {
    console.warn('[mdn-preview] taskToggle: checkbox carries no source offset');
    return;
  }
  const startOffset = Number(section.startOffset) || 0;
  const absolute = sectionRelative + startOffset;
  const nextChecked = !wasMarked;
  if (state.bridge && typeof state.bridge.postMessage === 'function') {
    state.bridge.postMessage(JSON.stringify(coreMessages.taskToggle(absolute, nextChecked)));
  }
}


function routeLinkClick(event) {
  const target = event.target;
  const anchor = target && typeof target.closest === 'function'
    ? target.closest('a[href]')
    : null;
  if (!anchor || !state.container || !state.container.contains(anchor)) return;
  const href = anchor.getAttribute('href') || '';
  const decision = classifyLinkHref(href);
  event.preventDefault();
  if (decision.kind === 'anchor') {
    scrollToAnchor(state.container, decision.id);
    return;
  }
  if (decision.kind === 'external') {
    if (state.bridge && typeof state.bridge.postMessage === 'function') {
      state.bridge.postMessage(JSON.stringify(coreMessages.linkClick(decision.url)));
    }
    return;
  }
  console.warn('[mdn-preview] blocked link click:', href);
}

// MDN: Fix 5 (review-ergo-5 blocker 2) — render epoch. showNotice clears the
// preview asynchronously of any in-flight render: the render captures the
// epoch when it starts and drops its result if a notice superseded it, so a
// slow render can never put stale sections back on screen or emit
// sectionsChanged after the notice.
let renderEpoch = 0;

// MDN: removes every child element (section divs and/or the notice div). Works
// on the real DOM and on the Node test shim (no textContent setter needed).
function clearPreviewContent() {
  const container = state.container;
  if (!container) return;
  while (container.firstElementChild) {
    container.removeChild(container.firstElementChild);
  }
}

// MDN: Fix 5 (review-ergo-5 blocker 2) — dedicated showNotice channel. The
// old fake setContent{sections:[]} rendered nothing and the text was lost; a
// notice is NOT a document: clear the rendered sections/DOM, show `text` as
// one .mdn-notice div (textContent — never innerHTML: the text is plain),
// cancel pending/debounced renders, and do NOT emit sectionsChanged (there
// are no sections or stats to report). Scroll-sync is left untouched.
function showNotice(text, kind) {
  renderEpoch += 1;
  pendingContent.item = null;
  debouncedRender.cancel();
  debouncedEmitSections.cancel();
  queuedRender = null;
  state.sectionsState = new Map();
  state.lastContent = null;
  state.lastRefreshAt = performance.now();
  state.noticeEl = null;
  clearPreviewContent();
  const container = state.container;
  if (!container) return;
  const doc = container.ownerDocument;
  const el = doc && typeof doc.createElement === 'function' ? doc.createElement('div') : null;
  if (!el) return;
  el.className = 'mdn-notice';
  el.textContent = typeof text === 'string' ? text : '';
  if (typeof kind === 'string' && kind) {
    el.setAttribute('data-mdn-notice-kind', kind);
  }
  container.appendChild(el);
  state.noticeEl = el;
}

function runRender(item) {
  const { text, sections, instant, receivedAt } = item;
  const epoch = renderEpoch;
  // MDN: Fix 5 — a document render supersedes a visible notice: drop the
  // .mdn-notice element before the sections take over the container.
  if (state.noticeEl) {
    const staleNotice = state.noticeEl;
    state.noticeEl = null;
    if (staleNotice.parentNode && typeof staleNotice.parentNode.removeChild === 'function') {
      staleNotice.parentNode.removeChild(staleNotice);
    } else if (typeof staleNotice.remove === 'function') {
      staleNotice.remove();
    }
  }
  state.lastContent = { text, sections };
  const updates = diffSections(sections, state.sectionsState);
  return applySectionUpdates(
    state.container,
    sections,
    updates,
    state.preset,
    state.sectionsState,
    (m) => {
      // MDN: WYSIWYG budget metric (keystroke → paint ≤ 100 ms).
      // Reported back to C++ with sectionsChanged; C++ adds the C++-side
      // (debounce + JSON + PostWebMessageAsJson) leg and logs the full RTT.
      state.lastRenderMs = m.renderMs;
      state.lastRenderSections = m.sections;
    },
  ).then((newState) => {
    if (epoch !== renderEpoch) {
      // MDN: Fix 5 — a showNotice superseded this render while it was in
      // flight (renders are serialized by pumpRenders, so a render epoch can
      // only change through showNotice). Drop the result: the stale render
      // already inserted/updated section elements inside applySectionUpdates
      // — strip them and put the notice back if one is active. The next
      // document render starts from an empty sectionsState and rebuilds every
      // section, so clearing here loses nothing.
      const container = state.container;
      clearPreviewContent();
      if (state.noticeEl) {
        if (container) container.appendChild(state.noticeEl);
      }
      return;
    }
    state.sectionsState = newState;
    state.lastRefreshAt = performance.now();
    state.lastRttMs = Math.round(performance.now() - receivedAt);
    if (instant) emitSectionsChanged();
    else debouncedEmitSections();
  });
}

// MDN: renders are serialized with latest-wins semantics so a slow earlier
// render cannot overwrite a newer one in the DOM.
let renderActive = false;
let queuedRender = null;

function pumpRenders() {
  if (renderActive) return;
  renderActive = true;
  const pump = () => {
    if (!queuedRender) {
      renderActive = false;
      return;
    }
    const current = queuedRender;
    queuedRender = null;
    runRender(current).then(pump, (err) => {
      console.error('[mdn-preview] render failed', err);
      // MDN: a failed render MUST reach the host log — a silent exception
      // here made the preview look "dead" with no diagnostic trail (the
      // tasklist env bug was found exactly this way). Report through a
      // dedicated type so the host can log it at ERROR level.
      try {
        state.bridge.postMessage(
          JSON.stringify(coreMessages.renderError(
            err && err.message ? err.message : String(err),
          ))
        );
      } catch {
        /* ignore */
      }
      pump();
    });
  };
  pump();
}

function requestRender(item) {
  queuedRender = item;
  pumpRenders();
}

// MDN: backlog P1.4 — HTML export. The render lives in this WebView2 DOM, so
// the host asks us for the finished document: flush the pending debounce,
// wait for the serialized render pump to drain, then clone the rendered
// sections and wrap them in a standalone document (inline CSS from the host
// page <style>, task-list checkboxes forced disabled). The result goes back
// as exportHtml; C++ writes the file.
async function exportCurrentDocument() {
  debouncedRender.flush();
  // Latest-wins render queue: wait until the in-flight render and any queued
  // one finish so the DOM matches the newest buffer text.
  while (renderActive || queuedRender) {
    await new Promise((resolve) => setTimeout(resolve, 0));
  }
  const container = state.container;
  const doc = container && container.ownerDocument;
  if (!container || !doc) return;
  // MDN: Fix 5 (review-flash-6 major) — the host gates export on its own
  // encoding checks, but the notice may have arrived AFTER that gate (race
  // with a pending push). Never write the encoding notice as a document.
  if (state.noticeEl) {
    console.warn('[mdn-preview] export refused: encoding notice is visible');
    return;
  }
  const body = container.cloneNode(true);
  // MDN: checkboxes stay clickable in the preview, disabled in the export.
  body.querySelectorAll('input[type="checkbox"]').forEach((input) => {
    input.setAttribute('disabled', '');
  });
  const css = Array.from(doc.querySelectorAll('style'))
    .map((el) => el.textContent || '')
    .join('\n');
  const html = buildExportDocument({
    bodyHtml: body.innerHTML,
    css,
    title: exportTitleFromPath(state.filePath),
    theme: state.theme,
  });
  state.bridge.postMessage(JSON.stringify(coreMessages.exportHtml(html)));
}

const pendingContent = { item: null };
const debouncedRender = debounce(() => {
  if (!pendingContent.item) return;
  const item = pendingContent.item;
  pendingContent.item = null;
  requestRender(item);
}, kRenderDebounceMs);

// MDN: bundle build marker — the host's live-debug probe reads this to
// detect a stale cached bundle (remove with the probe).
// MDN: bundle build marker — kept for live diagnosis of stale cached
// bundles (the host can read it via ExecuteScript when investigating).
window.__MDN_BUNDLE_V = 'fix-env-1';

export function boot(container, bridge, options = {}) {
  state.container = container;
  state.bridge = bridge;
  state.preset = options.preset || 'default';
  applyTheme(options.theme || 'light');

  if (typeof chrome !== 'undefined' && chrome.webview) {
    // WebView2 host wiring.
    chrome.webview.addEventListener('message', (event) => {
      const receivedAt = performance.now();
      const msg = decodeHostMessage(event.data);
      if (!msg) return;
      if (msg.type === 'setContent') {
        const text = typeof msg.text === 'string' ? msg.text : '';
        if (typeof msg.filePath === 'string') state.filePath = msg.filePath;
        // MDN: C++ sends UTF-8 byte offsets; convert them to JS indices before
        // slicing (Cyrillic/non-ASCII text used to split at the wrong spot).
        const sections = sliceSectionsByUtf8Offsets(text, msg.sections || []);
        if (msg.preset) state.preset = msg.preset;
        if (msg.theme) applyTheme(msg.theme);
        const item = { text, sections, instant: !!msg.instant, receivedAt };
        if (item.instant) {
          pendingContent.item = null;
          debouncedRender.cancel();
          requestRender(item);
        } else {
          pendingContent.item = item;
          debouncedRender();
        }
      } else if (msg.type === 'editorScrolled') {
        // MDN: scroll-sync editor→preview leg: map
        // {sectionIdx, posInSection} to a preview scrollTop and apply it
        // without animation (throttling happens on the C++ side).
        applyPreviewScroll(msg.sectionIdx, msg.posInSection);
      } else if (msg.type === 'setTheme') {
        applyTheme(msg.theme);
      } else if (msg.type === 'scrollToAnchor') {
        // MDN: review2-flash P1 — the C++ TOC panel clicked a heading: the
        // editor half already scrolled Scintilla; this is the preview half
        // of the §10 "click TOC scrolls both panes" contract. scrollToAnchor
        // (link-click path) animates to the element with this id.
        if (typeof msg.id === 'string' && msg.id) {
          scrollToAnchor(state.container, msg.id);
        }
      } else if (msg.type === 'requestExport') {
        // MDN: backlog P1.4 — export the current render (host waits for
        // exportHtml; C++ owns the save dialog and the file write).
        exportCurrentDocument().catch((err) => {
          console.error('[mdn-preview] export failed', err);
        });
      } else if (msg.type === 'showNotice') {
        // MDN: Fix 5 (review-ergo-5 blocker 2) — dedicated notice channel:
        // the host cannot preview this buffer (e.g. non-UTF-8 encoding) and
        // asks the preview to show one plain notice instead of a document.
        showNotice(msg.text, msg.kind);
      }
    });
  }

  // MDN: backlog P1.10 — link clicks: no link in the preview may navigate the
  // WebView; anchors scroll locally, http(s) goes to C++ (system browser),
  // everything else is cancelled and ignored.
  if (typeof container.addEventListener === 'function') {
    container.addEventListener('click', routeLinkClick);
    container.addEventListener('auxclick', (event) => {
      if (event.button === 1) routeLinkClick(event);
    });
    // MDN: M4 taskToggle — checkboxes toggle the SOURCE marker; the click
    // listener must run BEFORE the checkbox state flips visually... it
    // cannot (browsers flip first), so routeTaskClick reads the SOURCE
    // state from data-mdn-task-marked, not from input.checked.
    container.addEventListener('click', routeTaskClick);
  }

  // MDN: preview scroll listener — the preview→editor leg of the scroll
  // sync. The preview scrolls the window; one listener (the old code attached
  // window AND body via closest('body')).
  if (typeof container.addEventListener === 'function') {
    const onScroll = () => {
      if (state.suppressPreviewScrollReports) return;
      reportPreviewScroll();
    };
    if (typeof window !== 'undefined' && window.addEventListener) {
      window.addEventListener('scroll', onScroll, { passive: true });
    } else {
      container.addEventListener('scroll', onScroll, { passive: true });
    }
  }

  // MDN: expose a programmatic API for the host page and tests.
  return {
    render: (text, sections, instant = false) => requestRender({
      text,
      sections,
      instant,
      receivedAt: performance.now(),
    }),
    get sectionsState() {
      return state.sectionsState;
    },
  };
}
