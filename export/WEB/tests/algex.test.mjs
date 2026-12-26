import assert from 'node:assert/strict';
import { suite, test } from 'node:test';
import { pathToFileURL } from 'node:url';

const { Diagnostics, libraryVersion, Pattern, Rule, RulePart, Rules, SolverLimitExceeded, TooManyReadings, WordsOutOfReach }
    = await import(pathToFileURL(process.env.WEB_MODULE).href);

const utf8 = new TextEncoder();

function reportAndItsBar() {
    const word = new Rule('Word', String.raw`\w+`);
    const comment = new Rule('Comment', String.raw`#[^\n]*\n`);
    const bar = new Rule('Bar', String.raw`\[={n}-{m}\]`, 'n + m == 10');
    const line = new Rules('Line', String.raw`<Word>: <Bar>\n`, word, bar);
    return [new Rules('Report', '(<Line>|<Comment>)*', line, comment), bar];
}

const accepts = (rules, word) => Pattern.compile(rules).accepts(word);
const textsOf = (rule) => [rule.name(), rule.expression(), rule.condition()];

suite('Rule', () => {
    test('holds three texts', () => {
        assert.deepEqual(textsOf(new Rule('Bar', 'a{n}', 'n > 1')), ['Bar', 'a{n}', 'n > 1']);
        assert.equal(new Rule('Word', 'a').condition(), '');
    });

    test('changes with its setters', () => {
        const rule = new Rule('Bar', 'a{n}');
        rule.setName('Pair');
        rule.setExpression('é{m}');
        rule.setCondition('m == 2');
        assert.deepEqual(textsOf(rule), ['Pair', 'é{m}', 'm == 2']);
        assert.ok(accepts(rule, 'éé'));
    });

    test('a copy is another rule', () => {
        const rule = new Rule('A', 'a');
        const copied = new Rule(rule);
        rule.setExpression('b');
        assert.deepEqual(textsOf(copied), ['A', 'a', '']);
    });

    test('gives back every character of a text', () => {
        for (const text of ['\uFEFF a text that begins with a byte order mark', 'a\0b', '😀']) {
            assert.equal(new Rule('A', text).expression(), text);
        }
    });

    test('calls itself', () => {
        assert.ok(accepts(new Rule('S', String.raw`\(<S>\)<S>|()`), '(())()'));
    });
});

suite('Rules', () => {
    test('calls the rules it was given', () => {
        const [report] = reportAndItsBar();
        assert.ok(accepts(report, '# build status\ncpu: [=======---]\n'));
        assert.ok(!accepts(report, 'ram: [=====----]\n'));
    });

    test('sees the changes of its rules at the next compilation', () => {
        const [report, bar] = reportAndItsBar();
        const before = Pattern.compile(report);
        bar.setCondition('n + m == 9');
        assert.ok(!before.accepts('ram: [=====----]\n'));
        assert.ok(accepts(report, 'ram: [=====----]\n'));
    });

    test('starts with a copy of a rule', () => {
        const start = new Rule('S', '<A>{n}', 'n == 2');
        const rules = new Rules(start, new Rule('A', 'a'));
        start.setCondition('n == 3');
        assert.equal(rules.condition(), 'n == 2');
        assert.ok(accepts(rules, 'aa'));
    });

    test('a copy was given the same rules', () => {
        const word = new Rule('Word', 'a');
        const line = new Rules('Line', '<Word>', word);
        const copied = new Rules(line);
        copied.setExpression('<Word><Word>');
        word.setExpression('b');
        assert.ok(accepts(line, 'b') && accepts(copied, 'bb'));
    });

    test('adds and removes rules', () => {
        const [a, b, otherA] = [new Rule('A', 'a'), new Rules('B', 'b'), new Rule('A', 'x')];
        const rules = new Rules('S', '<A><B>');
        rules.add(a, b, a);
        assert.ok(accepts(rules, 'ab'));
        assert.equal(rules.remove(a, otherA), 1);
        assert.equal(rules.remove(a, b), 1);
        assert.equal(rules.remove(), 0);
        rules.add(otherA, b);
        assert.ok(accepts(rules, 'xb'));
        assert.throws(() => rules.remove('A', 'B'), TypeError);
        assert.deepEqual([rules.remove('A'), rules.remove('A')], [1, 0]);
    });

    test('rules may call one another', () => {
        const group = new Rules('Group', String.raw`\[<List>\]`);
        const list = new Rules('List', '(<Group>|x)*', group);
        group.add(list);
        assert.ok(accepts(list, '[x[]]x'));
    });

    test('takes nothing but rules', () => {
        const a = new Rule('A', 'a');
        const rules = new Rules('S', '<A>');
        for (const wrong of ['A', undefined, 3]) {
            assert.throws(() => rules.add(a, wrong), TypeError);
        }
        assert.equal(rules.remove(a), 0);
        assert.throws(() => new Rules('S', '<A>', 'A'), TypeError);
    });
});

suite('Pattern', () => {
    test('accepts a whole word', () => {
        const pattern = Pattern.compile('a{n}b{m}a{p}', 'p == n + m');
        assert.ok(pattern.has_value() && pattern.error().empty() && pattern.warnings().empty());
        assert.ok(pattern.accepts('aabaaa'));
        assert.ok(!pattern.accepts('aabaa'));
    });

    test('answers no question when it is refused', () => {
        const refused = Pattern.compile('a{n');
        assert.ok(!refused.has_value());
        assert.equal(refused.error().size(), 1);
        for (const ask of [() => refused.warnings(), () => refused.show(), () => refused.accepts('a'), () => refused.explain('a'), () => refused.generate(1)]) {
            assert.throws(ask, { name: 'Error', message: `Algex: this pattern was refused\n${refused.error()}` });
        }
    });

    test('reads a string or UTF-8 bytes', () => {
        const pattern = Pattern.compile('[é😀]{2}');
        assert.ok(pattern.accepts('é😀') && pattern.accepts(utf8.encode('é😀')));
        assert.equal(pattern.explain('é😀'), 'accepted\n    the pattern "é😀"\n');
        assert.equal(pattern.explain(utf8.encode('é😀')), pattern.explain('é😀'));
        assert.throws(() => pattern.accepts(12), TypeError);
        assert.throws(() => Pattern.compile(new Rule('A', 'a{n}'), 'n > 1'), TypeError);
    });

    test('reads words of every length, and short ones after long ones', () => {
        const pattern = Pattern.compile('é{n}a{n}');
        for (const length of [0, 1, 7, 10_000, 11_000, 20_000, 30_000, 8_000_000, 1, 0]) {
            const word = 'é'.repeat(length) + 'a'.repeat(length);
            assert.ok(pattern.accepts(word) && pattern.accepts(utf8.encode(word)));
            assert.ok(!pattern.accepts(`${word}a`) && !pattern.accepts(utf8.encode(`é${word}`)));
        }
    });

    test('refuses what is not text', () => {
        const pattern = Pattern.compile('.*');
        for (const word of ['a\uD800b', 'a\uDE00', Uint8Array.of(97, 255)]) {
            assert.ok(!pattern.accepts(word));
            assert.match(pattern.explain(word), /^refused at column 2: the text is not valid UTF-8 here\n/);
        }
        assert.match(`${Pattern.compile('a\uD800').error()}`, /column 2: the text is not valid UTF-8 here/);
    });

    test('explains an answer', () => {
        const [report] = reportAndItsBar();
        assert.equal(Pattern.compile(report).explain('ram: [=====----]\n'), [
            'refused at line 1, column 17: `\\n` cannot come here',
            '    ram: [=====----]',
            '                    ^',
            '    Bar from column 6 read "[=====----]" with n = 5, m = 4: n + m == 10 does not hold',
            '',
        ].join('\n'));
    });

    test('generates the words of the C++ library', () => {
        const address = Pattern.compile(String.raw`\w+@\w+\.(com|org)`);
        assert.deepEqual(address.generate(3), ['a@a.com', 'a@a.org', 'a@b.com']);
        assert.deepEqual(address.generate(3, 6), ['sUJvoTS@DV6w.com', 'z@AlNGmG.org', 'pp@N.com']);
        assert.equal(Pattern.compile('[a-z]').generate(Number.MAX_SAFE_INTEGER, Number.MAX_SAFE_INTEGER).length, 26);
        for (const wrong of [-1, 1.5, NaN, Infinity, '1']) {
            assert.throws(() => address.generate(wrong), RangeError);
            assert.throws(() => address.generate(1, wrong), RangeError);
        }
    });

    test('shows its rules', () => {
        const pattern = Pattern.compile(new Rules('Line', '<Word>*', new Rule('Word', 'a{n}', 'n > 1')));
        assert.equal(pattern.show(), 'Line = <Word>*\n  Word = a{n} where n > 1\n');
        assert.match(pattern._show(), /Word = a\{n\} where/);
    });

    test('throws the exceptions of the C++ library', () => {
        const variables = Array.from({ length: 200 }, (_, number) => `v${number}`);
        const beyondTheSolver = Pattern.compile(variables.map((name) => `(){${name}}`).join(''), `${variables.join(' + ')} == 7`);
        assert.throws(() => beyondTheSolver.accepts(''), SolverLimitExceeded);
        assert.throws(() => Pattern.compile('a{n}', 'n == 9223372036854775807').generate(1), WordsOutOfReach);
        assert.throws(() => Pattern.compile('a{n}b{9223372036854775807*n}').accepts('aabb'), RangeError);
        assert.ok(new TooManyReadings() instanceof Error);
    });

    test('answers as before after a hundred thousand errors', () => {
        const product = Pattern.compile('a{n}b{9223372036854775807*n}');
        let errorCount = 0;
        for (let question = 0; question < 100_000; ++question) {
            try {
                product.accepts('aabb');
            } catch {
                ++errorCount;
            }
        }
        assert.equal(errorCount, 100_000);
        assert.ok(product.accepts('') && !product.accepts('ab'));
    });

    test('is nested as deep as the C++ library allows', () => {
        const nested = (depth) => Pattern.compile('('.repeat(depth) + 'a' + ')'.repeat(depth));
        assert.ok(nested(256).accepts('a'));
        assert.match(`${nested(257).error()}`, /this is nested more than 256 levels deep/);
    });
});

suite('Diagnostics', () => {
    test('are shown in the format of a compiler', () => {
        const error = Pattern.compile(new Rules('Lines', '<Lnie>*', new Rule('Line', 'a'))).error();
        assert.match(`${error}`, /^error: expression of rule Lines, column 1: .*\n {4}<Lnie>\*\n {4}\^{6}$/);
        assert.equal(`${error}\n`, error.describe());
    });

    test('can be read one by one', () => {
        const error = Pattern.compile('(a', 'n >').error();
        assert.ok(error instanceof Diagnostics && !error.empty());
        assert.deepEqual([error.size(), error.length], [2, 2]);
        assert.deepEqual([...error].map(({ message }) => message), [error[0].message, error[1].message]);
        assert.deepEqual(error.map(({ span }) => span.part), [RulePart.Expression, RulePart.Condition]);
        assert.equal(error[2], undefined);
    });

    test('a span counts as the length of a string does', () => {
        const error = Pattern.compile('é😀{n}<b').error();
        const [refusal] = error;
        assert.equal(error.textOf(refusal).slice(refusal.span.begin, refusal.span.end), '<b');
        assert.deepEqual(refusal.span, { begin: 6, end: 8, rule: 0, part: RulePart.Expression });
        assert.equal(error.placeOf(refusal), 'expression, column 6');
        assert.throws(() => Pattern.compile('a').error().textOf(refusal), TypeError);
    });

    test('warnings come with the pattern', () => {
        const pattern = Pattern.compile(new Rules('Lines', 'Line*', new Rule('Line', 'a')));
        assert.ok(pattern.has_value() && pattern.warnings().size() > 0);
        assert.match(`${pattern.warnings()}`, /^warning: expression of rule Lines, column 1/);
    });
});

test('libraryVersion is a dotted number', () => {
    assert.match(libraryVersion(), /^\d+\.\d+\.\d+/);
});
