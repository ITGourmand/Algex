import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
import { pathToFileURL } from 'node:url';

const modulePath = process.env.ALGEX_WEB_MODULE
    ? pathToFileURL(process.env.ALGEX_WEB_MODULE).href
    : new URL('../../../.build/web/bin/algex.mjs', import.meta.url).href;
const { loadAlgex, AlgexError, AlgexCompileError, AlgexBudgetError, Pattern } = await import(modulePath);
const algex = await loadAlgex();
const netstring = String.raw`(?<n>\d+):(?<data>.{n}),`;

test('the version comes from the VERSION file', () => {
    assert.equal(algex.version, readFileSync(new URL('../../../VERSION', import.meta.url), 'utf8').trim());
});

test('compile exposes the pattern', () => {
    const pattern = algex.compile('a{n}(?<tail>b+)', { where: 'n > 1', ignoreCase: true });
    assert.ok(pattern instanceof Pattern);
    assert.equal(pattern.source, 'a{n}(?<tail>b+)');
    assert.equal(pattern.where, 'n > 1');
    assert.deepEqual(pattern.flags, { ignoreCase: true, multiline: false, dotAll: false, extended: false, unicode: true });
    assert.deepEqual(pattern.variables, ['n']);
    assert.deepEqual(pattern.groupNames, ['', 'tail']);
    assert.equal(pattern.groupCount, 1);
    assert.deepEqual(pattern.diagnostics, []);
    assert.ok(pattern.testWhole('AAbB'));
    assert.throws(() => new Pattern(), TypeError);
});

test('search, matchWhole, findAll and matchAll', () => {
    const pattern = algex.compile(netstring);
    const match = pattern.search('xx 3:abc,5:hello,');
    assert.equal(match.index, 3);
    assert.equal(match.end, 9);
    assert.equal(match[0], '3:abc,');
    assert.equal(match[2], 'abc');
    assert.equal(match.groups.data, 'abc');
    assert.deepEqual(match.indices[2], [5, 8]);
    assert.deepEqual({ ...match.variables }, { n: 3 });
    assert.equal(match.input, 'xx 3:abc,5:hello,');
    assert.equal(pattern.matchWhole('3:abcd,'), null);
    assert.equal(pattern.matchWhole('4:abcd,').variables.n, 4);
    assert.deepEqual(pattern.findAll('3:abc,5:hello,2:zz,').map((found) => found.groups.data), ['abc', 'hello', 'zz']);
    assert.deepEqual([...pattern.matchAll('1:a,1:b,')].map((found) => found[0]), ['1:a,', '1:b,']);
    assert.equal(pattern.search('3:abc,5:hello,', { from: 1 })[0], '5:hello,');
    assert.ok(pattern.test('..3:abc,..'));
    assert.ok(!pattern.test('3:ab,'));
    assert.ok(pattern.testWhole('3:abc,'));
    assert.ok(!pattern.testWhole('3:abc,x'));
});

test('variables are typed', () => {
    assert.deepEqual({ ...algex.compile(String.raw`(?<w>[a-z]+)-\k{reverse(w)}`).matchWhole('abc-cba').variables }, { w: 'abc' });
    assert.deepEqual({ ...algex.compile(String.raw`(?:a{c[]}b)*`, { where: 'sum(c) == 5' }).matchWhole('aabaaab').variables }, { c: [2, 3] });
    const words = algex.compile(String.raw`(?:(?<w[]>[a-z]+);)*`, { where: 'w[0] == reverse(w[-1])' }).matchWhole('abc;x;cba;');
    assert.deepEqual(words.variables.w, ['abc', 'x', 'cba']);
    assert.equal(algex.compile(String.raw`(?<n>\d+)`, { where: 'n > 0' }).matchWhole('9007199254740993').variables.n, 9007199254740993n);
    assert.equal(algex.compile(String.raw`(?<t:int>[+-]?\d+)`, { where: 't < 0' }).matchWhole('-12').variables.t, -12);
    assert.ok(algex.compile(String.raw`\((?:[^()]|(?R))*\)`).testWhole('(a(b)(c(d)))'));
});

test('lists are stacks', () => {
    const brackets = algex.compile(String.raw`(?:(?<o[]>[(\[{])|(?<c[]>[)\]}])(?{ contains("()[]{}", o + c) })(?<-o>)|[^()\[\]{}])*`, { where: 'count(o) == 0' });
    assert.deepEqual({ ...brackets.matchWhole('([]{x})').variables }, { o: [], c: [']', '}', ')'] });
    assert.equal(brackets.matchWhole('([)]'), null);
    assert.match(algex.compile(String.raw`(?:(?<o[]>\()|(?<-o>\))|x)*`).explain('x)').report, /the list o is empty, nothing to pop/);
});

test('groups that did not participate are undefined', () => {
    const match = algex.compile('(a)|(b)').matchWhole('a');
    assert.equal(match.length, 3);
    assert.equal(match[2], undefined);
    assert.equal(match.indices[2], undefined);
});

test('offsets are UTF-16 indices', () => {
    const pattern = algex.compile(netstring);
    const text = 'é 2:ab,';
    const match = pattern.search(text);
    assert.deepEqual([match.index, match.end], [2, 7]);
    assert.equal(text.slice(match.index, match.end), match[0]);
    const astral = '😀2:ab,';
    assert.deepEqual([pattern.search(astral).index, pattern.search(astral).end], [2, 7]);
    assert.equal(pattern.matchWhole('1:é,').groups.data, 'é');
    assert.equal(pattern.matchWhole('2:é,'), null);
    assert.deepEqual(pattern.search('é1:a,1:b,', { from: 5 }).indices[0], [5, 9]);
    assert.equal(algex.compile(String.raw`(?<w>[^!]+)!`, { where: 'len(w) == 1' }).matchWhole('😀!').variables.w, '😀');
    assert.equal(algex.compile(String.raw`(?<w>[^!]+)!`, { where: 'len(w) == 4', unicode: false }).matchWhole('😀!').variables.w, '😀');
});

test('explanations', () => {
    const failure = algex.compile('a{n}b{n}c{n}').explain('aaabbcc');
    assert.equal(failure.matched, false);
    assert.equal(failure.match, null);
    assert.equal(failure.blockedAt, 3);
    assert.match(failure.report, /does not match/);
    assert.match(failure.details[0].reason, /needs 3 repetitions/);
    assert.deepEqual(failure.details[0].variables, ['n = 3']);
    const success = algex.compile('a{n}b{n}').explain('aabb');
    assert.equal(success.matched, true);
    assert.equal(success.match.variables.n, 2);
});

test('examples and counter-examples', () => {
    const pattern = algex.compile('x{n}y{2*n}');
    const examples = pattern.examples({ count: 5 });
    assert.equal(examples.length, 5);
    assert.ok(examples.every((example) => pattern.testWhole(example)));
    const counter = algex.compile('a{n}b{n}');
    const wrong = counter.counterExamples({ count: 4, maxLength: 10 });
    assert.ok(wrong.length > 0 && wrong.every((text) => !counter.testWhole(text) && text.length <= 10));
});

test('compile errors say where', () => {
    assert.throws(() => algex.compile('a{n}', { where: 'n >' }), (error) => {
        assert.ok(error instanceof AlgexCompileError && error instanceof AlgexError);
        assert.equal(error.reason, 'incomplete expression');
        assert.equal(error.source, 'condition');
        assert.equal(error.position, 3);
        assert.match(error.message, /position 3/);
        return true;
    });
    assert.throws(() => algex.compile('😀('), (error) => error.source === 'pattern' && error.position === 2);
});

test('diagnostics', () => {
    const [diagnostic, ...others] = algex.compile('a{n}', { where: 'n > 2 and n < 1' }).diagnostics;
    assert.equal(others.length, 0);
    assert.equal(diagnostic.severity, 'warning');
    assert.equal(diagnostic.source, 'condition');
    assert.equal(diagnostic.position, 0);
    assert.match(diagnostic.message, /contradict/);
    assert.match(diagnostic.description, /^Warning in the condition at position 0/);
});

test('the backtracking budget', () => {
    const pattern = algex.compile('a{n}b{m}a{p}', { where: 'p == n + m + 1' });
    const text = 'a'.repeat(3000) + 'b'.repeat(3000) + 'a'.repeat(3000);
    assert.throws(() => pattern.testWhole(text, { maxBacktracks: 1000 }), AlgexBudgetError);
});

test('arguments are checked', () => {
    const pattern = algex.compile('a');
    assert.throws(() => pattern.test(42), TypeError);
    assert.throws(() => pattern.test('a', { maxBacktracks: -1 }), RangeError);
    assert.throws(() => algex.compile(undefined), TypeError);
});

test('dispose releases the pattern', () => {
    const pattern = algex.compile('a');
    pattern.dispose();
    pattern.dispose();
    assert.throws(() => pattern.test('a'), AlgexError);
});

test('memory grows and is reclaimed', () => {
    for (let index = 0; index < 2000; ++index) {
        algex.compile(`a{n}b{${index % 7}}`, { where: 'n > 0' }).dispose();
    }
    const pattern = algex.compile(netstring);
    const text = '3:abc,5:hello,'.repeat(200000);
    for (let round = 0; round < 3; ++round) {
        assert.equal(pattern.findAll(text).length, 400000);
    }
    assert.ok(pattern.test('x'.repeat(8_000_000) + '1:a,'));
});

test('disassemble', () => {
    assert.match(algex.compile('ab').disassemble(), /Match/);
});

test('characters by default, bytes with unicode: false; positions stay UTF-16 indices', () => {
    assert.equal(algex.compile('.{3}').testWhole('été'), true);
    assert.equal(algex.compile('.{3}', { unicode: false }).testWhole('été'), false);
    const pattern = algex.compile(String.raw`(?<n>\d+):(?<data>.{n}),`);
    assert.equal(pattern.flags.unicode, true);
    const matches = pattern.findAll('3:été,2:😀!,');
    assert.deepEqual(matches.map((match) => [match.index, match.end, match.groups.data, match.variables.n]), [[0, 6, 'été', 3], [6, 12, '😀!', 2]]);
    assert.equal(algex.compile('ÉTÉ', { ignoreCase: true }).testWhole('été'), true);
    assert.equal(algex.compile(String.raw`(?<w>\w+) (?<n>\d+)`, { where: 'n == len(w)' }).testWhole('déjà 4'), true);
    assert.equal(algex.compile(String.raw`\b\p{Lu}\p{Ll}+\b`).search('à Paris').index, 2);
    assert.equal(algex.compile(String.raw`(?<=é)x`).search('éx').index, 1);
});
