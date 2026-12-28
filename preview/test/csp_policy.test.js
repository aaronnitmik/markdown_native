// MDN: regression for the CSP style-src bug — a CSP meta that drops
// 'unsafe-inline' from style-src silently kills the inline <style> element
// (the whole StackEdit token set) and every sanitizer-kept style attribute:
// the preview rendered as bare HTML while ctest stayed green. This test
// pins the host page CSP so it cannot regress unnoticed again.
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import test from 'node:test';
import assert from 'node:assert/strict';

const here = path.dirname(fileURLToPath(import.meta.url));
const html = readFileSync(path.join(here, '..', '..', 'resources', 'preview', 'index.html'), 'utf8');

function cspDirective(content, name) {
  const m = content.match(/<meta\s+http-equiv="Content-Security-Policy"\s+content="([^"]*)"/);
  assert.ok(m, 'host page must carry a Content-Security-Policy meta');
  const directives = {};
  for (const part of m[1].split(';')) {
    const [key, ...values] = part.trim().split(/\s+/);
    if (key) directives[key] = values;
  }
  return directives[name];
}

test('CSP keeps scripts locked down (no unsafe-inline in script-src)', () => {
  const scriptSrc = cspDirective(html, 'script-src');
  assert.ok(scriptSrc, 'script-src directive must exist');
  assert.ok(!scriptSrc.includes("'unsafe-inline'"), 'script-src must not allow unsafe-inline');
  assert.ok(scriptSrc.includes("'self'"), 'script-src must allow self (the bundle and boot.js)');
});

test('CSP allows inline styles: the page tokens live in an inline <style>', () => {
  const styleSrc = cspDirective(html, 'style-src');
  assert.ok(styleSrc, 'style-src directive must exist');
  assert.ok(styleSrc.includes("'self'"), 'style-src must allow self');
  assert.ok(styleSrc.includes("'unsafe-inline'"),
    "style-src must allow 'unsafe-inline': without it the inline <style> element and td/th style attributes are dropped and the preview renders unstyled");
});

test('CSP blocks network, frames, objects and media', () => {
  const d = cspDirective(html, 'default-src');
  assert.ok(d, 'default-src must exist');
  assert.deepEqual(d, ["'none'"]);
  for (const blocked of ['frame-src', 'object-src', 'media-src', 'connect-src']) {
    const v = cspDirective(html, blocked);
    assert.ok(v, `${blocked} must be present`);
    assert.ok(v.includes("'none'"), `${blocked} must be 'none'`);
  }
});