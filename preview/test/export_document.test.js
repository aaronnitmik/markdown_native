// MDN: unit tests for the standalone export document builder (backlog P1.4).
// Pure string logic only: the DOM clone/checkbox-disable step runs in WebView2.

import { test } from 'node:test';
import assert from 'node:assert/strict';
import {
  exportTitleFromPath,
  escapeHtml,
  buildExportDocument,
} from '../src/core/export_document.js';

test('exportTitleFromPath: strips directories and the last extension', () => {
  assert.equal(exportTitleFromPath('C:\\docs\\note.md'), 'note');
  assert.equal(exportTitleFromPath('C:/docs/note.markdown'), 'note');
  assert.equal(exportTitleFromPath('C:\\docs\\Итоги\\Мой файл.md'), 'Мой файл');
  assert.equal(exportTitleFromPath('C:\\docs\\a.b.md'), 'a.b');
  assert.equal(exportTitleFromPath('readme'), 'readme');
  assert.equal(exportTitleFromPath('C:\\docs\\readme'), 'readme');
});

test('exportTitleFromPath: falls back for empty or trailing-separator paths', () => {
  assert.equal(exportTitleFromPath(''), 'Untitled');
  assert.equal(exportTitleFromPath('   '), 'Untitled');
  assert.equal(exportTitleFromPath('C:\\docs\\'), 'Untitled');
  assert.equal(exportTitleFromPath(null), 'Untitled');
  assert.equal(exportTitleFromPath(undefined, 'Fallback'), 'Fallback');
});

test('escapeHtml: escapes the characters that matter inside <title>', () => {
  assert.equal(escapeHtml('<a & "b">'), '&lt;a &amp; &quot;b&quot;&gt;');
  assert.equal(escapeHtml('plain'), 'plain');
});

test('buildExportDocument: self-contained UTF-8 HTML with inline CSS', () => {
  const html = buildExportDocument({
    bodyHtml: '<div class="mdn-section"><h1>Привет</h1></div>',
    css: ':root { --bg: #f3f3f3; }',
    title: 'Мой файл',
    theme: 'dark',
  });
  assert.ok(html.startsWith('<!DOCTYPE html>\n'));
  assert.match(html, /<html lang="en" data-theme="dark">/);
  assert.match(html, /<meta charset="utf-8">/);
  assert.match(html, /<title>Мой файл<\/title>/);
  assert.match(html, /<style>\n:root \{ --bg: #f3f3f3; \}\n<\/style>/);
  assert.match(html, /<div id="mdn-preview-content">\n<div class="mdn-section"><h1>Привет<\/h1><\/div>\n<\/div>/);
  assert.ok(html.endsWith('</html>\n'));
  // No scripts and no external resources: the file is standalone.
  assert.ok(!/<script/i.test(html));
  assert.ok(!/<link/i.test(html));
});

test('buildExportDocument: title is escaped and unknown theme maps to light', () => {
  const html = buildExportDocument({
    bodyHtml: '<p>x</p>',
    css: '',
    title: 'A < B & "C"',
    theme: 'unknown',
  });
  assert.match(html, /data-theme="light"/);
  assert.match(html, /<title>A &lt; B &amp; &quot;C&quot;<\/title>/);
});

test('buildExportDocument: defaults produce a valid empty document', () => {
  const html = buildExportDocument();
  assert.match(html, /<title>Untitled<\/title>/);
  assert.match(html, /<div id="mdn-preview-content">\n\n<\/div>/);
});
