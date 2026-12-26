// Algex for JavaScript: the classes of the C++ library, under the same names (docs/guide.md, section 6).

export {};

/** The version of the Algex library inside this module. */
export function libraryVersion(): string;

declare abstract class RuleOrRules {
    name(): string;
    expression(): string;
    condition(): string;

    /** Does not rewrite the calls `<name>` in the expressions of the Rules that were given the rule. */
    setName(name: string): void;
    setExpression(expression: string): void;
    setCondition(condition: string): void;
}

/** One rule: a name, an expression and a condition. A Rules that is given it calls it by `<name>`. */
export class Rule extends RuleOrRules {
    constructor(name: string, expression: string, condition?: string);

    /** Another rule, which says the same. */
    constructor(other: Rule);
}

/**
 * A rule and the rules that its expression calls. They are referred to, not copied: a change made to one of them later
 * is seen at the next compilation.
 */
export class Rules extends RuleOrRules {
    constructor(name: string, expression: string, ...others: (Rule | Rules)[]);

    /** With a copy of this rule as its own. */
    constructor(start: Rule, ...others: (Rule | Rules)[]);

    /** Another Rules, which says the same and was given the same rules. */
    constructor(other: Rules);

    /** Refers to these rules too. */
    add(...others: (Rule | Rules)[]): void;

    /** Stops referring to these rules, and answers how many of them there were. */
    remove(...others: (Rule | Rules)[]): number;

    /** Stops referring to the rules that bear this name, and answers how many there were. */
    remove(name: string): number;
}

/** The three texts of a rule. */
export const RulePart: Readonly<{ Name: 'Name'; Expression: 'Expression'; Condition: 'Condition' }>;
export type RulePart = 'Name' | 'Expression' | 'Condition';

/** The characters `[begin, end)` of one text of one rule; the rules are numbered in the order they are compiled. */
export interface SourceSpan {
    begin: number;
    end: number;
    rule: number;
    part: RulePart;
}

/** Why a pattern is refused, or what looks like a mistake in it, and where. */
export interface Diagnostic {
    span: SourceSpan;
    message: string;
}

/** The reasons why a pattern is refused, or its warnings. As a string they are shown in the format of a compiler. */
export class Diagnostics extends Array<Diagnostic> {
    private constructor();

    empty(): boolean;
    size(): number;

    /** Where it is, in words: `expression of rule Lines, column 9`. */
    placeOf(diagnostic: Diagnostic): string;

    /** The text that it is about, in which its span counts. */
    textOf(diagnostic: Diagnostic): string;

    /** One diagnostic after the other, each one followed by the line it is about. */
    describe(): string;
}

/** Rules checked and ready to answer about words. */
export class Pattern {
    private constructor();

    /** One rule without a name. */
    static compile(expression: string, condition?: string): Pattern;
    static compile(rules: Rule | Rules): Pattern;

    /** Whether the pattern is ready. When it is refused, `error()` says why and any question about words throws an Error. */
    has_value(): boolean;

    /** Why the pattern is refused. Empty when it is ready. */
    error(): Diagnostics;

    /** What compiles and still looks like a mistake. */
    warnings(): Diagnostics;

    /** Whether the whole word belongs to the language of the start rule. A word is a string or its bytes in UTF-8. */
    accepts(word: string | Uint8Array): boolean;

    /** Why the pattern accepts the word or refuses it. */
    explain(word: string | Uint8Array): string;

    /** Words that the pattern accepts, all different: the first ones with the seed 0, others drawn at random with any other seed. */
    generate(exampleCount: number, seed?: number): string[];

    /** The rules as they were written, one per line. */
    show(): string;

    /** For debugging: the rules once translated to the kernel. */
    _show(): string;
}

/** Thrown when there are too many ways to read a word at once. */
export class TooManyReadings extends Error {}

/** Thrown when a condition is beyond the solver. */
export class SolverLimitExceeded extends Error {}

/** Thrown by `generate` when the next word is out of reach. */
export class WordsOutOfReach extends Error {}
