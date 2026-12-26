// Algex for JavaScript: the classes of the C++ library, under the same names (docs/guide.md, section 6).

import createLibrary from './_algex.mjs';

export class TooManyReadings extends Error {
    name = 'TooManyReadings';
}

export class SolverLimitExceeded extends Error {
    name = 'SolverLimitExceeded';
}

export class WordsOutOfReach extends Error {
    name = 'WordsOutOfReach';
}

const library = await createLibrary({ TooManyReadings, SolverLimitExceeded, WordsOutOfReach });

export function libraryVersion() {
    return library.libraryVersion();
}

// The library gives an Error in the place of the answer that it does not have (Bindings.cpp).
function answerOf(answerOrError) {
    if (answerOrError instanceof Error) {
        throw answerOrError;
    }
    return answerOrError;
}

// ─── Texts ───────────────────────────────────────────────────────────────────

const encoder = new TextEncoder();
const byteThatNoUtf8Holds = 0xFF;
const halfOfASurrogatePair = /\p{Surrogate}/u;

function expectAString(text) {
    if (typeof text !== 'string') {
        throw new TypeError(`Algex: a string is expected here, not ${String(text)}`);
    }
}

function joinedBy(byte, pieces) {
    const bytes = new Uint8Array(pieces.reduce((length, piece) => length + piece.length, pieces.length - 1)).fill(byte);
    let position = 0;
    for (const piece of pieces) {
        bytes.set(piece, position);
        position += piece.length + 1;
    }
    return bytes;
}

// A string may hold halves of surrogate pairs, which have no form in UTF-8. The library is given a byte that it refuses
// in the place of each one, as it refuses any text that is not UTF-8.
function utf8Of(text) {
    expectAString(text);
    const soundPieces = text.split(halfOfASurrogatePair);
    return joinedBy(byteThatNoUtf8Holds, soundPieces.map((piece) => encoder.encode(piece)));
}

function utf8OfTheWord(word) {
    return word instanceof Uint8Array ? word : utf8Of(word);
}

let roomForAWord = library.viewOfTheRoom();

// How many bytes the word takes in the room, where it is written, or -1 when it has to be given as an array.
function byteCountInTheRoom(word) {
    if (roomForAWord.length === 0) {
        // The memory of the library has grown: it is elsewhere.
        roomForAWord = library.viewOfTheRoom();
    }
    if (word instanceof Uint8Array && word.length <= roomForAWord.length) {
        roomForAWord.set(word);
        return word.length;
    }
    const mostBytesOfOneUnit = 3;
    const fits = typeof word === 'string' && word.length * mostBytesOfOneUnit <= roomForAWord.length && !halfOfASurrogatePair.test(word);
    return fits ? encoder.encodeInto(word, roomForAWord).written : -1;
}

// ─── Rules ───────────────────────────────────────────────────────────────────

const written = Symbol('written');

class RuleOrRules {
    constructor(writtenRule) {
        this[written] = writtenRule;
    }

    name() { return this[written].name(); }
    expression() { return this[written].expression(); }
    condition() { return this[written].condition(); }

    setName(name) { this[written].setName(utf8Of(name)); }
    setExpression(expression) { this[written].setExpression(utf8Of(expression)); }
    setCondition(condition) { this[written].setCondition(utf8Of(condition)); }
}

function writtenIn(rule) {
    if (!(rule instanceof RuleOrRules)) {
        throw new TypeError(`Algex: a Rule or a Rules is expected here, not ${String(rule)}`);
    }
    return rule[written];
}

export class Rule extends RuleOrRules {
    constructor(name, expression, condition = '') {
        super(name instanceof Rule ? name[written].copy() : library.newRule(utf8Of(name), utf8Of(expression), utf8Of(condition)));
    }
}

export class Rules extends RuleOrRules {
    constructor(first, ...others) {
        if (first instanceof Rules) {
            super(first[written].copy());
        } else {
            const start = first instanceof Rule ? first : new Rule(first, others.shift());
            super(library.newRules(start[written]));
        }
        this.add(...others);
    }

    add(...others) {
        for (const other of others.map(writtenIn)) {
            this[written].add(other);
        }
    }

    remove(...others) {
        if (others.length === 1 && typeof others[0] === 'string') {
            return this[written].removeByName(utf8Of(others[0]));
        }
        return others.map(writtenIn).reduce((removedCount, other) => removedCount + this[written].remove(other), 0);
    }
}

// ─── Diagnostics ─────────────────────────────────────────────────────────────

export const RulePart = Object.freeze({ Name: 'Name', Expression: 'Expression', Condition: 'Condition' });

export class Diagnostics extends Array {
    #written;
    #indexes;

    // What map, filter and slice make of diagnostics is an ordinary array.
    static get [Symbol.species]() { return Array; }

    constructor(writtenDiagnostics) {
        super(...writtenDiagnostics.everyOne());
        this.#written = writtenDiagnostics;
        this.#indexes = new Map(this.map((diagnostic, index) => [diagnostic, index]));
    }

    #indexOf(diagnostic) {
        if (!this.#indexes.has(diagnostic)) {
            throw new TypeError('Algex: this diagnostic is not one of these');
        }
        return this.#indexes.get(diagnostic);
    }

    empty() { return this.length === 0; }
    size() { return this.length; }
    placeOf(diagnostic) { return this.#written.placeOf(this.#indexOf(diagnostic)); }
    textOf(diagnostic) { return this.#written.textOf(this.#indexOf(diagnostic)); }
    describe() { return this.#written.describe(); }

    // console.log ends the line itself: console.log(`${diagnostics}`) shows what std::print("{}", diagnostics) shows in C++.
    toString() { return this.describe().slice(0, -1); }
}

// ─── Pattern ─────────────────────────────────────────────────────────────────

function wholeNumber(number) {
    if (!Number.isSafeInteger(number) || number < 0) {
        throw new RangeError(`Algex: a whole number is expected here, zero or more, not ${String(number)}`);
    }
    return number;
}

export class Pattern {
    #compilation;

    constructor(compilation) {
        this.#compilation = compilation;
    }

    static compile(rules, condition) {
        if (typeof rules === 'string') {
            return new Pattern(answerOf(library.compileExpression(utf8Of(rules), utf8Of(condition ?? ''))));
        }
        if (condition !== undefined) {
            throw new TypeError('Algex: a condition goes with an expression; a rule has its own');
        }
        return new Pattern(answerOf(library.compileRule(writtenIn(rules))));
    }

    #readyPattern() {
        if (!this.has_value()) {
            throw new Error(`Algex: this pattern was refused\n${this.error()}`);
        }
        return this.#compilation;
    }

    has_value() { return this.#compilation.has_value(); }
    error() { return new Diagnostics(this.#compilation.error()); }
    warnings() { return new Diagnostics(this.#readyPattern().warnings()); }

    accepts(word) {
        const pattern = this.#readyPattern();
        const byteCount = byteCountInTheRoom(word);
        return answerOf(byteCount >= 0 ? pattern.acceptsTheWordInTheRoom(byteCount) : pattern.accepts(utf8OfTheWord(word)));
    }

    explain(word) { return answerOf(this.#readyPattern().explain(utf8OfTheWord(word))); }
    generate(exampleCount, seed = 0) { return answerOf(this.#readyPattern().generate(wholeNumber(exampleCount), wholeNumber(seed))); }

    show() { return this.#readyPattern().show(); }
    _show() { return this.#readyPattern()._show(); }
}
