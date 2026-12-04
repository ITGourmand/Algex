const encoder = new TextEncoder();
const decoder = new TextDecoder();
const constructionToken = Symbol('Algex.Pattern');

export class AlgexError extends Error {
    constructor(message) {
        super(message);
        this.name = 'AlgexError';
    }
}

export class AlgexCompileError extends AlgexError {
    constructor(error) {
        super(error.description);
        this.name = 'AlgexCompileError';
        this.reason = error.message;
        this.source = error.source;
        this.position = error.position;
    }
}

export class AlgexBudgetError extends AlgexError {
    constructor(message) {
        super(message);
        this.name = 'AlgexBudgetError';
    }
}

function errorFrom(error) {
    if (error.kind === 'compile') {
        return new AlgexCompileError(error);
    }
    if (error.kind === 'budget') {
        return new AlgexBudgetError(error.message);
    }
    return new AlgexError(error.message);
}

function valueFrom(raw) {
    if (Array.isArray(raw)) {
        return raw.map(valueFrom);
    }
    return raw !== null && typeof raw === 'object' ? BigInt(raw.bigint) : raw;
}

function variablesFrom(raw) {
    const variables = Object.create(null);
    for (const [name, value] of Object.entries(raw)) {
        variables[name] = valueFrom(value);
    }
    return variables;
}

function matchFrom(text, raw, groupNames) {
    const indices = raw.groups.map((span) => span ?? undefined);
    const values = indices.map((span) => (span === undefined ? undefined : text.slice(span[0], span[1])));
    const groups = Object.create(null);
    groupNames.forEach((name, index) => {
        if (name !== '') {
            groups[name] = values[index];
        }
    });
    return Object.assign(values, {
        index: indices[0][0],
        end: indices[0][1],
        input: text,
        indices,
        groups,
        variables: variablesFrom(raw.variables),
    });
}

function naturalOption(value, name) {
    const number = Number(value);
    if (!Number.isFinite(number) || number < 0) {
        throw new RangeError(`${name} must be a natural number`);
    }
    return Math.trunc(number);
}

class WasmBridge {
    constructor(core) {
        this.core = core;
        this.releases = new FinalizationRegistry((handle) => core.call('algex_release', handle));
    }

    request(name, ...args) {
        const pointer = this.core.call(name, ...args);
        const heap = this.core.memory();
        const response = JSON.parse(decoder.decode(heap.subarray(pointer, heap.indexOf(0, pointer))));
        if (!response.ok) {
            throw errorFrom(response.error);
        }
        return response;
    }

    withTexts(texts, use) {
        const encoded = [];
        try {
            for (const text of texts) {
                if (typeof text !== 'string') {
                    throw new TypeError(`expected a string, got ${typeof text}`);
                }
                const capacity = text.length * 3 + 1;
                const pointer = this.core.call('malloc', capacity);
                if (pointer === 0) {
                    throw new AlgexError('out of WebAssembly memory');
                }
                encoded.push({ pointer, size: 0, ascii: 0 });
                const { written } = encoder.encodeInto(text, this.core.memory().subarray(pointer, pointer + capacity));
                Object.assign(encoded.at(-1), { size: written, ascii: written === text.length ? 1 : 0 });
            }
            return use(...encoded);
        } finally {
            for (const { pointer } of encoded) {
                this.core.call('free', pointer);
            }
        }
    }
}

export class Pattern {
    #bridge;
    #handle;

    constructor(token, bridge, response, source, options) {
        if (token !== constructionToken) {
            throw new TypeError('use compile() to create a Pattern');
        }
        this.#bridge = bridge;
        this.#handle = response.handle;
        this.source = source;
        this.where = options.where;
        this.flags = Object.freeze({ ignoreCase: options.ignoreCase, multiline: options.multiline, dotAll: options.dotAll, extended: options.extended, unicode: options.unicode });
        this.variables = Object.freeze(response.variables);
        this.groupNames = Object.freeze(response.groupNames);
        this.groupCount = response.groupNames.length - 1;
        this.diagnostics = Object.freeze(response.diagnostics.map((diagnostic) => Object.freeze(diagnostic)));
        bridge.releases.register(this, this.#handle, this);
    }

    #live() {
        if (this.#handle === 0) {
            throw new AlgexError('this pattern has been disposed');
        }
        return this.#handle;
    }

    #onText(text, name, argumentsFor) {
        const handle = this.#live();
        return this.#bridge.withTexts([text], (encoded) => this.#bridge.request(name, handle, encoded.pointer, encoded.size, ...argumentsFor(encoded)));
    }

    test(text, { maxBacktracks = 0 } = {}) {
        return this.#onText(text, 'algex_test', () => [0, naturalOption(maxBacktracks, 'maxBacktracks')]).value;
    }

    testWhole(text, { maxBacktracks = 0 } = {}) {
        return this.#onText(text, 'algex_test', () => [1, naturalOption(maxBacktracks, 'maxBacktracks')]).value;
    }

    matchWhole(text, { maxBacktracks = 0 } = {}) {
        const { match } = this.#onText(text, 'algex_match_whole', (encoded) => [encoded.ascii, naturalOption(maxBacktracks, 'maxBacktracks')]);
        return match === null ? null : matchFrom(text, match, this.groupNames);
    }

    search(text, { from = 0, maxBacktracks = 0 } = {}) {
        const { match } = this.#onText(text, 'algex_search', (encoded) => [encoded.ascii, naturalOption(from, 'from'), naturalOption(maxBacktracks, 'maxBacktracks')]);
        return match === null ? null : matchFrom(text, match, this.groupNames);
    }

    findAll(text, { maxBacktracks = 0 } = {}) {
        const { matches } = this.#onText(text, 'algex_find_all', (encoded) => [encoded.ascii, naturalOption(maxBacktracks, 'maxBacktracks')]);
        return matches.map((match) => matchFrom(text, match, this.groupNames));
    }

    *matchAll(text, options) {
        yield* this.findAll(text, options);
    }

    explain(text, { maxBacktracks = 0 } = {}) {
        const { explanation } = this.#onText(text, 'algex_explain', (encoded) => [encoded.ascii, naturalOption(maxBacktracks, 'maxBacktracks')]);
        return {
            matched: explanation.matched,
            summary: explanation.summary,
            report: explanation.text,
            blockedAt: explanation.blockedAt,
            details: explanation.details,
            match: explanation.match === null ? null : matchFrom(text, explanation.match, this.groupNames),
        };
    }

    examples({ count = 10, maxLength = 24, seed = 1 } = {}) {
        return this.#generate(count, maxLength, seed, 0);
    }

    counterExamples({ count = 10, maxLength = 24, seed = 1 } = {}) {
        return this.#generate(count, maxLength, seed, 1);
    }

    #generate(count, maxLength, seed, counterExamples) {
        const handle = this.#live();
        return this.#bridge.request('algex_generate', handle, naturalOption(count, 'count'), naturalOption(maxLength, 'maxLength'), naturalOption(seed, 'seed'), counterExamples).texts;
    }

    disassemble() {
        return this.#bridge.request('algex_disassemble', this.#live()).text;
    }

    dispose() {
        if (this.#handle !== 0) {
            this.#bridge.releases.unregister(this);
            this.#bridge.core.call('algex_release', this.#handle);
            this.#handle = 0;
        }
    }
}

if (typeof Symbol.dispose === 'symbol') {
    Pattern.prototype[Symbol.dispose] = Pattern.prototype.dispose;
}

export function bindAlgex(core) {
    const bridge = new WasmBridge(core);
    const { version } = bridge.request('algex_version');
    return Object.freeze({
        version,
        compile(source, { where = '', ignoreCase = false, multiline = false, dotAll = false, extended = false, unicode = true } = {}) {
            const flags = (ignoreCase ? 1 : 0) | (multiline ? 2 : 0) | (dotAll ? 4 : 0) | (extended ? 8 : 0) | (unicode ? 16 : 0);
            const response = bridge.withTexts([source, where], (pattern, condition) =>
                bridge.request('algex_compile', pattern.pointer, pattern.size, condition.pointer, condition.size, flags),
            );
            return new Pattern(constructionToken, bridge, response, source, { where, ignoreCase, multiline, dotAll, extended, unicode });
        },
    });
}
