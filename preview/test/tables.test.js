// MDN: audit Fix 6 — table rendering per AGENTS §6: div.table-wrapper
// around every table (horizontal scroll for wide tables) and td/th
// alignment as a plain `align` attribute instead of markdown-it's default
// inline style (which the sanitizer strips).
import test from 'node:test';
import assert from 'node:assert/strict';
import { getMarkdownIt } from '../src/core/markdown_extension.js';
import { sanitizeSectionHtml } from '../src/core/html_sanitizer.js';
import { installDomShim } from './dom_shim.js';

installDomShim();

const MD_TABLE = [
  '| Left | Center | Right |',
  '|:-----|:------:|------:|',
  '| a    | b      | c     |',
].join('\n');

test('tables: wrapper div + align attrs replace inline style', async () => {
  const md = await getMarkdownIt('gfm');
  const raw = md.render(`${MD_TABLE}\n`);
  assert.match(raw, /<div class="table-wrapper">/);
  assert.match(raw, /<th align="left">/);
  assert.match(raw, /<th align="center">/);
  assert.match(raw, /<th align="right">/);
  assert.doesNotMatch(raw, /style="text-align/);
});

test('tables: sanitizer keeps wrapper and align', async () => {
  const md = await getMarkdownIt('gfm');
  const sanitized = await sanitizeSectionHtml(md.render(`${MD_TABLE}\n`));
  assert.match(sanitized, /<div class="table-wrapper">/);
  assert.match(sanitized, /<th align="center">/);
  assert.doesNotMatch(sanitized, /style="text-align/);
});
