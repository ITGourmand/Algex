// node tests/tools/GenerateEcmaScriptCorpus.mjs [--seed N] [--count N] [--depth N] > corpus.tsv

function seededRandom(seed) {
    let state = seed >>> 0;
    return () => {
        state = (state + 0x6D2B79F5) >>> 0;
        let mixed = state;
        mixed = Math.imul(mixed ^ (mixed >>> 15), mixed | 1);
        mixed ^= mixed + Math.imul(mixed ^ (mixed >>> 7), mixed | 61);
        return ((mixed ^ (mixed >>> 14)) >>> 0) / 4294967296;
    };
}

const option = (name, fallback) => {
    const index = process.argv.indexOf(`--${name}`);
    return index >= 0 ? Number(process.argv[index + 1]) : fallback;
};
const seed = option("seed", 20261203);
const patternCount = option("count", 3000);
const nestingDepth = option("depth", 2);
const random = seededRandom(seed);
const below = (bound) => Math.floor(random() * bound);
const chance = (percent) => below(100) < percent;
const pick = (choices) => choices[below(choices.length)];

const anchors = ["^", "$", "\\b", "\\B"];
const singleAtoms = ["a", "b", "c", ".", "[ab]", "[^a]", "[a-b]", "\\w", "ab", "\\s", "\\d", "[^\\s]"];
const quantifiers = ["*", "+", "?", "{2}", "{0,2}", "{1,}", "{1,3}", "{0}"];

function alternation(depth) {
    let built = sequence(depth);
    while (chance(25)) {
        built += "|" + sequence(depth);
    }
    return built;
}

function sequence(depth) {
    let built = "";
    const length = below(4);
    for (let element = 0; element < length; ++element) {
        built += randomElement(depth);
    }
    return built;
}

function randomElement(depth) {
    if (chance(8)) {
        return pick(anchors);
    }
    if (depth > 0 && chance(6)) {
        return (chance(50) ? "(?=" : "(?!") + alternation(depth - 1) + ")";
    }
    return atom(depth) + quantifier();
}

function atom(depth) {
    if (depth > 0 && chance(30)) {
        return (chance(50) ? "(" : "(?:") + alternation(depth - 1) + ")";
    }
    return pick(singleAtoms);
}

function quantifier() {
    if (chance(50)) {
        return "";
    }
    return pick(quantifiers) + (chance(25) ? "?" : "");
}

function randomSubject() {
    const alphabet = ["a", "b", "c", " ", "1"];
    let subject = "";
    const length = below(9 + 3 * (nestingDepth - 2));
    for (let index = 0; index < length; ++index) {
        subject += pick(alphabet);
    }
    return subject;
}

const lines = [
    "# Frozen corpus produced by the ECMAScript engine of Node (V8): pattern, then pairs of text / start,end or NOMATCH",
    `# Seed ${seed}, ${patternCount} patterns, nesting depth ${nestingDepth}. Regenerate the committed corpus with: node tests/tools/GenerateEcmaScriptCorpus.mjs > tests/data/EcmaScriptCorpus.tsv`,
];
let produced = 0;
while (produced < patternCount) {
    const pattern = alternation(nestingDepth);
    let expression;
    try {
        expression = new RegExp(pattern);
    } catch {
        continue;
    }
    const fields = [pattern];
    for (let subjectIndex = 0; subjectIndex < 6; ++subjectIndex) {
        const subject = randomSubject();
        const match = expression.exec(subject);
        fields.push(subject, match ? `${match.index},${match.index + match[0].length}` : "NOMATCH");
    }
    lines.push(fields.join("\t"));
    ++produced;
}
console.log(lines.join("\n"));
