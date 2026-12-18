// MDN: golden tests for the section pipeline — .md → .html per preset.
// The core is deterministic and DOM-free for markdown-it itself; the
// sanitizer needs a DOM, so tests run the raw md.render path and compare
// against golden files in ../golden/.

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, readdirSync, writeFileSync, existsSync, mkdirSync } from 'node:fs';
import { resolve, basename, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { createMarkdownIt } from '../src/core/markdown_extension.js';

const root = dirname(fileURLToPath(import.meta.url));
const goldenDir = resolve(root, 'golden');
const casesDir = resolve(root, 'cases');

// MDN: UPDATE_GOLDEN=1 regenerates goldens after an INTENTIONAL output change.
const UPDATE_GOLDEN = process.env.UPDATE_GOLDEN === '1';

function ensureDir(dir) {
  if (!existsSync(dir)) mkdirSync(dir, { recursive: true });
}

async function run() {
  const files = readdirSync(casesDir).filter((f) => f.endsWith('.md'));
  assert.ok(files.length > 0, 'no .md cases found');

  for (const preset of ['zero', 'commonmark', 'gfm', 'default']) {
    const md = await createMarkdownIt(preset);
    for (const file of files) {
      const source = readFileSync(resolve(casesDir, file), 'utf8');
      const goldenPath = resolve(goldenDir, preset, `${file}.html`);
      const actual = md.render(source);
      if (UPDATE_GOLDEN || !existsSync(goldenPath)) {
        ensureDir(resolve(goldenDir, preset));
        writeFileSync(goldenPath, actual);
      }
      const golden = readFileSync(goldenPath, 'utf8');
      assert.equal(
        actual,
        golden,
        `preset=${preset} case=${file}: output differs from golden (run UPDATE_GOLDEN=1 if intentional)`,
      );
    }
  }
}

test('golden: markdown-it output per preset matches golden files', { timeout: 30000 }, async () => {
  await run();
});
