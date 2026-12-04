// Builds the documentation site from the Markdown pages of docs/: node docs/tools/BuildSite.mjs DOCS OUTPUT [VERSION]
import { copyFileSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join, posix } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const toolsDirectory = dirname(fileURLToPath(import.meta.url));
const repositoryUrl = 'https://github.com/ITGourmand/Algex';
const playgroundUrl = 'https://itgourmand.github.io/Algex/';

export const pages = [
    { file: 'index.md', label: 'Overview' },
    { file: 'syntax.md', label: 'Syntax' },
    { file: 'command-line.md', label: 'The algex command' },
    { file: 'python.md', label: 'Python' },
    { file: 'javascript.md', label: 'JavaScript and WebAssembly' },
    { file: 'cpp.md', label: 'C++ API' },
    { file: 'building.md', label: 'Building from source' },
    { file: 'internals.md', label: 'How it works' },
    { file: 'releasing.md', label: 'Releases' },
    { file: 'limits.md', label: 'Known limits' },
];

const listMarker = /^(\s*)([-*+]|\d+[.)])(\s+)/;
const fenceLine = /^```([\w+-]*)\s*$/;
const headingLine = /^(#{1,6})\s+(.+?)\s*#*\s*$/;
const ruleLine = /^(?:-{3,}|\*{3,})\s*$/;
const tableSeparator = /^\s*\|?\s*:?-+:?\s*(?:\|\s*:?-+:?\s*)*\|?\s*$/;
const htmlBlockStart = /^ {0,3}(?:<!--|<\/?[A-Za-z][\w-]*(?:\s|\/?>|$))/;

export function escapeHtml(text) {
    return text.replaceAll('&', '&amp;').replaceAll('<', '&lt;').replaceAll('>', '&gt;').replaceAll('"', '&quot;');
}

export function slugOf(markdown) {
    const plain = markdown.replace(/\[([^\]]*)\]\([^)]*\)/g, '$1').replace(/[`*_]/g, '');
    return plain.toLowerCase().replace(/[^\p{L}\p{N}\s-]/gu, '').trim().replace(/\s/g, '-');
}

function linkTarget(url) {
    if (/^(?:[a-z]+:|#)/i.test(url)) {
        return url;
    }
    const page = /^([\w-]+)\.md(#.*)?$/.exec(url);
    if (page) {
        return `${page[1]}.html${page[2] ?? ''}`;
    }
    const path = posix.normalize(posix.join('docs', url));
    return `${repositoryUrl}/${path.endsWith('/') ? 'tree' : 'blob'}/main/${path}`;
}

export function renderInline(text) {
    const tokens = /`([^`]+)`|<(https?:\/\/[^>\s]+)>|(<!--[\s\S]*?-->|<\/?[A-Za-z][\w-]*(?:\s+[^<>]*?)?\s*\/?>)|\[([^\]]+)\]\(([^)\s]+)\)|\*\*(.+?)\*\*|\*([^*\s](?:[^*]*[^*\s])?)\*/g;
    let html = '';
    let consumed = 0;
    for (const match of text.matchAll(tokens)) {
        html += escapeHtml(text.slice(consumed, match.index));
        consumed = match.index + match[0].length;
        const [, code, autolink, rawHtml, linkText, linkUrl, strong, emphasis] = match;
        if (code !== undefined) {
            html += `<code>${escapeHtml(code)}</code>`;
        } else if (autolink !== undefined) {
            html += `<a href="${escapeHtml(autolink)}">${escapeHtml(autolink)}</a>`;
        } else if (rawHtml !== undefined) {
            html += rawHtml;
        } else if (linkText !== undefined) {
            html += `<a href="${escapeHtml(linkTarget(linkUrl))}">${renderInline(linkText)}</a>`;
        } else if (strong !== undefined) {
            html += `<strong>${renderInline(strong)}</strong>`;
        } else {
            html += `<em>${renderInline(emphasis)}</em>`;
        }
    }
    return html + escapeHtml(text.slice(consumed));
}

function leadingSpaces(line) {
    return line.length - line.trimStart().length;
}

function startsBlock(lines, index) {
    const line = lines[index];
    return fenceLine.test(line) || headingLine.test(line) || ruleLine.test(line) || listMarker.test(line) || line.startsWith('>') || htmlBlockStart.test(line)
        || (line.trimStart().startsWith('|') && index + 1 < lines.length && tableSeparator.test(lines[index + 1]));
}

function splitCells(row) {
    const trimmed = row.trim().replace(/^\|/, '').replace(/\|$/, '');
    return trimmed.split(/(?<!\\)\|/).map((cell) => cell.trim().replaceAll('\\|', '|'));
}

function renderTable(lines, index) {
    const header = splitCells(lines[index]);
    const alignments = splitCells(lines[index + 1]).map((cell) => (cell.startsWith(':') && cell.endsWith(':') ? 'center' : cell.endsWith(':') ? 'right' : null));
    const cell = (tag, content, column) => `<${tag}${alignments[column] ? ` style="text-align:${alignments[column]}"` : ''}>${renderInline(content)}</${tag}>`;
    let next = index + 2;
    const rows = [];
    while (next < lines.length && lines[next].trimStart().startsWith('|')) {
        rows.push(splitCells(lines[next]));
        next += 1;
    }
    const head = header.some((content) => content !== '') ? `<thead><tr>${header.map((content, column) => cell('th', content, column)).join('')}</tr></thead>` : '';
    const body = rows.map((row) => `<tr>${header.map((_, column) => cell('td', row[column] ?? '', column)).join('')}</tr>`).join('\n');
    return { html: `<div class="table"><table>${head}<tbody>\n${body}\n</tbody></table></div>`, next };
}

function renderList(lines, index, headings) {
    const [, indentText, marker] = listMarker.exec(lines[index]);
    const indent = indentText.length;
    const ordered = /\d/.test(marker);
    const items = [];
    let next = index;
    while (next < lines.length) {
        const item = listMarker.exec(lines[next]);
        if (!item || item[1].length !== indent || /\d/.test(item[2]) !== ordered) {
            break;
        }
        const contentIndent = item[0].length;
        const itemLines = [lines[next].slice(contentIndent)];
        let loose = false;
        next += 1;
        while (next < lines.length) {
            const line = lines[next];
            if (line.trim() === '') {
                let ahead = next;
                while (ahead < lines.length && lines[ahead].trim() === '') {
                    ahead += 1;
                }
                if (ahead < lines.length && leadingSpaces(lines[ahead]) >= contentIndent) {
                    loose = true;
                    itemLines.push('');
                    next += 1;
                    continue;
                }
                break;
            }
            if (leadingSpaces(line) >= contentIndent) {
                itemLines.push(line.slice(contentIndent));
            } else if (leadingSpaces(line) > indent && !listMarker.test(line)) {
                itemLines.push(line.trimStart());
            } else {
                break;
            }
            next += 1;
        }
        let inner = renderBlocks(itemLines, headings);
        if (!loose) {
            inner = inner.replace(/<p>([\s\S]*?)<\/p>/g, '$1');
        }
        items.push(`<li>${inner}</li>`);
    }
    const start = ordered ? Number.parseInt(marker, 10) : 1;
    const tag = ordered ? 'ol' : 'ul';
    return { html: `<${tag}${start !== 1 ? ` start="${start}"` : ''}>\n${items.join('\n')}\n</${tag}>`, next };
}

export function renderBlocks(lines, headings = []) {
    const blocks = [];
    let index = 0;
    while (index < lines.length) {
        const line = lines[index];
        if (line.trim() === '') {
            index += 1;
            continue;
        }
        const fence = fenceLine.exec(line);
        if (fence) {
            const code = [];
            index += 1;
            while (index < lines.length && !/^```\s*$/.test(lines[index])) {
                code.push(lines[index]);
                index += 1;
            }
            index += 1;
            blocks.push(`<pre><code${fence[1] ? ` class="language-${fence[1]}"` : ''}>${escapeHtml(code.join('\n'))}</code></pre>`);
            continue;
        }
        const heading = headingLine.exec(line);
        if (heading) {
            const level = heading[1].length;
            const id = slugOf(heading[2]);
            headings.push({ level, id, html: renderInline(heading[2]) });
            blocks.push(`<h${level} id="${id}">${renderInline(heading[2])}</h${level}>`);
            index += 1;
            continue;
        }
        if (ruleLine.test(line)) {
            blocks.push('<hr>');
            index += 1;
            continue;
        }
        if (line.trimStart().startsWith('|') && index + 1 < lines.length && tableSeparator.test(lines[index + 1])) {
            const table = renderTable(lines, index);
            blocks.push(table.html);
            index = table.next;
            continue;
        }
        if (listMarker.test(line)) {
            const list = renderList(lines, index, headings);
            blocks.push(list.html);
            index = list.next;
            continue;
        }
        if (htmlBlockStart.test(line)) {
            const raw = [];
            const comment = line.trimStart().startsWith('<!--');
            while (index < lines.length && (comment ? !raw.some((rawLine) => rawLine.includes('-->')) : lines[index].trim() !== '')) {
                raw.push(lines[index]);
                index += 1;
            }
            blocks.push(raw.join('\n'));
            continue;
        }
        if (line.startsWith('>')) {
            const quoted = [];
            while (index < lines.length && lines[index].startsWith('>')) {
                quoted.push(lines[index].replace(/^>\s?/, ''));
                index += 1;
            }
            blocks.push(`<blockquote>${renderBlocks(quoted, headings)}</blockquote>`);
            continue;
        }
        const paragraph = [line.trim()];
        index += 1;
        while (index < lines.length && lines[index].trim() !== '' && !startsBlock(lines, index)) {
            paragraph.push(lines[index].trim());
            index += 1;
        }
        blocks.push(`<p>${renderInline(paragraph.join('\n'))}</p>`);
    }
    return blocks.join('\n');
}

function renderPage(page, markdown, version) {
    const headings = [];
    const content = renderBlocks(markdown.split(/\r?\n/), headings);
    const title = headings.find((heading) => heading.level === 1);
    const plainTitle = title ? title.html.replace(/<[^>]+>/g, '') : page.label;
    const sections = headings.filter((heading) => heading.level === 2);
    const navigation = pages.map((entry) => {
        const current = entry.file === page.file ? ' aria-current="page"' : '';
        return `<li><a href="${entry.file.replace(/\.md$/, '.html')}"${current}>${escapeHtml(entry.label)}</a></li>`;
    }).join('\n');
    const onThisPage = sections.length > 1
        ? `<p class="toc-title">On this page</p>\n<ul class="toc-sections">\n${sections.map((section) => `<li><a href="#${section.id}">${section.html}</a></li>`).join('\n')}\n</ul>`
        : '';
    const documentTitle = page.file === 'index.md' ? 'Algex documentation' : `${plainTitle} | Algex`;
    return `<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>${escapeHtml(documentTitle)}</title>
<meta name="description" content="Algex: regular expressions that can count, read numbers and check conditions. ${escapeHtml(plainTitle)}.">
<link rel="icon" href="data:,">
<link rel="stylesheet" href="site.css">
</head>
<body>
<a class="skip" href="#content">Skip to the content</a>
<header class="masthead">
<a class="wordmark" href="index.html">Algex <span class="formula" aria-hidden="true"><var>a</var><sup><var>n</var></sup><var>b</var><sup><var>n</var></sup><var>c</var><sup><var>n</var></sup></span></a>
<nav class="site-links" aria-label="Algex">
<a href="${playgroundUrl}">Playground</a>
<a href="${repositoryUrl}">Source</a>
<a href="${repositoryUrl}/releases">Downloads</a>
</nav>
</header>
<div class="layout">
<nav class="toc" aria-label="Documentation">
<ul class="toc-pages">
${navigation}
</ul>
${onThisPage}
</nav>
<main id="content" class="prose">
${content}
</main>
</div>
<footer class="colophon">
<p>Algex ${escapeHtml(version)}, under the MIT license. <a href="${repositoryUrl}/blob/main/docs/${page.file}">Edit this page on GitHub</a>.</p>
</footer>
</body>
</html>
`;
}

export function buildSite(docsDirectory, outputDirectory, version = 'dev') {
    mkdirSync(outputDirectory, { recursive: true });
    for (const page of pages) {
        const markdown = readFileSync(join(docsDirectory, page.file), 'utf8');
        writeFileSync(join(outputDirectory, page.file.replace(/\.md$/, '.html')), renderPage(page, markdown, version));
    }
    copyFileSync(join(toolsDirectory, 'site.css'), join(outputDirectory, 'site.css'));
}

if (import.meta.url === pathToFileURL(process.argv[1] ?? '').href) {
    const [docsDirectory, outputDirectory, version] = process.argv.slice(2);
    if (!docsDirectory || !outputDirectory) {
        console.error('usage: node docs/tools/BuildSite.mjs DOCS OUTPUT [VERSION]');
        process.exit(2);
    }
    buildSite(docsDirectory, outputDirectory, version);
    console.log(`${pages.length} pages -> ${outputDirectory}`);
}
