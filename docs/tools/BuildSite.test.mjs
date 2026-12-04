import assert from 'node:assert/strict';
import { existsSync, mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';

import { buildSite, pages, renderBlocks, slugOf } from './BuildSite.mjs';

const docsDirectory = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const repositoryDirectory = resolve(docsDirectory, '..');

test('Markdown blocks render as expected', () => {
    const html = renderBlocks([
        '## 4. Captured variables and `\\k{…}`',
        '',
        '| Construct | Meaning |',
        '|---|---|',
        '| `a\\|b` | **either** [one](syntax.md#x) |',
        '',
        '- first',
        '  - nested',
        '- second with `code`',
        '',
        '3. three',
        '4. four',
        '',
        '```python',
        'x = "<tag>"',
        '```',
        'A *line* with <https://example.org> and [the license](../LICENSE).',
    ]);
    assert.match(html, /<h2 id="4-captured-variables-and-k">4\. Captured variables and <code>\\k\{…\}<\/code><\/h2>/);
    assert.match(html, /<td><code>a\|b<\/code><\/td><td><strong>either<\/strong> <a href="syntax.html#x">one<\/a><\/td>/);
    assert.match(html, /<ul>\n<li>first\n<ul>\n<li>nested<\/li>\n<\/ul><\/li>\n<li>second with <code>code<\/code><\/li>\n<\/ul>/);
    assert.match(html, /<ol start="3">/);
    assert.match(html, /<pre><code class="language-python">x = &quot;&lt;tag&gt;&quot;<\/code><\/pre>/);
    assert.match(html, /<em>line<\/em> with <a href="https:\/\/example.org">/);
    assert.match(html, /href="https:\/\/github.com\/ITGourmand\/Algex\/blob\/main\/LICENSE"/);
    assert.equal(slugOf('5. Lists `[]` and recursion'), '5-lists--and-recursion');
});

test('raw HTML passes through, code blocks live inside lists', () => {
    const html = renderBlocks([
        '- install:',
        '',
        '  ```sh',
        '  pip install algex',
        '',
        '  python -m algex',
        '  ```',
        '- then <kbd>Ctrl</kbd>+<kbd>C</kbd>, not `<kbd>`',
        '',
        '<details>',
        '<summary>More</summary>',
        '',
        'Hidden *text*.',
        '',
        '</details>',
        '',
        '<!-- a comment',
        'over two lines -->',
        'Text with <br> and <https://example.org> and a < b.',
    ]);
    assert.match(html, /<li><p>install:<\/p>\n<pre><code class="language-sh">pip install algex\n\npython -m algex<\/code><\/pre><\/li>/);
    assert.match(html, /<li>then <kbd>Ctrl<\/kbd>\+<kbd>C<\/kbd>, not <code>&lt;kbd&gt;<\/code><\/li>/);
    assert.match(html, /<details>\n<summary>More<\/summary>\n<p>Hidden <em>text<\/em>\.<\/p>\n<\/details>/);
    assert.match(html, /<!-- a comment\nover two lines -->/);
    assert.match(html, /<p>Text with <br> and <a href="https:\/\/example.org">https:\/\/example.org<\/a> and a &lt; b\.<\/p>/);
});

test('every page builds and every link of the site resolves', () => {
    const output = mkdtempSync(join(tmpdir(), 'algex-site-'));
    try {
        buildSite(docsDirectory, output, 'test');
        const idsOf = new Map();
        for (const page of pages) {
            const html = readFileSync(join(output, page.file.replace(/\.md$/, '.html')), 'utf8');
            idsOf.set(page.file.replace(/\.md$/, '.html'), { html, ids: new Set([...html.matchAll(/ id="([^"]+)"/g)].map((match) => match[1])) });
        }
        const problems = [];
        for (const [file, { html }] of idsOf) {
            for (const [, href] of html.matchAll(/ href="([^"]+)"/g)) {
                if (href.startsWith('https://github.com/ITGourmand/Algex/blob/main/') || href.startsWith('https://github.com/ITGourmand/Algex/tree/main/')) {
                    const path = href.replace(/^https:\/\/github.com\/ITGourmand\/Algex\/(?:blob|tree)\/main\//, '').replace(/#.*$/, '');
                    if (!existsSync(join(repositoryDirectory, path))) {
                        problems.push(`${file}: ${href} (no such file in the repository)`);
                    }
                    continue;
                }
                if (/^(?:https?:|mailto:|data:)/.test(href) || href === 'site.css') {
                    continue;
                }
                const [target, anchor] = href.split('#');
                const page = idsOf.get(target === '' ? file : target);
                if (!page) {
                    problems.push(`${file}: ${href} (no such page)`);
                } else if (anchor && !page.ids.has(decodeURIComponent(anchor))) {
                    problems.push(`${file}: ${href} (no such section)`);
                }
            }
        }
        assert.deepEqual(problems, []);
        assert.ok(existsSync(join(output, 'site.css')));
    } finally {
        rmSync(output, { recursive: true, force: true });
    }
});
