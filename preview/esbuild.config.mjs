// MDN: esbuild config for the preview bundle.
// Bundles preview/src → single IIFE file resources/preview/mdn-preview.js
// loaded by the WebView2 host page. Keeps the StackEdit port dependency graph
// self-contained (no network at plugin runtime).

import { build } from 'esbuild';
import { mkdirSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)));
const outDir = resolve(root, '../resources/preview');

mkdirSync(outDir, { recursive: true });

const result = await build({
  entryPoints: [resolve(root, 'src/main.js')],
  bundle: true,
  format: 'iife',
  globalName: 'mdnPreview',
  target: 'es2022',
  minify: true,
  sourcemap: false,
  outfile: resolve(outDir, 'mdn-preview.js'),
  platform: 'browser',
  legalComments: 'inline', // keep Apache-2.0 attribution of ported StackEdit code
  logLevel: 'info',
});

console.log(`bundle: ${result.outputFiles?.length ?? 0} files -> ${outDir}`);
