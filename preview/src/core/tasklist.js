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
      // MDN: <p> → checkbox + content, matching StackEdit's output shape
      return `<p class="mdn-task"><input type="checkbox"${checked}${disabled}>`;
    }
    if (defaultParagraphOpen) {
      return defaultParagraphOpen(tokens, idx, options, env, self);
    }
    return self.renderToken(tokens, idx, options);
  };
}
