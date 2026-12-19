// MDN: preview entry point — wires the ported core to the host page.
// The WebView2 host document loads this bundle and gets:
//  - mdnPreview.boot(container, hostBridge) → starts the pipeline
//  - hostBridge is how the core sends messages back (chrome.webview in
//    WebView2; tests inject a fake bridge)

import { applySectionUpdates, diffSections } from './core/section_pipeline.js';
import { applyTasklist } from './core/tasklist.js';
import { createSlugRegistry, applyAnchors } from './core/anchors.js';
import { getMarkdownIt } from './core/markdown_extension.js';
import { hostMessages, coreMessages, decodeHostMessage } from './api.js';
import {
  kRenderDebounceMs,
  kMeasureDebounceMs,
  kPreviewIgnoreAfterRefreshMs,
} from './core/constants.js';

// MDN: tiny debounce (no lodash; StackEdit used utils.debounce).
function debounce(fn, wait) {
  let timer = null;
  const debounced = (...args) => {
    clearTimeout(timer);
    timer = setTimeout(() => {
      timer = null;
      fn(...args);
    }, wait);
  };
  debounced.cancel = () => clearTimeout(timer);
  debounced.flush = () => {
    clearTimeout(timer);
    if (timer) fn();
    timer = null;
  };
  return debounced;
}

// MDN: pipeline state.
const state = {
  container: null,
  bridge: null, // {postMessage(json)}
  sectionsState: new Map(), // sectionId → {hash, html}
  preset: 'default',
  theme: 'light',
  lastRefreshAt: 0,
  onSectionsChanged: null,
  suppressPreviewScrollReports: false, // anti-loop guard for scroll sync
};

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
  const { sectionIdx, posInSection } = scrollTopToSectionCoords(window.scrollY);
  state.bridge.postMessage(
    JSON.stringify(coreMessages.previewScrolled(sectionIdx, posInSection)),
  );
}

function scheduleRender(text, sections, instant) {
  const sentAt = performance.now();
  const updates = diffSections(sections, state.sectionsState);
  applySectionUpdates(state.container, updates, state.preset, (m) => {
    // MDN: WYSIWYG budget metric (keystroke → paint ≤ 100 ms).
    // Reported back to C++ with sectionsChanged; C++ adds the C++-side
    // (debounce + JSON + PostWebMessageAsJson) leg and logs the full RTT.
    state.lastRenderMs = m.renderMs;
    state.lastRenderSections = m.sections;
  }).then((newState) => {
    state.sectionsState = newState;
    state.lastRefreshAt = performance.now();
    state.lastRttMs = Math.round(performance.now() - sentAt);
    if (instant) emitSectionsChanged();
    else debouncedEmitSections();
  });
}

export function boot(container, bridge, options = {}) {
  state.container = container;
  state.bridge = bridge;
  state.preset = options.preset || 'default';
  state.theme = options.theme || 'light';

  if (typeof chrome !== 'undefined' && chrome.webview) {
    // WebView2 host wiring.
    chrome.webview.addEventListener('message', (event) => {
      const msg = decodeHostMessage(event.data);
      if (!msg) return;
      if (msg.type === 'setContent') {
        // MDN: drop a leftover placeholder before rendering — the hint from
        // a previous non-markdown buffer must not stay above the document
        // ("Not a Markdown file" stayed after opening a .md
        // and while switching between .md tabs; the sections were appended
        // after the hint div because nothing removed it).
        const placeholder = container.querySelector('.mdn-placeholder');
        if (placeholder) placeholder.remove();
        // MDN: C++ sends the full text + section offsets; slice each
        // section's markdown out of the text here (the core pipeline
        // expects {id, text} per section).
        const sections = (msg.sections || []).map((s, i) => ({
          id: s.id !== undefined ? s.id : i,
          text: msg.text.slice(s.startOffset, s.endOffset),
        }));
        scheduleRender(
          msg.text,
          sections,
          msg.instant,
        );
      } else if (msg.type === 'editorScrolled') {
        // MDN: scroll-sync editor→preview leg: map
        // {sectionIdx, posInSection} to a preview scrollTop and apply it
        // without animation (throttling happens on the C++ side).
        applyPreviewScroll(msg.sectionIdx, msg.posInSection);
      } else if (msg.type === 'setTheme') {
        state.theme = msg.theme;
        container.dataset.theme = msg.theme;
      } else if (msg.type === 'setPlaceholder') {
        // MDN: active buffer is not markdown — clear the stale preview and
        // show a hint (preview kept showing the previous file
        // after closing/switching tabs).
        state.sectionsState = new Map();
        container.innerHTML = '';
        const hint = document.createElement('div');
        hint.className = 'mdn-placeholder';
        hint.textContent = msg.reason || 'Not a Markdown file';
        container.appendChild(hint);
        window.scrollTo(0, 0);
        state.suppressPreviewScrollReports = true;
        setTimeout(() => { state.suppressPreviewScrollReports = false; }, kPreviewIgnoreAfterRefreshMs);
      }
    });
  }

  // MDN: preview scroll listener — the preview→editor leg of the scroll
  // sync. Reports {sectionIdx, posInSection} back to C++ (which scrolls the
  // editor); throttled by the browser's own scroll event cadence + a small
  // guard window against feedback loops after programmatic scrolls.
  if (typeof container.addEventListener === 'function') {
    const scrollTarget = container.closest ? (container.closest('body') || container) : container;
    const onScroll = () => {
      if (state.suppressPreviewScrollReports) return;
      reportPreviewScroll();
    };
    (scrollTarget === container ? container : window).addEventListener('scroll', onScroll, { passive: true });
    if (scrollTarget !== container && scrollTarget.addEventListener) {
      scrollTarget.addEventListener('scroll', onScroll, { passive: true });
    }
  }

  // MDN: expose a programmatic API for the host page and tests.
  return {
    render: (text, sections, instant = false) => scheduleRender(text, sections, instant),
    get sectionsState() {
      return state.sectionsState;
    },
  };
}
