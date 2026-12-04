import { readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';

const [buildDirectory, outputPath] = process.argv.slice(2);
if (!buildDirectory || !outputPath) {
    throw new Error('usage: node SingleFilePlayground.mjs <web build directory> <output.html>');
}

const read = (name) => readFileSync(join(buildDirectory, name), 'utf8');
const bareSpecifiers = (source) =>
    source.replaceAll("from './algex.mjs'", "from 'algex'").replaceAll("from './algex-api.mjs'", "from 'algex-api'").replaceAll("from './algex-core.mjs'", "from 'algex-core'");
const moduleUrl = (source) => `data:text/javascript;charset=utf-8,${encodeURIComponent(source)}`;

function inlined(source, element) {
    if (source.toLowerCase().includes(`</${element}`)) {
        throw new Error(`cannot inline a source that contains </${element}`);
    }
    return source;
}

function replacedOnce(html, placeholder, replacement) {
    const parts = html.split(placeholder);
    if (parts.length !== 2) {
        throw new Error(`expected exactly one ${placeholder} in index.html`);
    }
    return parts.join(replacement);
}

const importMap = {
    imports: {
        algex: moduleUrl(bareSpecifiers(read('algex.mjs'))),
        'algex-api': moduleUrl(read('algex-api.mjs')),
        'algex-core': moduleUrl(read('algex-core.mjs')),
    },
};

let html = read('index.html');
html = replacedOnce(html, '<link rel="stylesheet" href="playground.css">', `<style>\n${inlined(read('playground.css'), 'style')}</style>`);
html = replacedOnce(
    html,
    '<script type="module" src="playground.mjs"></script>',
    `<script type="importmap">${JSON.stringify(importMap)}</script>\n    <script type="module">\n${inlined(bareSpecifiers(read('playground.mjs')), 'script')}</script>`,
);
writeFileSync(outputPath, html);
