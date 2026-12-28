// MDN: table rendering — port of StackEdit's table tweaks
// (src/extensions/markdownExtension.js, v5.15.4, Apache-2.0):
// - every table is wrapped in <div class="table-wrapper"> so wide tables
//   scroll horizontally instead of stretching the preview column;
// - td/th alignment is emitted as a plain `align` attribute instead of the
//   markdown-it default inline style="text-align:..." (AGENTS §6).
// Upstream: https://github.com/benweet/stackedit/blob/v5.15.4/src/extensions/markdownExtension.js

// MDN: markdown-it 8.4.1 default renderer emits style="text-align:left" on
// td/th from the token attrs ([['style','text-align:left']]). StackEdit
// rewrites it to the legacy-but-universal `align` attribute so the sanitizer
// (and export HTML) can whitelist it as a plain attribute.
// MDN: audit follow-up — rewrite ONLY tokens[idx]; scanning the whole token
// array per cell made large tables O(n²) (100 KB doc ≈ 1.6 s vs 9 ms baseline)
// and broke the §2 WYSIWYG budget. Each td_open/th_open rule already receives
// its own token at idx; table_open never carries an align style.
function rewriteAlignAttrs(token) {
  const styleIdx = token.attrIndex('style');
  if (styleIdx < 0) return;
  const style = token.attrs[styleIdx][1];
  const match = /text-align:\s*(left|center|right)/i.exec(style);
  token.attrs.splice(styleIdx, 1);
  if (match) {
    token.attrSet('align', match[1].toLowerCase());
  }
}

export function applyTables(md) {
  const defaultTableOpen = md.renderer.rules.table_open;
  const defaultTableClose = md.renderer.rules.table_close;
  md.renderer.rules.td_open = (tokens, idx, options, env, self) => {
    rewriteAlignAttrs(tokens[idx]);
    return self.renderToken(tokens, idx, options);
  };
  md.renderer.rules.th_open = (tokens, idx, options, env, self) => {
    rewriteAlignAttrs(tokens[idx]);
    return self.renderToken(tokens, idx, options);
  };
  md.renderer.rules.table_open = (tokens, idx, options, env, self) => {
    // MDN: wrapper opens before the table; renderer returns inner table,
    // so emit the wrapper tag here and let table_close close it.
    if (defaultTableOpen) {
      return `<div class="table-wrapper">\n${defaultTableOpen(tokens, idx, options, env, self)}`;
    }
    return `<div class="table-wrapper">\n${self.renderToken(tokens, idx, options)}`;
  };
  md.renderer.rules.table_close = (tokens, idx, options, env, self) => {
    const close = defaultTableClose
      ? defaultTableClose(tokens, idx, options, env, self)
      : self.renderToken(tokens, idx, options);
    return `${close}</div>\n`;
  };
}
