// MDN: message protocol C++↔JS.
// Every message is JSON sent via WebView2 PostWebMessageAsJson /
// WebMessageReceived. Field versions are mandatory: bump on any change.
//
// C++→JS: init(settings), setContent{text, filePath, preset, theme, cursor},
//         editorScrolled{sectionIdx, posInSection}, setTheme, requestExport,
//         showNotice{text, kind} — replaces the rendered sections with one
//         plain notice (e.g. kind "encoding": the active buffer is not UTF-8,
//         so it cannot be previewed without desyncing source offsets). Not a
//         document render: the host sends it instead of setContent.
// JS→C++: sectionsChanged{sections, toc, previewStats},
//         previewScrolled{sectionIdx, posInSection}, taskToggle{offset, checked},
//         selectionMapped{start, end}, linkClick{url}, exportHtml{html}
//         renderError{message} — a failed render reports the exception to
//         the host log (sent inline from main.js pumpRenders; kept here so
//         the schema stays the single source of truth).
//
// Offsets are in source coordinates (UTF-8 byte positions in the editor).

export const PROTOCOL_VERSION = 1;

// MDN: constructors for C++→JS messages (host → core).
export const hostMessages = {
  init: (settings) => ({ type: 'init', v: PROTOCOL_VERSION, settings }),
  setContent: (content) => ({
    type: 'setContent',
    v: PROTOCOL_VERSION,
    text: content.text,
    filePath: content.filePath,
    preset: content.preset,
    theme: content.theme,
    cursor: content.cursor, // {line, col} for scroll-to-cursor on first paint
    sections: content.sections, // [{id, startOffset, endOffset}] from C++ splitter
    instant: !!content.instant, // first render of a file: skip debounces
  }),
  editorScrolled: (sectionIdx, posInSection) => ({
    type: 'editorScrolled',
    v: PROTOCOL_VERSION,
    sectionIdx,
    posInSection,
  }),
  setTheme: (theme) => ({ type: 'setTheme', v: PROTOCOL_VERSION, theme }),
  // MDN: review2-flash P1 — the C++ TOC panel sends this when the user
  // clicks a heading entry; the preview scrolls the section into view
  // (the §10 "click TOC scrolls both panes" half that lives in the web).
  scrollToAnchor: (id) => ({ type: 'scrollToAnchor', v: PROTOCOL_VERSION, id }),
  requestExport: () => ({ type: 'requestExport', v: PROTOCOL_VERSION }),
  // MDN: Fix 5 (review-ergo-5 blocker 2) — dedicated notice channel; the
  // preview clears its sections and shows `text` in one .mdn-notice element.
  showNotice: (text, kind) => ({
    type: 'showNotice',
    v: PROTOCOL_VERSION,
    text,
    kind,
  }),
};

// MDN: constructors for JS→C++ messages (core → host).
export const coreMessages = {
  sectionsChanged: (payload) => ({
    type: 'sectionsChanged',
    v: PROTOCOL_VERSION,
    sections: payload.sections, // [{id, startOffset, endOffset, height}]
    toc: payload.toc, // [{level, title, slug}]
    previewStats: payload.previewStats, // {characters, words, paragraphs}
  }),
  previewScrolled: (sectionIdx, posInSection, activeHeading) => ({
    type: 'previewScrolled',
    v: PROTOCOL_VERSION,
    sectionIdx,
    posInSection,
    // MDN: §10 full — scroll-spy: the id of the last heading above the
    // viewport anchor (drives the TOC active-row highlight). '' = none.
    activeHeading: activeHeading || '',
  }),
  taskToggle: (offset, checked) => ({
    type: 'taskToggle',
    v: PROTOCOL_VERSION,
    offset,
    checked,
  }),
  selectionMapped: (start, end) => ({
    type: 'selectionMapped',
    v: PROTOCOL_VERSION,
    start,
    end,
  }),
  linkClick: (url) => ({ type: 'linkClick', v: PROTOCOL_VERSION, url }),
  exportHtml: (html) => ({ type: 'exportHtml', v: PROTOCOL_VERSION, html }),
  renderError: (message) => ({
    type: 'renderError',
    v: PROTOCOL_VERSION,
    message,
  }),
};

// MDN: message validation — reject anything with a mismatched version.
// Accepts BOTH shapes: an already-parsed object (PostWebMessageAsJson) and a
// raw JSON string (PostWebMessageAsString — the transport the host uses;
// see webview2_controller.cpp for why AsJson never delivered in the wild).
export function decodeHostMessage(data) {
  if (typeof data === 'string') {
    try {
      data = JSON.parse(data);
    } catch {
      return null;
    }
  }
  if (!data || data.v !== PROTOCOL_VERSION || typeof data.type !== 'string') {
    return null;
  }
  return data;
}
