// MDN: preview entry point — wires the ported core to the host page.
// The WebView2 host document loads this bundle and gets:
//  - mdnPreview.boot(container, hostBridge) → starts the pipeline
//  - hostBridge is how the core sends messages back (chrome.webview in
//    WebView2; tests inject a fake bridge)

import { applySectionUpdates, diffSections } from './core/section_pipeline.js';
import { sliceSectionsByUtf8Offsets } from './core/utf8_offsets.js';
import { hostMessages, coreMessages, decodeHostMessage } from './api.js';
import {
  kRenderDebounceMs,
  kMeasureDebounceMs,
  kScrollThrottleMs,
  kPreviewIgnoreAfterRefreshMs,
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
  lastRefreshAt: 0,
  lastRenderMs: undefined,
  lastRttMs: undefined,
  suppressPreviewScrollReports: false, // anti-loop guard for scroll sync
  lastPreviewScrollReportAt: 0,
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

// Maps a preview scrollTop to {sectionIdx, posInSection} — the same linear
// interpolation StackEdit uses (section containing the offset, position
// relative inside it). The anchor is the top of the viewport.
function scrollTopToSectionCoords(scrollTop) {
  const els = sectionElements();
  const containerTop = state.container.getBoundingClientRect().top + window.scrollY;
  const anchor = window.scrollY + window.innerHeight * kScrollAnchorFraction;
  for (let i = 0; i < els.length; i += 1) {
    const top = els[i].getBoundingClientRect().top + window.scrollY - containerTop;
    const height = els[i].offsetHeight;
    if (anchor < top + height || i === els.length - 1) {
      const posInSection = height > 0
        ? Math.min(1, Math.max(0, (anchor - top) / height))
        : 0;
      return { sectionIdx: i, posInSection };
    }
  }
  return { sectionIdx: 0, posInSection: 0 };
}

// Applies {sectionIdx, posInSection} from the editor to the preview scroll.
// The target places the anchor point (the section position the editor's
// first visible line maps to) at the TOP of the preview viewport —
// symmetric with the C++ leg, which anchors on the first visible line.
function applyPreviewScroll(sectionIdx, posInSection) {
  const els = sectionElements();
  if (!els.length || sectionIdx < 0 || sectionIdx >= els.length) return;
  const el = els[sectionIdx];
  const containerTop = state.container.getBoundingClientRect().top + window.scrollY;
  const top = el.getBoundingClientRect().top + window.scrollY - containerTop;
  const target = top + el.offsetHeight * Math.min(1, Math.max(0, posInSection))
    - window.innerHeight * kScrollAnchorFraction;
  // Suppress the scroll-report leg while we scroll programmatically
  // (anti-loop; C++ applies its own settle window on the editor side).
  state.suppressPreviewScrollReports = true;
  window.scrollTo(0, Math.max(0, target));
  setTimeout(() => { state.suppressPreviewScrollReports = false; }, kPreviewIgnoreAfterRefreshMs);
}

// Reports the current preview scroll position to C++ (preview→editor leg).
function reportPreviewScroll() {
  if (!state.bridge || state.suppressPreviewScrollReports) return;
  const now = performance.now();
  if (now - state.lastPreviewScrollReportAt < kScrollThrottleMs) return;
  state.lastPreviewScrollReportAt = now;
  const { sectionIdx, posInSection } = scrollTopToSectionCoords(window.scrollY);
  state.bridge.postMessage(
    JSON.stringify(coreMessages.previewScrolled(sectionIdx, posInSection)),
  );
}

function runRender(item) {
  const { text, sections, instant, receivedAt } = item;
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
      pump();
    });
  };
  pump();
}

function requestRender(item) {
  queuedRender = item;
  pumpRenders();
}

const pendingContent = { item: null };
const debouncedRender = debounce(() => {
  if (!pendingContent.item) return;
  const item = pendingContent.item;
  pendingContent.item = null;
  requestRender(item);
}, kRenderDebounceMs);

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
      }
    });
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
