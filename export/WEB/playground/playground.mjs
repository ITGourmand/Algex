import { AlgexBudgetError, AlgexCompileError, loadAlgex } from './algex.mjs';

const backtrackingBudget = 5_000_000;
const defaultFlags = 'u';
const highlightedMatchLimit = 2000;
const listedMatchLimit = 500;
const checkedLineLimit = 1000;
const explainedLineLimit = 300;

const presets = [
    {
        name: 'Netstrings: a length, then that many characters',
        pattern: String.raw`(?<n>\d+):(?<data>.{n}),`,
        text: '3:abc,5:hello,3:été,4:déjà,2:😀!,12:hello world!,0:,',
        mode: 'matches',
    },
    {
        name: 'Netstrings counted in bytes (flag u off)',
        pattern: String.raw`(?<n>\d+):(?<data>.{n}),`,
        flags: '',
        text: '3:abc,5:été,4:😀,6:déjà,3:été',
        mode: 'matches',
    },
    {
        name: 'Words of every script, with their length',
        pattern: String.raw`\b(?<word>\p{L}+)\b`,
        where: 'len(word) >= 5',
        text: 'Déjà vu, naïve forêt — Ελληνικά, кириллица, 日本語のテキスト',
        mode: 'matches',
    },
    {
        name: 'Equal runs of a, b and c',
        pattern: 'a{n}b{n}c{n}',
        text: 'abc\naabbcc\naaabbcc\naaabbbccc\nabcc',
        mode: 'lines',
    },
    {
        name: 'Additions that are correct',
        pattern: String.raw`(?<a>\d+)\+(?<b>\d+)=(?<c>\d+)`,
        where: 'c == a + b',
        text: '12+30=42\n12+30=43\n7+8=15\n100+1=11',
        mode: 'lines',
    },
    {
        name: 'Lines with the same number of columns',
        pattern: String.raw`((\w+,){c}\w+\n){r}`,
        text: 'id,name,year\n1,ada,1815\n2,alan\n3,grace,1906\n',
        mode: 'matches',
    },
    {
        name: 'Lines whose length is a prime number',
        pattern: '.{n}',
        where: 'isPrime(n)',
        text: 'ab\nabc\nabcd\nabcde\nabcdefg',
        mode: 'lines',
    },
    {
        name: 'A word, a dash, then the same word reversed',
        pattern: String.raw`(?<w>[a-z]+)-\k{reverse(w)}`,
        text: 'abc-cba\nabc-abc\nlevel-level\nstressed-desserts',
        mode: 'lines',
    },
    {
        name: 'A list of netstrings with their lengths',
        pattern: String.raw`(?:(?<n[]>\d+):.{n},)*`,
        text: '3:abc,5:hello,1:x,\n3:abc,5:hell,',
        mode: 'lines',
    },
    {
        name: 'Blocks of a whose sizes add up to 5',
        pattern: '(?:a{c[]}b)*',
        where: 'sum(c) == 5',
        text: 'aabaaab\nabab\naaaaab\nbbbaaaaab',
        mode: 'lines',
    },
    {
        name: 'Balanced parentheses',
        pattern: String.raw`\((?:[^()]|(?R))*\)`,
        text: 'f(a, (b), g(c(d))) + (x',
        mode: 'matches',
    },
    {
        name: 'Brackets of three kinds, with a stack',
        pattern: String.raw`(?:(?<o[]>[(\[{])|(?<c[]>[)\]}])(?{ contains("()[]{}", o + c) })(?<-o>)|[^()\[\]{}])*`,
        where: 'count(o) == 0',
        text: '([]{x})\nf(a[1], {b: 2})\n([)]\n())(\n((',
        mode: 'lines',
    },
    {
        name: 'IPv4 addresses',
        pattern: String.raw`(?<a>\d{1,3})\.(?<b>\d{1,3})\.(?<c>\d{1,3})\.(?<d>\d{1,3})`,
        where: 'max(a, b, c, d) <= 255',
        text: '192.168.1.1\n256.1.1.1\n10.0.0.255\n1.2.3',
        mode: 'lines',
    },
    {
        name: 'A contradiction caught before matching',
        pattern: 'a{n}b{m}a{p}',
        where: 'p == n + m and p < n',
        text: 'abaa\naabbbaaaaa',
        mode: 'lines',
    },
];

const ui = {
    pattern: document.querySelector('#pattern'),
    patternView: document.querySelector('#pattern-view'),
    where: document.querySelector('#where'),
    flags: [...document.querySelectorAll('[data-flag]')],
    text: document.querySelector('#text'),
    textView: document.querySelector('#text-view'),
    status: document.querySelector('#status'),
    tabs: [...document.querySelectorAll('[role="tab"]')],
    panel: document.querySelector('#panel'),
    preset: document.querySelector('#preset'),
    copyLink: document.querySelector('#copy-link'),
    version: document.querySelector('#version'),
};

const generation = { count: 8, maxLength: 24, seed: 1 };
let algex = null;
let mode = 'matches';
let compiled = null;
let compileFailure = null;
let compiledKey = null;
let updateTimer = 0;
let hashTimer = 0;

function escapeHtml(text) {
    return text.replace(/[&<>"]/g, (character) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[character]);
}

function element(tag, properties = {}, children = []) {
    const node = document.createElement(tag);
    for (const [name, value] of Object.entries(properties)) {
        if (name === 'class') {
            node.className = value;
        } else if (name === 'text') {
            node.textContent = value;
        } else if (name.startsWith('data-') || name.startsWith('aria-')) {
            node.setAttribute(name, value);
        } else {
            node[name] = value;
        }
    }
    node.append(...children);
    return node;
}

function richText(message) {
    return message.split('`').map((part, index) => (index % 2 === 1 ? element('code', { text: part }) : part));
}

function activeFlags() {
    return ui.flags.filter((button) => button.getAttribute('aria-pressed') === 'true').map((button) => button.dataset.flag).join('');
}

function setFlags(flags) {
    for (const button of ui.flags) {
        button.setAttribute('aria-pressed', String(flags.includes(button.dataset.flag)));
    }
}

function findClosing(source, from, opening, closing) {
    let depth = 0;
    for (let index = from; index < source.length; ++index) {
        if (source[index] === '\\') {
            ++index;
        } else if (source[index] === opening) {
            ++depth;
        } else if (source[index] === closing && --depth === 0) {
            return index;
        }
    }
    return source.length - 1;
}

function patternTokens(source, variables) {
    const tokens = [];
    const push = (text, kind) => tokens.push({ text, kind });
    let index = 0;
    while (index < source.length) {
        const rest = source.slice(index);
        let found;
        if (rest.startsWith('(?{')) {
            const end = findClosing(source, index + 2, '{', '}');
            const close = source[end + 1] === ')' ? end + 1 : end;
            push(source.slice(index, close + 1), 'algebra');
            index = close + 1;
        } else if (rest.startsWith('\\k{')) {
            const end = findClosing(source, index + 2, '{', '}');
            push(source.slice(index, end + 1), 'algebra');
            index = end + 1;
        } else if ((found = /^\\(?:[pP]\{[^}]*\}|[ux]\{[0-9A-Fa-f]*\}|u[0-9A-Fa-f]{4}|x[0-9A-Fa-f]{2}|[pP][A-Za-z]|.)/su.exec(rest))) {
            push(found[0], 'escape');
            index += found[0].length;
        } else if (rest[0] === '[') {
            let end = index + 1;
            if (source[end] === '^') {
                ++end;
            }
            if (source[end] === ']') {
                ++end;
            }
            while (end < source.length && source[end] !== ']') {
                end += source[end] === '\\' ? 2 : 1;
            }
            push(source.slice(index, end + 1), 'class');
            index = end + 1;
        } else if ((found = /^\{([^{}]*)\}/.exec(rest))) {
            push(found[0], /^\s*\d*\s*(,\s*\d*\s*)?$/.test(found[1]) ? 'structure' : 'algebra');
            index += found[0].length;
        } else if ((found = /^\(\?P?<([A-Za-z_]\w*)(\[\])?(:\w+)?>/.exec(rest))) {
            const opening = found[0].indexOf(found[1]);
            push(found[0].slice(0, opening), 'structure');
            push(found[1] + (found[2] ?? ''), variables.has(found[1]) ? 'algebra' : 'structure');
            push(found[0].slice(opening + found[1].length + (found[2] ?? '').length), 'structure');
            index += found[0].length;
        } else if ((found = /^(\(\?(?:[:=!>]|<[=!]|[imsxu-]+:?|R\)|&\w+\)|P>\w+\)|\d+\))|[()|*+?^$.])/.exec(rest))) {
            push(found[0], 'structure');
            index += found[0].length;
        } else {
            push(rest[0], 'literal');
            index += 1;
        }
    }
    return tokens;
}

function renderPatternView() {
    const variables = new Set(compiled?.variables ?? []);
    ui.patternView.innerHTML =
        patternTokens(ui.pattern.value, variables)
            .map(({ text, kind }) => (kind === 'literal' ? escapeHtml(text) : `<span class="token-${kind}">${escapeHtml(text)}</span>`))
            .join('') + '\n';
}

function fitHeight(textarea) {
    textarea.style.height = 'auto';
    textarea.style.height = `${textarea.scrollHeight}px`;
}

function syncScroll() {
    ui.textView.scrollTop = ui.text.scrollTop;
    ui.textView.scrollLeft = ui.text.scrollLeft;
}

function compileIfNeeded() {
    const key = JSON.stringify([ui.pattern.value, ui.where.value, activeFlags()]);
    if (key === compiledKey) {
        return;
    }
    compiledKey = key;
    compiled?.dispose();
    compiled = null;
    compileFailure = null;
    const flags = activeFlags();
    try {
        compiled = algex.compile(ui.pattern.value, {
            where: ui.where.value,
            ignoreCase: flags.includes('i'),
            multiline: flags.includes('m'),
            dotAll: flags.includes('s'),
            extended: flags.includes('x'),
            unicode: flags.includes('u'),
        });
    } catch (error) {
        compileFailure = error;
    }
}

function variableNames(names) {
    return names.flatMap((name, index) => [index === 0 ? '' : index === names.length - 1 ? ' and ' : ', ', element('var', { text: name })]);
}

function renderStatus() {
    ui.status.replaceChildren();
    if (compileFailure) {
        const message = compileFailure instanceof AlgexCompileError ? compileFailure.message : `The pattern could not be compiled: ${compileFailure.message}`;
        ui.status.append(element('pre', { text: message }));
        return;
    }
    const facts =
        compiled.variables.length > 0
            ? [compiled.variables.length === 1 ? 'Measures the variable ' : 'Measures the variables ', ...variableNames(compiled.variables), '.']
            : ['A classic regular expression, with no variables.'];
    if (compiled.groupCount > 0) {
        facts.push(compiled.groupCount === 1 ? ' One capturing group.' : ` ${compiled.groupCount} capturing groups.`);
    }
    ui.status.append(element('p', {}, facts));
    for (const diagnostic of compiled.diagnostics) {
        ui.status.append(
            element('p', { class: `diagnostic ${diagnostic.severity}` }, [
                element('strong', { text: diagnostic.severity === 'warning' ? 'Warning' : 'Note' }),
                ...richText(diagnostic.message),
            ]),
        );
    }
}

function formatValue(value) {
    if (Array.isArray(value)) {
        return `[${value.map(formatValue).join(', ')}]`;
    }
    return typeof value === 'string' ? JSON.stringify(value) : String(value);
}

function valuesList(match) {
    const entries = [];
    for (const [name, value] of Object.entries(match.variables)) {
        entries.push(element('div', {}, [element('dt', {}, [element('var', { text: name })]), element('dd', {}, [element('code', { text: formatValue(value) })])]));
    }
    for (let index = 1; index <= compiled.groupCount; ++index) {
        if (compiled.groupNames[index] in match.variables) {
            continue;
        }
        const name = compiled.groupNames[index] || `group ${index}`;
        const value = match[index];
        entries.push(
            element('div', {}, [
                element('dt', { text: name }),
                element('dd', {}, [value === undefined ? element('span', { class: 'unset', text: 'unset' }) : element('code', { text: JSON.stringify(value) })]),
            ]),
        );
    }
    return entries.length > 0 ? element('dl', { class: 'values' }, entries) : null;
}

function budgetMessage() {
    return element('p', {
        class: 'panel-summary problem',
        text: `Stopped after ${backtrackingBudget.toLocaleString('en')} backtracking steps. Simplify the pattern or shorten the text.`,
    });
}

function renderMatches(text) {
    let matches;
    try {
        matches = compiled.findAll(text, { maxBacktracks: backtrackingBudget });
    } catch (error) {
        if (!(error instanceof AlgexBudgetError)) {
            throw error;
        }
        ui.textView.textContent = `${text}\n`;
        ui.panel.replaceChildren(budgetMessage());
        return;
    }
    let html = '';
    let cursor = 0;
    matches.slice(0, highlightedMatchLimit).forEach((match, index) => {
        const marker = index % 2 === 0 ? 'a' : 'b';
        html += escapeHtml(text.slice(cursor, match.index));
        html +=
            match.index === match.end
                ? `<mark class="empty ${marker}" data-match="${index}"></mark>`
                : `<mark class="${marker}" data-match="${index}">${escapeHtml(text.slice(match.index, match.end))}</mark>`;
        cursor = match.end;
    });
    ui.textView.innerHTML = `${html}${escapeHtml(text.slice(cursor))}\n`;

    const summary =
        matches.length === 0
            ? 'No match in the text.'
            : `${matches.length === 1 ? 'One match' : `${matches.length.toLocaleString('en')} matches`}${matches.length > listedMatchLimit ? `, the first ${listedMatchLimit} listed` : ''}.`;
    const list = element(
        'ol',
        { class: 'match-list' },
        matches.slice(0, listedMatchLimit).map((match, index) =>
            element('li', { class: index % 2 === 0 ? 'a' : 'b', 'data-match': index }, [
                element('div', { class: 'match-head' }, [
                    element('span', { class: 'match-number', text: String(index + 1) }),
                    element('span', { class: 'match-span', text: `${match.index}–${match.end}` }),
                    match[0] === '' ? element('span', { class: 'empty-text', text: 'empty match' }) : element('code', { class: 'matched-text', text: match[0] }),
                ]),
                valuesList(match) ?? '',
            ]),
        ),
    );
    ui.panel.replaceChildren(element('p', { class: 'panel-summary', text: summary }), list);
}

function renderLines(text) {
    const lines = text.split('\n');
    if (lines.length > 1 && lines.at(-1) === '') {
        lines.pop();
    }
    const checked = lines.slice(0, checkedLineLimit);
    const verdicts = [];
    try {
        checked.forEach((line, index) => {
            const match = compiled.matchWhole(line, { maxBacktracks: backtrackingBudget });
            const explanation = match === null && index < explainedLineLimit ? compiled.explain(line, { maxBacktracks: backtrackingBudget }) : null;
            verdicts.push({ line, match, explanation });
        });
    } catch (error) {
        if (!(error instanceof AlgexBudgetError)) {
            throw error;
        }
        ui.textView.textContent = `${text}\n`;
        ui.panel.replaceChildren(budgetMessage());
        return;
    }
    ui.textView.innerHTML = `${text
        .split('\n')
        .map((line, index) => (index < verdicts.length ? `<span class="line ${verdicts[index].match ? 'accepted' : 'rejected'}">${escapeHtml(line)}</span>` : escapeHtml(line)))
        .join('\n')}\n`;

    const accepted = verdicts.filter((verdict) => verdict.match).length;
    const summary =
        verdicts.length === 0
            ? 'Type one candidate per line to test it as a whole.'
            : `${accepted} of ${verdicts.length} ${verdicts.length === 1 ? 'line matches' : 'lines match'} as a whole${lines.length > checkedLineLimit ? ` (first ${checkedLineLimit} lines checked)` : ''}.`;
    const list = element(
        'ol',
        { class: 'line-list' },
        verdicts.map(({ line, match, explanation }) => {
            const body = [line === '' ? element('span', { class: 'empty-text', text: 'empty line' }) : element('code', { class: 'matched-text', text: line })];
            if (match) {
                const values = valuesList(match);
                if (values) {
                    body.push(values);
                }
            } else if (explanation) {
                body.push(element('p', { class: 'line-reason' }, richText(explanation.details[0]?.reason ?? explanation.summary)));
                body.push(element('details', {}, [element('summary', { text: 'Show the full explanation' }), element('pre', { text: explanation.report })]));
            }
            return element('li', {}, [
                element('span', { class: `verdict ${match ? 'accepted' : 'rejected'}`, text: match ? '✓' : '✗', 'aria-label': match ? 'matches' : 'does not match' }),
                element('div', {}, body),
            ]);
        }),
    );
    ui.panel.replaceChildren(element('p', { class: 'panel-summary', text: summary }), list);
}

function exampleColumn(title, explanation, texts) {
    const items = texts.length === 0
        ? [element('li', { class: 'empty-text', text: 'None found within the length limit.' })]
        : texts.map((text) =>
            element('li', {}, [
                element('button', { type: 'button', title: 'Add to the text and check it line by line', 'data-example': text, text: text === '' ? '(empty text)' : text }),
            ]),
        );
    return element('div', {}, [element('h2', { text: title }), element('p', { text: explanation }), element('ol', { class: 'example-list' }, items)]);
}

function numberInput(label, key, minimum, maximum) {
    const input = element('input', { type: 'number', min: minimum, max: maximum, value: generation[key] });
    input.addEventListener('change', () => {
        generation[key] = Math.min(maximum, Math.max(minimum, Math.trunc(Number(input.value) || minimum)));
        scheduleUpdate(0);
    });
    return element('label', {}, [label, input]);
}

function renderExamples(text) {
    ui.textView.textContent = `${text}\n`;
    const options = { count: generation.count, maxLength: generation.maxLength, seed: generation.seed };
    const again = element('button', { type: 'button', text: 'Generate again' });
    again.addEventListener('click', () => {
        generation.seed += 1;
        scheduleUpdate(0);
    });
    ui.panel.replaceChildren(
        element('div', { class: 'examples-controls' }, [numberInput('Count', 'count', 1, 50), numberInput('Max length', 'maxLength', 1, 200), numberInput('Seed', 'seed', 0, 1e9), again]),
        element('div', { class: 'examples-columns' }, [
            exampleColumn('Matching texts', 'Each one matches as a whole and satisfies every condition.', compiled.examples(options)),
            exampleColumn('Counter-examples', 'The right shape, but a condition fails.', compiled.counterExamples(options)),
        ]),
    );
}

function renderProgram(text) {
    ui.textView.textContent = `${text}\n`;
    ui.panel.replaceChildren(
        element('p', { class: 'program-facts panel-summary', text: 'The compiled program run by the matching engine, one instruction per line.' }),
        element('pre', { class: 'program', text: compiled.disassemble() }),
    );
}

function update() {
    if (!algex) {
        return;
    }
    compileIfNeeded();
    renderPatternView();
    renderStatus();
    const text = ui.text.value;
    if (!compiled) {
        ui.textView.textContent = `${text}\n`;
        ui.panel.replaceChildren(element('p', { class: 'panel-summary problem', text: 'Fix the pattern to see the results.' }));
    } else if (mode === 'matches') {
        renderMatches(text);
    } else if (mode === 'lines') {
        renderLines(text);
    } else if (mode === 'examples') {
        renderExamples(text);
    } else {
        renderProgram(text);
    }
    syncScroll();
    scheduleHashUpdate();
}

function scheduleUpdate(delay = 90) {
    clearTimeout(updateTimer);
    updateTimer = setTimeout(update, delay);
}

function scheduleHashUpdate() {
    clearTimeout(hashTimer);
    hashTimer = setTimeout(() => {
        const state = new URLSearchParams({ p: ui.pattern.value, w: ui.where.value, f: activeFlags(), m: mode, t: ui.text.value });
        history.replaceState(null, '', `#${state}`);
    }, 400);
}

function setMode(nextMode) {
    mode = nextMode;
    for (const tab of ui.tabs) {
        const selected = tab.dataset.mode === mode;
        tab.setAttribute('aria-selected', String(selected));
        tab.tabIndex = selected ? 0 : -1;
        if (selected) {
            ui.panel.setAttribute('aria-labelledby', tab.id);
        }
    }
}

function loadState({ pattern = '', where = '', flags = defaultFlags, mode: nextMode = 'matches', text = '' }) {
    ui.pattern.value = pattern;
    ui.where.value = where;
    ui.text.value = text;
    setFlags(flags);
    setMode(ui.tabs.some((tab) => tab.dataset.mode === nextMode) ? nextMode : 'matches');
    fitHeight(ui.pattern);
    fitHeight(ui.where);
    renderPatternView();
}

function stateFromHash() {
    if (location.hash.length <= 1) {
        return null;
    }
    const state = new URLSearchParams(location.hash.slice(1));
    return { pattern: state.get('p') ?? '', where: state.get('w') ?? '', flags: state.get('f') ?? defaultFlags, mode: state.get('m') ?? 'matches', text: state.get('t') ?? '' };
}

function highlightMatch(index, active) {
    for (const node of document.querySelectorAll(`[data-match="${index}"]`)) {
        node.classList.toggle('active', active);
    }
}

function wireEvents() {
    for (const field of [ui.pattern, ui.where]) {
        field.addEventListener('input', () => {
            ui.preset.value = '';
            fitHeight(field);
            renderPatternView();
            scheduleUpdate();
        });
    }
    ui.text.addEventListener('input', () => scheduleUpdate());
    ui.text.addEventListener('scroll', syncScroll);
    new ResizeObserver(syncScroll).observe(ui.text);
    for (const button of ui.flags) {
        button.addEventListener('click', () => {
            button.setAttribute('aria-pressed', String(button.getAttribute('aria-pressed') !== 'true'));
            scheduleUpdate(0);
        });
    }
    for (const tab of ui.tabs) {
        tab.addEventListener('click', () => {
            setMode(tab.dataset.mode);
            scheduleUpdate(0);
        });
        tab.addEventListener('keydown', (event) => {
            const step = { ArrowRight: 1, ArrowLeft: -1 }[event.key];
            if (step) {
                const next = ui.tabs[(ui.tabs.indexOf(tab) + step + ui.tabs.length) % ui.tabs.length];
                next.focus();
                next.click();
            }
        });
    }
    ui.preset.addEventListener('change', () => {
        const preset = presets[Number(ui.preset.value)];
        loadState({ pattern: preset.pattern, where: preset.where ?? '', flags: preset.flags ?? defaultFlags, mode: preset.mode, text: preset.text });
        scheduleUpdate(0);
    });
    ui.copyLink.addEventListener('click', async () => {
        clearTimeout(hashTimer);
        history.replaceState(null, '', `#${new URLSearchParams({ p: ui.pattern.value, w: ui.where.value, f: activeFlags(), m: mode, t: ui.text.value })}`);
        try {
            await navigator.clipboard.writeText(location.href);
            ui.copyLink.textContent = 'Link copied';
        } catch {
            ui.copyLink.textContent = 'Copy the address bar';
        }
        setTimeout(() => (ui.copyLink.textContent = 'Copy link'), 1600);
    });
    ui.panel.addEventListener('mouseover', (event) => {
        const item = event.target.closest('li[data-match]');
        if (item) {
            highlightMatch(item.dataset.match, true);
        }
    });
    ui.panel.addEventListener('mouseout', (event) => {
        const item = event.target.closest('li[data-match]');
        if (item) {
            highlightMatch(item.dataset.match, false);
        }
    });
    ui.panel.addEventListener('click', (event) => {
        const button = event.target.closest('button[data-example]');
        if (!button) {
            return;
        }
        const separator = ui.text.value === '' || ui.text.value.endsWith('\n') ? '' : '\n';
        ui.text.value += separator + button.dataset.example;
        setMode('lines');
        scheduleUpdate(0);
    });
}

ui.preset.append(element('option', { value: '', text: 'Choose an example', disabled: true }));
presets.forEach((preset, index) => ui.preset.append(element('option', { value: String(index), text: preset.name })));
const sharedState = stateFromHash();
const initialPreset = presets[0];
loadState(sharedState ?? { pattern: initialPreset.pattern, where: initialPreset.where ?? '', mode: initialPreset.mode, text: initialPreset.text });
ui.preset.value = sharedState ? '' : '0';
wireEvents();

try {
    algex = await loadAlgex();
    ui.version.textContent = `v${algex.version}`;
    update();
} catch (error) {
    ui.status.replaceChildren(
        element('pre', {
            text: `The engine could not be loaded: ${error.message}\nServe this folder over HTTP, for example with: python3 -m http.server`,
        }),
    );
}
