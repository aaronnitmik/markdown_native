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

// MDN: heading anchor injection — after each heading_open the renderer emits
// the id attribute. StackEdit wired this into the section pipeline (headings
// carry data-line and id for scroll sync).
export function applyAnchors(md, uniqueSlug) {
  const defaultHeadingOpen = md.renderer.rules.heading_open;
  md.renderer.rules.heading_open = (tokens, idx, options, env, self) => {
    const token = tokens[idx];
    const headingText = tokens[idx + 1]
      ? tokens[idx + 1].content
      : '';
    const slug = uniqueSlug(headingText);
    token.attrSet('id', slug);
    if (defaultHeadingOpen) {
      return defaultHeadingOpen(tokens, idx, options, env, self);
    }
    return self.renderToken(tokens, idx, options);
  };
}
