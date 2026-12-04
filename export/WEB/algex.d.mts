export type AlgexValue = number | bigint | string | Array<number | bigint> | string[];

export interface AlgexMatch extends Array<string | undefined> {
    index: number;
    end: number;
    input: string;
    indices: Array<[number, number] | undefined>;
    groups: Record<string, string | undefined>;
    variables: Record<string, AlgexValue>;
}

export interface AlgexDiagnostic {
    readonly severity: 'warning' | 'note';
    readonly source: 'pattern' | 'condition';
    readonly position: number;
    readonly message: string;
    readonly description: string;
}

export interface AlgexExplanationDetail {
    reason: string;
    variables: string[];
}

export interface AlgexExplanation {
    matched: boolean;
    summary: string;
    report: string;
    blockedAt: number;
    details: AlgexExplanationDetail[];
    match: AlgexMatch | null;
}

export interface PatternFlags {
    readonly ignoreCase: boolean;
    readonly multiline: boolean;
    readonly dotAll: boolean;
    readonly extended: boolean;
}

export interface CompileOptions extends Partial<PatternFlags> {
    where?: string;
}

export interface MatchOptions {
    maxBacktracks?: number;
}

export interface SearchOptions extends MatchOptions {
    from?: number;
}

export interface GenerationOptions {
    count?: number;
    maxLength?: number;
    seed?: number;
}

export declare class Pattern {
    private constructor();
    readonly source: string;
    readonly where: string;
    readonly flags: PatternFlags;
    readonly variables: readonly string[];
    readonly groupNames: readonly string[];
    readonly groupCount: number;
    readonly diagnostics: readonly AlgexDiagnostic[];
    test(text: string, options?: MatchOptions): boolean;
    testWhole(text: string, options?: MatchOptions): boolean;
    matchWhole(text: string, options?: MatchOptions): AlgexMatch | null;
    search(text: string, options?: SearchOptions): AlgexMatch | null;
    findAll(text: string, options?: MatchOptions): AlgexMatch[];
    matchAll(text: string, options?: MatchOptions): IterableIterator<AlgexMatch>;
    explain(text: string, options?: MatchOptions): AlgexExplanation;
    examples(options?: GenerationOptions): string[];
    counterExamples(options?: GenerationOptions): string[];
    disassemble(): string;
    dispose(): void;
}

export interface Algex {
    readonly version: string;
    compile(source: string, options?: CompileOptions): Pattern;
}

export interface AlgexCore {
    call(name: string, ...args: number[]): number;
    memory(): Uint8Array;
}

export declare class AlgexError extends Error {}

export declare class AlgexCompileError extends AlgexError {
    readonly reason: string;
    readonly source: 'pattern' | 'condition';
    readonly position: number;
}

export declare class AlgexBudgetError extends AlgexError {}

export declare function bindAlgex(core: AlgexCore): Algex;

export declare function loadAlgex(moduleOptions?: Record<string, unknown>): Promise<Algex>;
