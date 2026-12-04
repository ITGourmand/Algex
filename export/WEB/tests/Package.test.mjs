import assert from 'node:assert/strict';
import { existsSync, readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';

const buildDirectory = process.env.ALGEX_WEB_MODULE
    ? dirname(process.env.ALGEX_WEB_MODULE)
    : fileURLToPath(new URL('../../../.build/web/bin', import.meta.url));
const version = readFileSync(new URL('../../../VERSION', import.meta.url), 'utf8').trim();
const built = (name) => readFileSync(join(buildDirectory, name), 'utf8');
const decoded = (dataUrl) => decodeURIComponent(dataUrl.slice(dataUrl.indexOf(',') + 1));

test('the npm package names the built files at the version of the VERSION file', () => {
    const manifest = JSON.parse(built('package.json'));
    assert.equal(manifest.version, version);
    assert.equal(manifest.exports['.'].default, './algex.mjs');
    assert.equal(manifest.exports['.'].types, './algex.d.mts');
    for (const file of manifest.files) {
        assert.ok(existsSync(join(buildDirectory, file)), `${file} is built`);
    }
});

test('the WebAssembly is embedded in algex-core.mjs', () => {
    assert.ok(!existsSync(join(buildDirectory, 'algex-core.wasm')), 'no separate .wasm file');
});

test('the single-file playground inlines the page, its style and every module', async () => {
    const html = built('algex-playground.html');
    assert.doesNotMatch(html, /<link rel="stylesheet"|<script type="module" src=/);
    assert.ok(html.includes(built('playground.css')), 'the style is inlined');
    const importMap = JSON.parse(/<script type="importmap">(.*?)<\/script>/s.exec(html)[1]);
    assert.deepEqual(Object.keys(importMap.imports).sort(), ['algex', 'algex-api', 'algex-core']);
    assert.equal(decoded(importMap.imports['algex-core']), built('algex-core.mjs'));
    assert.equal(decoded(importMap.imports['algex-api']), built('algex-api.mjs'));
    assert.match(decoded(importMap.imports.algex), /from 'algex-core'/);
    const playground = /<script type="module">\n(.*?)<\/script>/s.exec(html)[1];
    assert.match(playground, /from 'algex';/);
    const api = await import(importMap.imports['algex-api']);
    assert.equal(typeof api.bindAlgex, 'function');
});
