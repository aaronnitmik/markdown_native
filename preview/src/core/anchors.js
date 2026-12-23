// MDN: anchor slugs — port of StackEdit
// src/extensions/libs/markdownItAnchor.js (v5.15.4, Apache-2.0).
// Upstream: https://github.com/benweet/stackedit/blob/v5.15.4/src/extensions/libs/markdownItAnchor.js
//
// Pandoc-style slugify: lowercase, spaces → '-', punctuation removed,
// duplicates get -1, -2... suffixes. Slugs feed TOC links and anchor clicks.

export function slugify(text) {
  return text
    .toLowerCase()
    .trim()
    .replace(/[\u2000-\u206f\u2e00-\u2e7f'!"#$%&()*+,./:;<=>?@[\]^`{|}~]/g, '')
    .replace(/\s+/g, '-');
}

// MDN: unique-slug registry per document render (StackEdit kept it per file
// via sectionUtils; sections render independently so the registry must be
// passed across renders by the pipeline — we expose a factory).
export function createSlugRegistry() {
  const seen = new Map();
  return function uniqueSlug(text) {
    const base = slugify(text);
    const count = seen.get(base) || 0;
    seen.set(base, count + 1);
    return count === 0 ? base : `${base}-${count}`;
  };
}

// MDN: plain text of an inline token (rendered children, not raw markup).
function inlineText(inline) {
  if (!inline) return '';
  if (inline.children && inline.children.length) {
    let out = '';
    for (const child of inline.children) {
      if (typeof child.content === 'string' && child.content.length) {
        out += child.content;
      } else if (child.children && child.children.length) {
        out += inlineText(child);
      }
    }
    return out;
  }
  return typeof inline.content === 'string' ? inline.content : '';
}

// MDN: heading anchor injection — after each heading_open the renderer emits
// the id attribute. StackEdit wired this into the section pipeline (headings
// carry data-line and id for scroll sync). The registry lives on the render
// env object, which markdown-it creates fresh for every md.render() call.
export function applyAnchors(md) {
  const defaultHeadingOpen = md.renderer.rules.heading_open;
  md.renderer.rules.heading_open = (tokens, idx, options, env, self) => {
    const token = tokens[idx];
    const headingText = tokens[idx + 1] ? inlineText(tokens[idx + 1]) : '';
    if (!env.mdnUniqueSlug) env.mdnUniqueSlug = createSlugRegistry();
    const slug = env.mdnUniqueSlug(headingText);
    token.attrSet('id', slug);
    if (defaultHeadingOpen) {
      return defaultHeadingOpen(tokens, idx, options, env, self);
    }
    return self.renderToken(tokens, idx, options);
  };
}
