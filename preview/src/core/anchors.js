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
// MDN: audit follow-up (Fix 4, review-flash-3 re-review) — the registry is a
// RESERVED-ID SET, not a counter map. `uniqueSlug` picks the first free
// candidate `base`, `base-1`, `base-2`, … (checking the ACTUAL ids already
// reserved, not a per-base count) and immediately reserves the winner. The
// counter variant produced duplicate ids on documents like
// `# Dup / # Dup / # Dup 1`: slugify("Dup 1") === "dup-1" already collides
// with the suffix handed to the second `# Dup`, and a counter cannot see
// that. With a reserved set the same document yields dup, dup-1, dup-1-1.
export function createSlugRegistry(seedIds = null) {
  const reserved = new Set(seedIds || []);
  return function uniqueSlug(text) {
    const base = slugify(text);
    let slug = base;
    for (let n = 1; reserved.has(slug); n += 1) {
      slug = `${base}-${n}`;
    }
    reserved.add(slug);
    return slug;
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
