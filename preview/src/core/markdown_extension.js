// Port of StackEdit src/extensions/markdownExtension.js (v5.15.4, Apache-2.0).
// Upstream: https://github.com/benweet/stackedit/blob/v5.15.4/src/extensions/markdownExtension.js
// MDN: adapted to a plain ES module — no extensionSvc, no utils. The preset
// table is ported from StackEdit src/data/presets.js. The 'zero' base preset
// + selective rule enabling mirrors the original config.

import MarkdownIt from 'markdown-it';
import { applyTasklist } from './tasklist.js';
import { applyAnchors } from './anchors.js';
import { applyTables } from './tables.js';

// MDN: markdown-it instances per preset (cached). StackEdit used a single
// instance; we keep one per preset so per-file presets work in parallel.
const mdInstances = Object.create(null);

// MDN: presets ported from StackEdit src/data/presets.js.
// Each preset enables rules on top of the markdown-it 'zero' preset.
export const presets = {
  zero: {
    core: [],
    block: [],
    inline: [],
    options: {},
  },
  commonmark: {
    core: ['normalize', 'block', 'inline'],
    block: ['code', 'fence', 'heading', 'lheading', 'paragraph'],
    inline: ['text', 'newline', 'escape', 'backticks'],
    options: {},
  },
  gfm: {
    core: ['normalize', 'block', 'inline', 'linkify', 'replacements'],
    block: ['code', 'fence', 'blockquote', 'hr', 'list', 'reference', 'heading', 'lheading', 'html_block', 'table', 'paragraph'],
    inline: ['text', 'newline', 'escape', 'backticks', 'strikethrough', 'emphasis', 'link', 'image', 'autolink', 'html_inline', 'entity'],
    options: { breaks: true, linkify: true },
  },
  default: {
    core: ['normalize', 'block', 'inline', 'linkify', 'replacements', 'smartquotes'],
    block: ['code', 'fence', 'blockquote', 'hr', 'list', 'reference', 'heading', 'lheading', 'html_block', 'table', 'paragraph'],
    inline: ['text', 'newline', 'escape', 'backticks', 'strikethrough', 'emphasis', 'link', 'image', 'autolink', 'html_inline', 'entity'],
    options: { breaks: true, linkify: true, typographer: true },
  },
};

// MDN: plugins wired per preset (ported from StackEdit's markdownExtension):
// the 'default' preset loads footnote/deflist/abbr/emoji/mark/sub/sup; the
// table-formattings imgsize/mermaid/katex arrive with later milestones.
const presetPlugins = {
  default: ['footnote', 'deflist', 'abbr', 'emoji', 'mark', 'sub', 'sup'],
};

// MDN: markdown-it extensions enabled per preset (anchor ids + task lists).
const presetExtensions = {
  commonmark: { anchors: true },
  gfm: { anchors: true, tasklist: true },
  default: { anchors: true, tasklist: true },
};

// MDN: lazy plugin registry (loaded once on first use).
let pluginRegistry = null;
async function loadPlugins() {
  if (pluginRegistry) return pluginRegistry;
  const [footnote, deflist, abbr, emoji, mark, sub, sup] = await Promise.all([
    import('markdown-it-footnote'),
    import('markdown-it-deflist'),
    import('markdown-it-abbr'),
    import('markdown-it-emoji'),
    import('markdown-it-mark'),
    import('markdown-it-sub'),
    import('markdown-it-sup'),
  ]);
  pluginRegistry = {
    footnote: footnote.default,
    deflist: deflist.default,
    abbr: abbr.default,
    emoji: emoji.default,
    mark: mark.default,
    sub: sub.default,
    sup: sup.default,
  };
  return pluginRegistry;
}

// MDN: async factory because plugin loads are lazy. Bundle target stays sync
// (esbuild inlines everything) — the promise resolves immediately after first
// call since the dynamic imports become static in the bundle.
export async function createMarkdownIt(presetName) {
  const preset = presets[presetName] || presets.default;
  const md = new MarkdownIt('zero');

  md.enable(preset.core)
    .enable(preset.block)
    .enable(preset.inline);

  md.set({ html: true, langPrefix: 'prism language-', ...preset.options });

  const extensions = presetExtensions[presetName] || {};
  if (extensions.tasklist) {
    applyTasklist(md);
  }
  if (extensions.anchors) {
    applyAnchors(md);
  }
  // MDN: table tweaks (wrapper + align attrs) apply to every preset that
  // enables the table rule — StackEdit applies them document-wide.
  applyTables(md);

  const plugins = presetPlugins[presetName] || [];
  if (plugins.length) {
    const registry = await loadPlugins();
    for (const name of plugins) {
      md.use(registry[name]);
    }
  }

  return md;
}

// MDN: cached accessor used by the section pipeline (one instance per preset).
export async function getMarkdownIt(presetName) {
  const key = presetName || 'default';
  if (!mdInstances[key]) {
    mdInstances[key] = createMarkdownIt(key);
  }
  return mdInstances[key];
}

export function presetNames() {
  return Object.keys(presets);
}
