// MDN: tasklist rendering — port of StackEdit
// src/extensions/libs/markdownItTasklist.js (v5.15.4, Apache-2.0).
// Upstream: https://github.com/benweet/stackedit/blob/v5.15.4/src/extensions/libs/markdownItTasklist.js
//
// Renders GFM task-list markers ([ ] / [x] at the start of a list item) as real
// <input type="checkbox"> elements. In preview the inputs are enabled (taskChange
// clicks rewrite the source); in export they get disabled (options.mdnExport).

const TASK_START = /^\[([ xX])\]\s/;

// MDN: audit fix 2026-12-28 (Ergo P1-1) — byte length of a UTF-16 string
// slice in the C++ (UTF-8) coordinate space. markdown-it works in UTF-16
// code units while the editor/taskToggle offsets are UTF-8 bytes;
// converting through the whole prefix is
// quadratic on huge inputs, so accumulate per code point.
export function utf16LengthToBytes(text, utf16Length) {
  let bytes = 0;
  for (let i = 0; i < utf16Length; i += 1) {
    const codePoint = text.codePointAt(i);
    bytes += codePoint <= 0x7f ? 1 : codePoint <= 0x7ff ? 2 : codePoint <= 0xffff ? 3 : 4;
    if (codePoint > 0xffff) i += 1;
  }
  return bytes;
}

// MDN: applied to the paragraph inline token of a task-list item.
function isTaskInline(token) {
  return token.type === 'inline' && TASK_START.test(token.content);
}

export function applyTasklist(md) {
  // MDN: rewrite happens after 'inline' — check the token BEFORE the list item's
  // paragraph and emit the checkbox + data-line mapping.
  md.core.ruler.after('inline', 'mdn-tasklist', (state) => {
    const tokens = state.tokens;
    // MDN: audit fix 2026-12-28 (Ergo P1-1, review follow-up) — taskToggle
    // used to re-scan the section text with a regex on click, which diverged
    // from markdown-it (blockquote task items, markers inside fenced code).
    // Instead the render records the REAL source byte offset of the marker.
    // IMPORTANT: offsets are computed from the RAW section text
    // (env.mdnSectionText — set by renderSection), NOT state.src: the
    // markdown-it `normalize` core rule rewrites \r\n → \n, so state.src
    // byte starts drift on CRLF documents (Notepad++ default).
    const src = state.env && typeof state.env.mdnSectionText === 'string'
      ? state.env.mdnSectionText
      : (state.src || '');
    // MDN: audit fix 2026-12-28 (review-flash-3, blocker 2) — split on the
    // SAME line separators markdown-it's `normalize` core rule recognizes
    // (/\r[\n\u0085]?|[\u2424\u2028\u0085]/g: \r\n, lone \r, NEL U+0085,
    // LS U+2028, and U+2424). A plain split('\n') glued those separators
    // into the PREVIOUS line, so map[0] pointed at the wrong raw line and
    // markerColumn landed before the real '[' — a click flipped a
    // NEIGHBORING checkbox. Byte accounting matches each 1-3 byte separator.
    // MDN: follow-up — \r\u0085 is ONE separator to normalize (\r then any
    // of \n\u0085), so the SPLIT and the separator SCAN must use the exact
    // normalize pattern; a [\r\n\u0085…] class matched \r and \u0085 as
    // TWO separators, desynchronizing srcLines from lineByteStarts.
    const NEWLINES_RE = /\r[\n\u0085]?|[\n\u2424\u2028\u0085]/g;
    const srcLines = src.split(NEWLINES_RE);
    // MDN: cumulative UTF-8 byte length of lines BEFORE each line index,
    // including the separator's UTF-8 size (the C++ side keeps raw bytes).
    const separators = src.match(NEWLINES_RE) || [];
    const lineByteStarts = [0];
    for (let li = 0; li < srcLines.length; li += 1) {
      const sepBytes = li < separators.length ? utf16LengthToBytes(separators[li], separators[li].length) : 0;
      lineByteStarts.push(
        lineByteStarts[li] + utf16LengthToBytes(srcLines[li], srcLines[li].length) + sepBytes,
      );
    }
    for (let i = 2; i < tokens.length; i += 1) {
      const listItemOpen = tokens[i - 2];
      const paragraphOpen = tokens[i - 1];
      const inline = tokens[i];
      // MDN: markdown-it emits list_item_open, paragraph_open, inline, … —
      // the previous guard checked for list_item_close and never matched.
      if (
        listItemOpen.type !== 'list_item_open' ||
        paragraphOpen.type !== 'paragraph_open' ||
        !isTaskInline(inline)
      ) {
        continue;
      }
      // MDN: extract [x]/[ ] from the first child token of the inline token
      const firstChild = inline.children && inline.children[0];
      if (firstChild && firstChild.type === 'text') {
        const match = TASK_START.exec(firstChild.content);
        if (match) {
          firstChild.content = firstChild.content.slice(match[0].length);
          // MDN: renderer rule for paragraph_open of task items — the checkbox
          // is injected via env; simplest robust port: render a hidden marker
          // that the DOM pass converts. StackEdit replaced the whole token.
          paragraphOpen.mdnTaskChecked = match[1] !== ' ';
          paragraphOpen.mdnTask = true;
          // MDN: M4 taskToggle — the checkbox records its ORDINAL within
          // this section render (the env-scoped counter resets on every
          // renderSection call).
          // MDN: bugfix — the counter used to reference a bare `env`, but a
          // markdown-it core rule only receives `state` (the render env is
          // state.env), so rendering ANY task-list document threw
          // "env is not defined" and the preview went permanently silent.
          // Live-debug finding; golden tests never rendered a task-list
          // section, so ctest stayed green. renderSection creates the env
          // fresh per section, keeping ordinals 1:1 with that section's
          // markers.
          if (!state.env) state.env = {};
          if (!state.env.mdnTaskOrdinal) state.env.mdnTaskOrdinal = 0;
          paragraphOpen.mdnTaskIndex = state.env.mdnTaskOrdinal;
          state.env.mdnTaskOrdinal += 1;
          // MDN: audit fix 2026-12-28 (Ergo P1-1, review follow-up) — real
          // byte offset of the '['. list_item_open.map[0] is the first line
          // of the item. The marker column is derived from the LINE PREFIX
          // ONLY (list bullet / ordered number / quote marks / indentation
          // in the raw line), never from the inline content: the first
          // inline child is only the first TEXT token, so `- [ ] **bold** x`
          // leaves an EMPTY text child and the old "line length minus
          // remaining content" formula pointed into the middle of the line
          // (even at a SECONDARY [ ] — the original bug class).
          // MDN: audit fix 2026-12-28 (review-flash-3, blocker 1) — the
          // offset is SECTION-RELATIVE. The previous absolute form went
          // stale after an incremental render: when an EARLIER section
          // changed length, unchanged sections kept their old absolute
          // offsets in the live DOM (diffSections re-renders only changed
          // hashes) and a click flipped a marker in the wrong place.
          // routeTaskClick adds the CURRENT section.startOffset at click
          // time, which is always up to date in state.lastContent.
          const itemStartLine = Array.isArray(listItemOpen.map) ? listItemOpen.map[0] : 0;
          const lineText = itemStartLine < srcLines.length ? srcLines[itemStartLine] : '';
          // The marker '[' is the first '[' followed by ' ', 'x' or 'X' and
          // ']' after the bullet prefix of the item line.
          const markerMatch = /^(\s*(?:>[ \t>]*)?(?:[-*+]|\d+[.)])[ \t]+)\[([ xX])\]/.exec(lineText);
          // match[0] = prefix + '[x]' (three marker chars): the '[' column
          // is its length minus 3.
          let markerColumn = markerMatch ? markerMatch[0].length - 3 : -1;
          if (markerColumn < 0) {
            // Line prefix did not match (marker on a CONTINUATION line of
            // the item, exotic list markers): the offset is UNKNOWN — emit
            // none; routeTaskClick refuses a click without a verified
            // offset instead of editing an unverified position. Plain lazy
            // continuation of the TEXT ("- [ ] first\n  second") still gets
            // an offset: map[0] is the item-start line and the prefix
            // matches there.
            paragraphOpen.mdnTaskByteOffset = -1;
          } else {
            paragraphOpen.mdnTaskByteOffset =
              (itemStartLine < lineByteStarts.length ? lineByteStarts[itemStartLine] : 0) +
              utf16LengthToBytes(lineText, markerColumn);
          }
        }
      }
    }
    return true;
  });

  const defaultParagraphOpen = md.renderer.rules.paragraph_open;
  md.renderer.rules.paragraph_open = (tokens, idx, options, env, self) => {
    const token = tokens[idx];
    if (token.mdnTask) {
      const checked = token.mdnTaskChecked ? ' checked' : '';
      const disabled = options.mdnExport ? ' disabled' : '';
      // MDN: data-mdn-task-index = ordinal of this checkbox within its
      // section; data-mdn-task-marked = "1" when the source says [x].
      // MDN: audit fix 2026-12-28 (Ergo P1-1) — data-mdn-task-offset carries
      // the SECTION-RELATIVE byte offset of the '[' (line byte start +
      // byte column within the section). main.js adds the CURRENT
      // section.startOffset at click time (see review-flash-3 blocker 1:
      // absolute offsets went stale on incremental renders).
      const index = Number(token.mdnTaskIndex || 0);
      const marked = token.mdnTaskChecked ? '1' : '0';
      // MDN: -1 = offset could not be verified from the raw line prefix
      // (marker on a continuation line / exotic marker): omit the
      // attribute entirely — routeTaskClick warns and refuses to edit
      // rather than guessing.
      const hasOffset = Number.isInteger(token.mdnTaskByteOffset) && token.mdnTaskByteOffset >= 0;
      const byteOffset = hasOffset ? token.mdnTaskByteOffset : '';
      // MDN: <p> → checkbox + content, matching StackEdit's output shape
      const offsetAttr = hasOffset ? ` data-mdn-task-offset="${byteOffset}"` : '';
      return `<p class="mdn-task"><input type="checkbox"${checked}${disabled} data-mdn-task-index="${index}" data-mdn-task-marked="${marked}"${offsetAttr}>`;
    }
    if (defaultParagraphOpen) {
      return defaultParagraphOpen(tokens, idx, options, env, self);
    }
    return self.renderToken(tokens, idx, options);
  };
}
