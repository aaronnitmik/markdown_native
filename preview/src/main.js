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
        // scrollSync port handles this (M2)
      } else if (msg.type === 'setTheme') {
        state.theme = msg.theme;
        container.dataset.theme = msg.theme;
      }
    });
  }

  // MDN: expose a programmatic API for the host page and tests.
  return {
    render: (text, sections, instant = false) => scheduleRender(text, sections, instant),
    get sectionsState() {
      return state.sectionsState;
    },
  };
}
