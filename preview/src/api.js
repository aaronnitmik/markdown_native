// MDN: message protocol C++↔JS.
// Every message is JSON sent via WebView2 PostWebMessageAsJson /
// WebMessageReceived. Field versions are mandatory: bump on any change.
//
// C++→JS: init(settings), setContent{text, filePath, preset, theme, cursor},
//         editorScrolled{sectionIdx, posInSection}, setTheme, requestExport
// JS→C++: sectionsChanged{sections, toc, previewStats},
//         previewScrolled{sectionIdx, posInSection}, taskToggle{offset, checked},
//         selectionMapped{start, end}, linkClick{url}, exportHtml{html}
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
  requestExport: () => ({ type: 'requestExport', v: PROTOCOL_VERSION }),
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
  previewScrolled: (sectionIdx, posInSection) => ({
    type: 'previewScrolled',
    v: PROTOCOL_VERSION,
    sectionIdx,
    posInSection,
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
