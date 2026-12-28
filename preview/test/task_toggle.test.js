// Unit tests for the M4 taskToggle click→offset mapping: render-time
// computation of the document byte offset of each "[ ]"/"[x]" marker
// (audit fix 2026-12-28, Ergo P1-1). The OLD implementation re-scanned the
// section text with a regex on click and diverged from markdown-it; the new
// one derives the offset from markdown-it token positions inside
// tasklist.js (rendered into data-mdn-task-offset) and is directly testable
// here through applyTasklist + a real markdown-it instance.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import MarkdownIt from 'markdown-it';
import { applyTasklist } from '../src/core/tasklist.js';

// MDN: render a section through the SAME pipeline the preview uses
// (markdown-it + mdn-tasklist core rule) and return the rendered HTML.
function render(sectionText, sectionStart = 0) {
  const md = new MarkdownIt();
  md.use(applyTasklist);
  // MDN: mdnSectionText carries the RAW section text (pre-normalization)
  // exactly like renderSection does — offsets must be byte-exact on CRLF
  // documents too.
  const env = { mdnSectionStart: sectionStart, mdnSectionText: sectionText };
  return md.render(sectionText, env);
}

// Extract the data-mdn-task-offset attributes (in DOM order) from HTML.
function taskOffsets(html) {
  const offsets = [];
  const re = /data-mdn-task-offset="(\d+)"/g;
  let m;
  while ((m = re.exec(html)) !== null) offsets.push(Number(m[1]));
  return offsets;
}

// UTF-8 byte offset of the first '[..]' marker with the given state
// character — the expected offset each test asserts against.
function markerByteOffset(text, markerChar) {
  const marker = `[${markerChar}]`;
  const utf16Index = text.indexOf(marker);
  let bytes = 0;
  for (let i = 0; i < utf16Index; i += 1) {
    const codePoint = text.codePointAt(i);
    bytes += codePoint <= 0x7f ? 1 : codePoint <= 0x7ff ? 2 : codePoint <= 0xffff ? 3 : 4;
    if (codePoint > 0xffff) i += 1;
  }
  return bytes;
}

test('plain ASCII task items get exact byte offsets', () => {
  const text = '# Heading\n\n- [ ] first task\n- [x] second task\n';
  const offsets = taskOffsets(render(text));
  assert.equal(offsets.length, 2);
  assert.equal(offsets[0], markerByteOffset(text, ' '));
  assert.equal(offsets[1], markerByteOffset(text, 'x'));
});

test('offsets are SECTION-RELATIVE (start no longer bakes into them)', () => {
  // MDN: audit fix 2026-12-28 (review-flash-3 blocker 1) — data-mdn-task-offset
  // is section-relative; main.js adds the CURRENT section.startOffset at click
  // time. An absolute offset went stale after an incremental render (an
  // earlier section changed length, this one kept its old DOM).
  const text = '- [ ] only task\n';
  const standalone = taskOffsets(render(text, 0))[0];
  const shifted = taskOffsets(render(text, 100))[0];
  assert.equal(shifted, standalone);
});

test('non-ASCII text before the bullet shifts the byte offset', () => {
  // Cyrillic heading (12 UTF-8 bytes for 6 UTF-16 units) before the bullet:
  // the marker byte offset must be byte-exact (16), not the UTF-16 index.
  const text = 'Привет\n\n- [x] done\n';
  const offsets = taskOffsets(render(text));
  assert.equal(offsets.length, 1);
  assert.equal(offsets[0], 16);
  assert.equal(offsets[0], markerByteOffset(text, 'x'));
});

test('emoji (surrogate pair) before the bullet counts as 4 bytes', () => {
  // '🚀 header\n\n- [ ] launch': rocket = 4 bytes / 2 UTF-16 units.
  const text = '🚀 header\n\n- [ ] launch\n';
  const offsets = taskOffsets(render(text));
  assert.equal(offsets.length, 1);
  assert.equal(offsets[0], 15);
  assert.equal(offsets[0], markerByteOffset(text, ' '));
});

test('markers inside fenced code are NOT task items (parser semantics)', () => {
  // Audit case: the old regex scanner counted the fenced marker as task #1
  // and then toggling the REAL task rewrote the wrong character.
  const text = '# T\n\n```\n- [ ] fake\n```\n\n- [x] real\n';
  const offsets = taskOffsets(render(text));
  assert.equal(offsets.length, 1);
  assert.equal(offsets[0], markerByteOffset(text, 'x'));
});

test('blockquote task item gets a real offset (old regex missed it)', () => {
  const text = '> - [ ] quoted task\n';
  const offsets = taskOffsets(render(text));
  assert.equal(offsets.length, 1);
  assert.equal(offsets[0], markerByteOffset(text, ' '));
});

test('indented task items are found', () => {
  const text = '  - [ ] indented task\n';
  const offsets = taskOffsets(render(text));
  assert.equal(offsets.length, 1);
  assert.equal(offsets[0], markerByteOffset(text, ' '));
});

test('a paragraph that merely mentions [x] is not a marker', () => {
  const text = 'Some text mentioning [x] inline.\n\n- [ ] real task\n';
  const offsets = taskOffsets(render(text));
  assert.equal(offsets.length, 1);
  assert.equal(offsets[0], markerByteOffset(text, ' '));
});

test('inline markup right after the marker keeps the offset at the FIRST marker', () => {
  // Review follow-up blocker: the first inline child is only the first TEXT
  // token, so "**bold**" leaves an empty text child and the old "line length
  // minus remaining content" formula pointed into the middle of the line.
  const cases = [
    '- [ ] **bold** task\n',
    '- [ ] *em* task\n',
    '- [ ] `code` task\n',
    '- [ ] [link](http://example.com) task\n',
    '- [ ] ![img](image.png) task\n',
    '- [ ] <b>html</b> task\n',
    '- [ ] &amp; entity\n',
    '- [ ] \\*escaped\\*\n',
    '- [ ] plain *em* and &amp; entity\n',
    '> - [ ] **bold** quoted\n',
    '1. [ ] *em* ordered\n',
  ];
  for (const text of cases) {
    const offsets = taskOffsets(render(text));
    assert.equal(offsets.length, 1, `one checkbox in ${JSON.stringify(text)}`);
    assert.equal(offsets[0], markerByteOffset(text, ' '), `first-marker offset in ${JSON.stringify(text)}`);
  }
});

test('secondary markers after inline markup are never the target', () => {
  // The original bug class: a stale/wrong offset landing on a SECOND "[ ]"
  // must not flip it. The offset must point at the FIRST marker only.
  const cases = [
    '- [ ] **b**[ ]x\n',
    '- [ ] *em* [ ] trap\n',
    '- [ ] **Toggle** [ ].\n',
  ];
  for (const text of cases) {
    const offsets = taskOffsets(render(text));
    assert.equal(offsets.length, 1, `one checkbox in ${JSON.stringify(text)}`);
    const expected = markerByteOffset(text, ' ');
    assert.equal(offsets[0], expected, `first-marker offset in ${JSON.stringify(text)}`);
    // Byte-exact: the offset must address the actual '[' byte.
    assert.equal(Buffer.from(text, 'utf8')[offsets[0]], '['.charCodeAt(0));
  }
});

test('CRLF documents keep byte-exact offsets (\\r\\n is 2 bytes)', () => {
  // markdown-it's normalize rule rewrites \r\n → \n inside state.src; the
  // offsets must still be computed against the RAW CRLF text.
  const text = '- [ ] a\r\n- [x] b\r\n';
  const offsets = taskOffsets(render(text));
  assert.equal(offsets.length, 2);
  assert.deepEqual(offsets, [2, 11]);
  assert.equal(Buffer.from(text, 'utf8')[2], '['.charCodeAt(0));
  assert.equal(Buffer.from(text, 'utf8')[11], '['.charCodeAt(0));
});

test('CRLF multi-line section with headings is byte-exact', () => {
  const text = '# H\r\n\r\n- [ ] first\r\n- [x] second\r\n';
  const offsets = taskOffsets(render(text));
  assert.deepEqual(offsets, [9, 22]);
  assert.equal(Buffer.from(text, 'utf8')[9], '['.charCodeAt(0));
  assert.equal(Buffer.from(text, 'utf8')[22], '['.charCodeAt(0));
});

test('CRLF section start shifts stay byte-exact', () => {
  const text = '## Head\r\n\r\n- [ ] task\r\n';
  const offsets = taskOffsets(render(text, 500));
  assert.equal(offsets.length, 1);
  // Section-relative: '## Head\r\n\r\n' = 11 bytes, '- ' → '[' at 13.
  assert.equal(offsets[0], 13);
});

test('nested list task items keep byte-exact offsets', () => {
  const text = '- parent\n  - [ ] nested\n';
  const offsets = taskOffsets(render(text));
  assert.equal(offsets.length, 1);
  assert.equal(offsets[0], 13);
  assert.equal(Buffer.from(text, 'utf8')[13], '['.charCodeAt(0));
});

test('escaped marker - \\[ \\] is not a task item', () => {
  const text = '- \\[ \\] not task\n\n- [ ] real\n';
  const offsets = taskOffsets(render(text));
  assert.equal(offsets.length, 1);
  assert.equal(offsets[0], markerByteOffset(text, ' '));
});

// MDN: audit fix 2026-12-28 (review-flash-3 blocker 2) — markdown-it's
// `normalize` treats lone \r, NEL (U+0085), LS (U+2028) and U+2424 as line
// separators too; the offsets must split the RAW text the same way, or
// map[0] points at the wrong line and the click flips a NEIGHBORING marker.
test('U+2028 line separator keeps byte-exact offsets', () => {
  const text = '- [ ] a\u2028b\n- [ ] c\n- [ ] d\n';
  const offsets = taskOffsets(render(text));
  assert.equal(offsets.length, 3);
  // U+2028 is 3 UTF-8 bytes: line 0 = '- [ ] a' (7) + 3 = line 1 start 10.
  assert.deepEqual(offsets, [2, 14, 22]);
  assert.equal(Buffer.from(text, 'utf8')[2], '['.charCodeAt(0));
  assert.equal(Buffer.from(text, 'utf8')[14], '['.charCodeAt(0));
  assert.equal(Buffer.from(text, 'utf8')[22], '['.charCodeAt(0));
});

test('lone CR line separator keeps byte-exact offsets', () => {
  const text = '- [ ] a\r- [ ] c\n- [ ] d\n';
  const offsets = taskOffsets(render(text));
  assert.equal(offsets.length, 3);
  assert.deepEqual(offsets, [2, 10, 18]);
  assert.equal(Buffer.from(text, 'utf8')[10], '['.charCodeAt(0));
});

test('U+0085 (NEL) line separator keeps byte-exact offsets', () => {
  const text = '- [ ] a\u0085b\n- [ ] c\n- [ ] d\n';
  const offsets = taskOffsets(render(text));
  assert.equal(offsets.length, 3);
  assert.deepEqual(offsets, [2, 13, 21]);
  assert.equal(Buffer.from(text, 'utf8')[13], '['.charCodeAt(0));
});

test('U+2424 line separator keeps byte-exact offsets', () => {
  const text = '- [ ] a\u2424b\n- [ ] c\n- [ ] d\n';
  const offsets = taskOffsets(render(text));
  assert.equal(offsets.length, 3);
  assert.deepEqual(offsets, [2, 14, 22]);
  assert.equal(Buffer.from(text, 'utf8')[14], '['.charCodeAt(0));
});

// MDN: audit fix 2026-12-28 (review-flash-3, repeat-review blocker 1) —
// markdown-it's normalize treats \r\u0085 (CR + NEL) as ONE separator
// (/\r[\n\u0085]?|[\u2424\u2028\u0085]/g). The old class-based pattern
// [\r\n\u0085\u2028\u2424] matched \r and \u0085 as TWO separators, so
// srcLines/lineByteStarts desynchronized from the parser's line numbers
// and every checkbox AFTER the \r\u0085 pointed one marker too early —
// a click on task d flipped task c instead.
test('CR+NEL (\\r\\u0085) is ONE separator, not two', () => {
  const text = '- [ ] a\r\u0085- [ ] c\n- [ ] d\n';
  const offsets = taskOffsets(render(text));
  assert.equal(offsets.length, 3);
  // Line 0 '- [ ] a' (7 bytes) + separator \r\u0085 (3 bytes) → line 1
  // starts at 10, '[' at 12; line 1 '- [ ] c' + '\n' (1 byte) → line 2
  // '[' at 20.
  assert.deepEqual(offsets, [2, 12, 20]);
  for (const off of offsets) {
    assert.equal(Buffer.from(text, 'utf8')[off], '['.charCodeAt(0));
  }
  // Each offset addresses ITS OWN marker: offset 12 → '- [ ] c', 20 →
  // '- [ ] d' (the old bug made 12 point at c while checkbox #3 belonged
  // to d — clicking d flipped c).
  const bytes = Buffer.from(text, 'utf8');
  assert.equal(bytes.slice(12, 20).toString('utf8'), '[ ] c\n- ');
  assert.equal(bytes.slice(20).toString('utf8'), '[ ] d\n');
});

test('CR+NEL with a checked marker keeps the byte-exact offset', () => {
  const text = '- [ ] a\r\u0085- [x] c\n- [ ] d\n';
  const offsets = taskOffsets(render(text));
  assert.deepEqual(offsets, [2, 12, 20]);
  // offset 12 must be the CHECKED marker (c), 20 the unchecked (d).
  const html = render(text);
  const checked = /data-mdn-task-offset="12"[^>]*data-mdn-task-marked="1"/.test(html)
    || /data-mdn-task-marked="1"[^>]*data-mdn-task-offset="12"/.test(html);
  assert.ok(checked, 'offset 12 belongs to the [x] marker of line c');
});

// MDN: review follow-up — plain lazy continuation and other shapes the
// reviewer asked to pin down explicitly.
test('lazy continuation keeps the offset (line prefix of item start)', () => {
  const text = '- [ ] first\n  second\n- [x] b\n';
  const offsets = taskOffsets(render(text));
  assert.deepEqual(offsets, [2, 23]);
  assert.equal(Buffer.from(text, 'utf8')[23], '['.charCodeAt(0));
});

test('empty task item renders no checkbox', () => {
  const text = '- [ ]\n- [x] b\n';
  const offsets = taskOffsets(render(text));
  // '- [ ]' with no trailing space/content: markdown-it emits no task
  // paragraph for it ('- [ ] ' would) — only b's marker exists.
  assert.deepEqual(offsets, [8]);
});

test('ordered task items get byte-exact offsets (single and multi-digit)', () => {
  const text = '1. [ ] one\n10. [ ] ten\n';
  const offsets = taskOffsets(render(text));
  // '1. ' → '[' at byte 3; line 1 is '10. [ ] ten' → '[' at byte 15.
  assert.deepEqual(offsets, [3, 15]);
  assert.equal(Buffer.from(text, 'utf8')[3], '['.charCodeAt(0));
  assert.equal(Buffer.from(text, 'utf8')[15], '['.charCodeAt(0));
});

test('marker on a continuation line emits a checkbox without an offset', () => {
  // '-   \n  [ ] x': the item's map[0] is the '-   ' line whose prefix
  // matches, but the marker lives on the NEXT line — the line-prefix
  // formula cannot see it, so the checkbox is rendered without
  // data-mdn-task-offset (safe refusal in routeTaskClick).
  const text = '-   \n  [ ] x\n';
  const html = render(text);
  const offsets = taskOffsets(html);
  assert.equal(offsets.length, 0);
  assert.ok(/data-mdn-task-index="0"/.test(html), 'checkbox rendered');
  assert.ok(!/data-mdn-task-offset/.test(html), 'offset omitted (unverifiable)');
});

test('mixed separators (CRLF + CR + LS) keep byte-exact offsets', () => {
  const text = 'a\r\nb\rc\u2028d\n- [ ] task\n';
  const offsets = taskOffsets(render(text));
  assert.equal(offsets.length, 1);
  assert.equal(offsets[0], markerByteOffset(text, ' '));
  assert.equal(Buffer.from(text, 'utf8')[offsets[0]], '['.charCodeAt(0));
});

// MDN: audit fix 2026-12-28 (review-flash-3 blocker 1) — integration test:
// an UNCHANGED section keeps its DOM (diffSections re-renders only changed
// hashes); with the old ABSOLUTE offsets a click after an earlier section
// shrank flipped the WRONG checkbox. The offset must stay valid because it
// is relative, and routeTaskClick adds the CURRENT startOffset.
test('stale-offset regression: unchanged section survives an earlier edit', async () => {
  const { diffSections, sectionHash } = await import('../src/core/section_pipeline.js');

  const before = [
    { id: '0', startOffset: 0, endOffset: 22, text: '# A\n- [x] aaaaaaaaaa\n' },
    { id: '1', startOffset: 22, endOffset: 47, text: '# B\n- [ ] b1\n- [ ] b2\n' },
  ];
  let updates = diffSections(before, new Map());

  // The user shortens section A by 5 bytes; section B's TEXT (hash) is
  // unchanged, so diffSections must NOT re-render it. Note section B's
  // startOffset moves 22 → 12 (section A now ends at byte 12).
  const after = [
    { id: '0', startOffset: 0, endOffset: 12, text: '# A\n- [x] a\n' },
    { id: '1', startOffset: 12, endOffset: 37, text: '# B\n- [ ] b1\n- [ ] b2\n' },
  ];
  // The state after the FIRST render: both sections already rendered.
  const prevState = new Map([
    ['0', { hash: sectionHash(before[0].text) }],
    ['1', { hash: sectionHash(before[1].text) }],
  ]);
  updates = diffSections(after, prevState);
  const reRendered = updates.filter((u) => !u.removed).map((u) => u.sectionId);
  assert.deepEqual(reRendered, ['0'], 'only section 0 may re-render');

  // The DOM node for section 1 kept its old section-relative offsets — they
  // are still valid. The absolute offset is computed at CLICK time from the
  // CURRENT startOffset (12): the first '[' of '# B\n- [ ] b1\n- [ ] b2\n'
  // sits at section-relative byte 6, so absolute = 6 + 12 = 18.
  const docText = after.map((s) => s.text).join('');
  const sectionText = after[1].text;
  const relativeOffset = Buffer.from(sectionText, 'utf8').indexOf(Buffer.from('[ ]', 'utf8'));
  const absolute = relativeOffset + after[1].startOffset;
  assert.equal(docText.slice(absolute, absolute + 3), '[ ]');
  // That address is the b1 marker (not b2's, which the stale absolute
  // offset 22+6=28 used to hit).
  assert.ok(docText.slice(absolute).startsWith('[ ] b1'));
});
