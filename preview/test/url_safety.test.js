// MDN: backlog P1.10 — link-safety unit tests for the pure policy helpers:
// core/link_policy.js (click routing) and core/html_sanitizer.js safeUrl
// (per-attribute URL allowlist). No DOM is needed: sanitizeSectionHtml() is
// not exercised here, only the URL filter it applies to href/src attributes.
// The C++ gate (mn::utils::isSafeExternalUrl) is tested in
// tests/cpp/test_link_safety.cpp.

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { classifyLinkHref } from '../src/core/link_policy.js';
import { safeUrl } from '../src/core/html_sanitizer.js';

test('classifyLinkHref: http/https links are external and keep the original URL', () => {
  for (const url of [
    'http://example.com',
    'https://example.com',
    'https://example.com/path?q=1#frag',
    'HTTP://EXAMPLE.COM',
    'HtTpS://example.com/a',
    '  https://example.com  ',
  ]) {
    const decision = classifyLinkHref(url);
    assert.equal(decision.kind, 'external', url);
    assert.equal(decision.url, url.trim(), url);
  }
});

test('classifyLinkHref: fragment links are anchors with the decoded id left to the caller', () => {
  assert.deepEqual(classifyLinkHref('#heading'), { kind: 'anchor', id: 'heading' });
  assert.deepEqual(classifyLinkHref('#my-heading-1'), { kind: 'anchor', id: 'my-heading-1' });
  assert.deepEqual(classifyLinkHref('#'), { kind: 'anchor', id: '' });
  assert.deepEqual(classifyLinkHref('#%D0%B7%D0%B0%D0%B3'), { kind: 'anchor', id: '%D0%B7%D0%B0%D0%B3' });
});

test('classifyLinkHref: dangerous and unknown schemes are blocked', () => {
  for (const href of [
    'javascript:alert(1)',
    'JavaScript:alert(1)',
    ' java\nscript:alert(1)',
    'vbscript:msgbox(1)',
    'data:text/html,<script>alert(1)</script>',
    'file:///C:/Windows/system32/calc.exe',
    'file://C:/x',
    'shell:startup',
    'shell:appsFolder\\Microsoft.WindowsCalculator_8wekyb3d8bbwe!App',
    'ms-settings:privacy',
    'ms-msdt:/id',
    'cmd:calc.exe',
    'ftp://example.com',
    'mailto:a@example.com',
    'tel:+123',
    'about:blank',
    'blob:https://example.com/x',
  ]) {
    assert.equal(classifyLinkHref(href).kind, 'blocked', href);
  }
});

test('classifyLinkHref: empty, relative, protocol-relative and malformed http forms are blocked', () => {
  for (const href of [
    '',
    '   ',
    'relative/path.md',
    'other.md',
    './x',
    '../x',
    '//evil.com',
    '\\\\evil.com\\share',
    'https:/slash',
    'http:/example.com',
    'https://',
    'http://',
    'https:///path',
    'https://?q=1',
    'https://#frag',
    'https://evil.example\\@good.example',
    'https:\\evil.com',
    'https://exa"mple.com',
    'https://exa<mple.com',
    'https://example.com/\u0000',
  ]) {
    assert.equal(classifyLinkHref(href).kind, 'blocked', href);
  }
});

test('classifyLinkHref: non-string input is blocked', () => {
  for (const value of [undefined, null, 42, {}, []]) {
    assert.equal(classifyLinkHref(value).kind, 'blocked');
  }
});

test('safeUrl(href): fragments and http(s) survive, everything else is dropped', () => {
  assert.equal(safeUrl('#heading', 'href'), '#heading');
  assert.equal(safeUrl('#', 'href'), '#');
  assert.equal(safeUrl('https://example.com/a?b=1#c', 'href'), 'https://example.com/a?b=1#c');
  assert.equal(safeUrl('HTTP://EXAMPLE.COM', 'href'), 'HTTP://EXAMPLE.COM');
  for (const href of [
    'javascript:alert(1)',
    ' javascript:alert(1)',
    'java\nscript:alert(1)',
    'vbscript:msgbox(1)',
    'data:text/html,hi',
    'file:///C:/x',
    'shell:startup',
    'ms-settings:privacy',
    'ftp://example.com',
    'mailto:a@example.com',
    '//evil.com',
    'relative/path.md',
    'https:/slash',
    'https://',
    '',
  ]) {
    assert.equal(safeUrl(href, 'href'), null, href);
  }
});

test('safeUrl(src): only relative paths inside the preview bundle survive', () => {
  assert.equal(safeUrl('photo.png', 'src'), 'photo.png');
  assert.equal(safeUrl('img/photo 1.png', 'src'), 'img/photo 1.png');
  assert.equal(safeUrl('assets/x.svg', 'src'), 'assets/x.svg');
  for (const src of [
    'https://evil.example/x.png',
    'http://evil.example/x.png',
    '//evil.example/x.png',
    '/abs/path.png',
    'C:\\pics\\x.png',
    '..\\x.png',
    'file:///C:/x.png',
    'data:image/png;base64,AAAA',
    'javascript:alert(1)',
    'blob:https://example.com/x',
    '',
  ]) {
    assert.equal(safeUrl(src, 'src'), null, src);
  }
});

test('safeUrl: non-string values are dropped', () => {
  for (const value of [undefined, null, 42, {}, []]) {
    assert.equal(safeUrl(value, 'href'), null);
    assert.equal(safeUrl(value, 'src'), null);
  }
});
