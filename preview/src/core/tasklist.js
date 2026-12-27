// MDN: tasklist rendering — port of StackEdit
// src/extensions/libs/markdownItTasklist.js (v5.15.4, Apache-2.0).
// Upstream: https://github.com/benweet/stackedit/blob/v5.15.4/src/extensions/libs/markdownItTasklist.js
//
// Renders GFM task-list markers ([ ] / [x] at the start of a list item) as real
// <input type="checkbox"> elements. In preview the inputs are enabled (taskChange
// clicks rewrite the source); in export they get disabled (options.mdnExport).

const TASK_START = /^\[([ xX])\]\s/;

// MDN: applied to the paragraph inline token of a task-list item.
function isTaskInline(token) {
  return token.type === 'inline' && TASK_START.test(token.content);
}

export function applyTasklist(md) {
  // MDN: rewrite happens after 'inline' — check the token BEFORE the list item's
  // paragraph and emit the checkbox + data-line mapping.
  md.core.ruler.after('inline', 'mdn-tasklist', (state) => {
    const tokens = state.tokens;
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
          // MDN: M4 taskToggle — markdown-it tokens carry no source byte
          // offsets, so the checkbox only records its ORDINAL within this
          // section render. On click, main.js re-scans the section text for
          // the Nth task marker and computes the real byte offset (the
          // env-scoped counter resets on every renderSection call).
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
      // main.js maps the ordinal back to a byte offset on click.
      const index = Number(token.mdnTaskIndex || 0);
      const marked = token.mdnTaskChecked ? '1' : '0';
      // MDN: <p> → checkbox + content, matching StackEdit's output shape
      return `<p class="mdn-task"><input type="checkbox"${checked}${disabled} data-mdn-task-index="${index}" data-mdn-task-marked="${marked}">`;
    }
    if (defaultParagraphOpen) {
      return defaultParagraphOpen(tokens, idx, options, env, self);
    }
    return self.renderToken(tokens, idx, options);
  };
}
