/** The value of a variable: a number (a `bigint` beyond 2⁵³), a text, or a list of either. */
export type AlgexValue = number | bigint | string | Array<number | bigint> | string[];

/**
 * A successful match, shaped like the result of `RegExp.prototype.exec`: `match[0]` is the whole match, `match[1]`… the
 * capturing groups (`undefined` when a group did not participate). Positions are UTF-16 indices.
 */
export interface AlgexMatch extends Array<string | undefined> {
    /** Where the match starts. */
    index: number;
    /** Where the match ends (exclusive). */
    end: number;
    /** The text that was searched. */
    input: string;
    /** `[start, end]` of the whole match and of each group, `undefined` for a group that did not participate. */
    indices: Array<[number, number] | undefined>;
    /** The named groups. */
    groups: Record<string, string | undefined>;
    /** The value of each variable the match measured, typed by the pattern. */
    variables: Record<string, AlgexValue>;
}

/** A finding of the static analysis of the conditions. */
export interface AlgexDiagnostic {
    /** `warning`: the pattern can never match or a condition is checked too late; `note`: a condition is redundant. */
    readonly severity: 'warning' | 'note';
    /** Whether `position` refers to the pattern or to the `where` condition. */
    readonly source: 'pattern' | 'condition';
    /** Where the finding is, as a UTF-16 index. */
    readonly position: number;
    /** The finding, in one sentence. */
    readonly message: string;
    /** The finding with the source line and a caret under its position. */
    readonly description: string;
}

/** One reason why the pattern stopped, with the variables known at that point. */
export interface AlgexExplanationDetail {
    /** Why the pattern stopped at this point. */
    reason: string;
    /** The variables known at that point, one `name = value` line each. */
    variables: string[];
}

/** Why a text matches the pattern as a whole, or where and why it does not. */
export interface AlgexExplanation {
    /** Whether the whole text matches. */
    matched: boolean;
    /** A one-line verdict. */
    summary: string;
    /** The full report, as printed by `algex --explain`. */
    report: string;
    /** The furthest position the pattern reached before failing. */
    blockedAt: number;
    /** The reasons why the pattern stopped. */
    details: AlgexExplanationDetail[];
    /** The match when the whole text matches, otherwise `null`. */
    match: AlgexMatch | null;
}

/** The flags of a pattern. */
export interface PatternFlags {
    /** Letters match regardless of case (flag `i`). */
    readonly ignoreCase: boolean;
    /** `^` and `$` also match at line boundaries (flag `m`). */
    readonly multiline: boolean;
    /** `.` also matches a newline (flag `s`). */
    readonly dotAll: boolean;
    /** Whitespace and `#` comments in the pattern are ignored (flag `x`). */
    readonly extended: boolean;
    /** The text is read as characters: `.`, classes and counts take whole characters, `len` counts them (flag `u`, on by default; off, they take UTF-8 bytes). */
    readonly unicode: boolean;
}

/** Options of `compile`: the flags (all off by default except `unicode`) and the global condition. */
export interface CompileOptions extends Partial<PatternFlags> {
    /** A condition on the variables that every match must satisfy, such as `c == a + b`. */
    where?: string;
}

/** Options of the matching methods. */
export interface MatchOptions {
    /** Stop with an `AlgexBudgetError` after this many backtracks; 0 (the default) sets no limit. */
    maxBacktracks?: number;
}

/** Options of `search`. */
export interface SearchOptions extends MatchOptions {
    /** Where to start searching, as a UTF-16 index (0 by default). */
    from?: number;
}

/** Options of `examples` and `counterExamples`. */
export interface GenerationOptions {
    /** How many texts to generate (10 by default). */
    count?: number;
    /** The longest text to generate (24 by default). */
    maxLength?: number;
    /** The seed of the generator: the same seed gives the same texts (1 by default). */
    seed?: number;
}

/**
 * A compiled Algex pattern: a regular expression whose counts, captures and conditions are algebraic. Created by
 * `Algex.compile`; its WebAssembly memory is released by `dispose`, or by the garbage collector.
 */
export declare class Pattern {
    private constructor();
    /** The pattern as given to `compile`. */
    readonly source: string;
    /** The global condition as given to `compile`, empty when there is none. */
    readonly where: string;
    /** The flags given to `compile`. */
    readonly flags: PatternFlags;
    /** The names of the algebraic variables of the pattern and its conditions. */
    readonly variables: readonly string[];
    /** The name of each group by number: index 0 is the whole match, and an unnamed group has an empty name. */
    readonly groupNames: readonly string[];
    /** The number of capturing groups. */
    readonly groupCount: number;
    /** The findings of the static analysis: conditions that can never hold, are redundant or are checked too late. */
    readonly diagnostics: readonly AlgexDiagnostic[];
    /** Tell whether the text contains a match. */
    test(text: string, options?: MatchOptions): boolean;
    /** Tell whether the whole text matches. */
    testWhole(text: string, options?: MatchOptions): boolean;
    /** Match the whole text, or return `null`. */
    matchWhole(text: string, options?: MatchOptions): AlgexMatch | null;
    /** Return the leftmost match starting at or after `options.from`, or `null`. */
    search(text: string, options?: SearchOptions): AlgexMatch | null;
    /** Return the successive non-overlapping matches. */
    findAll(text: string, options?: MatchOptions): AlgexMatch[];
    /** Iterate over the successive non-overlapping matches. */
    matchAll(text: string, options?: MatchOptions): IterableIterator<AlgexMatch>;
    /** Explain why the whole text matches, or where and why it fails. */
    explain(text: string, options?: MatchOptions): AlgexExplanation;
    /** Generate texts that match the pattern and satisfy its conditions. */
    examples(options?: GenerationOptions): string[];
    /** Generate texts that have the right shape but violate a condition. */
    counterExamples(options?: GenerationOptions): string[];
    /** Return the compiled program, one instruction per line. */
    disassemble(): string;
    /** Release the WebAssembly memory of the pattern now; any later use throws. */
    dispose(): void;
}

/** The Algex engine, as returned by `loadAlgex`. */
export interface Algex {
    /** The version of the engine. */
    readonly version: string;
    /**
     * Compile an Algex pattern and its options.
     * @throws {AlgexCompileError} if the pattern or the `where` condition is invalid.
     */
    compile(source: string, options?: CompileOptions): Pattern;
}

/** A WebAssembly instance of the engine, for `bindAlgex`. */
export interface AlgexCore {
    /** Call an exported function of the engine. */
    call(name: string, ...args: number[]): number;
    /** The current memory of the instance. */
    memory(): Uint8Array;
}

/** The base class of the errors thrown by Algex. */
export declare class AlgexError extends Error {}

/** A pattern or a condition that does not compile; `message` shows the line with a caret under the error. */
export declare class AlgexCompileError extends AlgexError {
    /** What is wrong, without the position. */
    readonly reason: string;
    /** Whether `position` refers to the pattern or to the `where` condition. */
    readonly source: 'pattern' | 'condition';
    /** Where the error is, as a UTF-16 index. */
    readonly position: number;
}

/** A matching method went beyond its `maxBacktracks`. */
export declare class AlgexBudgetError extends AlgexError {}

/** Build the API on a WebAssembly instance of the engine loaded by other means than `loadAlgex`. */
export declare function bindAlgex(core: AlgexCore): Algex;

/**
 * Load the engine (its WebAssembly is embedded in the module) and return its API.
 * @param moduleOptions options passed to the Emscripten module factory.
 */
export declare function loadAlgex(moduleOptions?: Record<string, unknown>): Promise<Algex>;
