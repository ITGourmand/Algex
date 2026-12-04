# Algex — algebraic regular expressions (C++26)

Algex keeps the syntax of regular expressions and adds **variables**: integers measured on repetition counts,
numbers and texts read by named groups, plus **algebraic conditions** on them. A classic regex is still valid; an Algex
pattern can also describe what no regex can:

```text
a{n}b{n}c{n}                       aⁿbⁿcⁿ (neither regular nor context-free)
a{n}b{m}a{p}  where  p == n + m    the last block is as long as the first two together
((\w+,){c}\w+\n){r}                a CSV whose lines all have the same number of columns
.{n}(?{ isPrime(n) })              texts whose length is a prime number
(?<n>\d+):.{n},                    a netstring: the number read sets the length of what follows
(?<a>\d+)\+(?<b>\d+)=(?<c>\d+)     with c == a + b: additions that are correct
(?<w>[a-z]+)-\k{reverse(w)}        a word, a dash, then the same word reversed
(?:(?<n[]>\d+):.{n},)*             a list of netstrings, each with its own length
\((?:[^()]|(?R))*\)                balanced parentheses (recursion)
```

On top of matching, Algex **explains failures**, **generates examples** and **counter-examples**, and ships an
`algex` command that works like `grep`, a **Python** module and a **WebAssembly** build with a playground that runs in
the browser (`export/`): [itgourmand.github.io/Algex](https://itgourmand.github.io/Algex/).

---

## Getting started

```sh
direnv allow            # or: nix develop  (g++, MinGW, Wine, Python + nanobind + pytest, Emscripten, Node, gdb)
make                    # = make all: Linux, Windows, Python and WebAssembly
make test               # every suite: C++ on Linux, C++ on Windows (through Wine), Python, WebAssembly
make linux              # → .build/linux/bin/algex (fully static) and libAlgex.a
make windows            # → .build/windows/bin/algex.exe (MinGW, static: only system DLLs)
make python             # → .build/linux/python/algex (stable ABI for Python 3.12 and later)
make web                # → .build/web/bin: module, npm package, playground and algex-playground.html
make TARGET_OS=linux test   # only the 94 C++ tests, including 18,000 comparisons with V8's ECMAScript engine
make python-test        # only pytest; make web-test: only the Node tests
make bench              # benchmark against std::regex
make SANITIZE=1 test    # tests under AddressSanitizer + UndefinedBehaviorSanitizer (.build/linux-sanitize)
make VARIANT=always-dfa test   # engine variants used by the CI: the lazy DFA on every call,
make VARIANT=eager-memo test   # or the memo from the first backtrack
```

`make` builds the four targets and stops with a clear message if a toolchain is missing (the flake provides them
all). Every build is as static as its target allows: the Linux executable has no dynamic dependency at all (without a
static C library, the Makefile falls back to a static C++ runtime and says so), the Windows one only needs system
DLLs, the Python module carries its C++ runtime, and the WebAssembly is embedded in its JavaScript module. `make
test` runs the Windows tests through Wine on Linux (natively on Windows) and says so when Wine is missing; with
`SANITIZE` or `VARIANT` it runs the Linux C++ tests only. Header dependencies are tracked
(`-MMD -MP`): editing a `.hpp` recompiles exactly what needs it. The version comes from the `VERSION` file
(`algex --version`).

### The `algex` command

```sh
algex 'a{n}b{m}a{p}' --where 'p == n + m' -x words.txt     # whole lines that satisfy the condition
algex '^(\w+,){c}\w+$' -V data.csv                          # print c for every line
algex '(?<n>\d+):.{n},' -o -V stream.txt                   # every netstring, with its length
algex 'a{n}b{n}c{n}' --explain aaabbcc                      # why it does not match
algex 'x{n}y{2*n}' -g 5                                     # 5 examples
algex 'a{n}b{n}' -G 4                                       # 4 counter-examples, with the reason
algex '(a|bc)*d' --disassemble                              # the compiled program
algex 'a{n}b{m}a{p}' --where 'p == n + m and p < n' --check # contradictions found at compile time
```

```text
$ algex 'a{n}b{m}a{p}' --where 'p == n + m' --explain aaabbbaaaa
✗ "aaabbbaaaa" does not match — blocked at position 6
  aaabbb▸aaaa
  • `a{p}` needs 6 repetitions of 'a', only 4 available here
    with n = 3, m = 3, p = 6 (deduced from `p == n + m`)

$ algex '(?<a>\d+)\+(?<b>\d+)=(?<c>\d+)' --where 'c == a + b' --explain 12+30=43
✗ "12+30=43" does not match — blocked at position 8
  12+30=43▸
  • `(?<c>\d+)` read 43, but c = 42 (deduced from `c == a + b`)
    with a = 12, b = 30, c = 42 (deduced from `c == a + b`)
```

Options: `-W/--where`, `-x`, `-i`, `-v`, `-o`, `-n`, `-c`, `-V/--show-variables`, `--color`, `-e/--explain`,
`-g/--generate`, `-G/--counter-examples`, `--max-length`, `--seed`, `--budget`, `--disassemble`, `--check`,
`--no-warnings`, `--version`. The warnings of the analysis (section 7) are printed on stderr, before the results.
Exit status as in grep: 0 = found, 1 = nothing, 2 = error.

---

## The protocol

### 1. The base: classic regexes

The text is read **byte by byte** (ASCII). Algex follows the ECMAScript / PCRE "leftmost, first alternative"
semantics:

| Construct | Meaning |
|---|---|
| `abc` `.` `[a-z]` `[^…]` `[[:alpha:]]` | literals, dot (except `\n`), classes, POSIX classes |
| `\d \D \w \W \s \S` `\n \t \r \f \v \0 \e \a \xHH` | shorthand classes and escapes |
| `^ $ \A \z \Z \b \B` | anchors (`$` = end of text, `\Z` = end or before a final `\n`) |
| `* + ? {n} {n,} {n,m} {,m}` | greedy quantifiers; suffix `?` for lazy, `+` for possessive |
| `(…)` `(?:…)` `(?<name>…)` `(?P<name>…)` | capturing, non-capturing and named groups |
| `\1`…`\9` `\k<name>` `(?P=name)` | backreferences |
| `(?R)` `(?&name)` `(?P>name)` `(?1)` | recursion, as in PCRE2 (section 5) |
| `(?=…)` `(?!…)` `(?<=…)` `(?<!…)` `(?>…)` | lookarounds (fixed-length lookbehind), atomic group |
| `(?i)` `(?m)` `(?s)` `(?x)` `(?i-s:…)` `(?#…)` | options (case, multiline, dot matches all, extended), comment |

### 2. Algebraic quantifiers

Between braces, anything that is not a number is an **integer expression**:

| Written | Meaning |
|---|---|
| `a{n}` | the first occurrence of `n` **measures** the number of `a`; the following ones **require** it |
| `a{2*n+1}` | the number of `a` is `2n+1`; if `n` is still unknown, it is **deduced** from the measured count |
| `a{n,2*n}` `a{,n}` `a{n,}` | computed bounds |
| `a{3}` `a{2*3}` | constants, as in a classic regex |

Rules:

- count variables are **natural numbers** (≥ 0);
- a variable keeps **the same value on every iteration of a loop**: in `((\w+,){c}\w+\n){r}`, `c` is measured on
  the first line and then required on the following ones — unless it is declared as a list with `[]` (section 5);
- every variable used in a condition must appear in a quantifier or be read by a named group (section 4).

### 3. Conditions

Two equivalent ways to write them, which can be combined:

```text
a{n}b{m}a{p}(?{ p == n + m })                     inline, anywhere in the pattern
Pattern::compile("a{n}b{m}a{p}", "p == n + m")    or as a separate argument (--where on the command line)
```

The condition language:

| Precedence (low → high) | Operators |
|---|---|
| or | `or` `\|\|` |
| and | `and` `&&` |
| not | `not` `!` |
| **chainable** comparisons | `== != < <= > >=` (`1 <= n < m` means `1 <= n and n < m`) |
| sum | `+ -` |
| product | `* / %` (division and modulo **round towards −∞**, as in Python) |
| sign | `-x +x` |
| power (right-associative) | `^` or `**` |
| functions | `min(…)` `max(…)` `abs(x)` `gcd(…)` `isPrime(x)` (deterministic 64-bit Miller-Rabin) |
| lists (section 5) | `c[i]` (from 0; `c[-1]` is the last value) `count(c)` `sum(c)` `min(c)` `max(c)` |

64-bit arithmetic is **checked**: an overflow, a division by zero or a negative exponent makes the condition false
(and `--explain` says so).

Expressions are **typed** (integer, condition, text) when the pattern is compiled: `n + "a"` or `a{w}` with a text
`w` are compile errors that point at the faulty operand. Texts come from named groups (section 4) or from literals
(`"abc"`, with the escapes `\" \\ \n \t \r \0 \xHH`):

| Text operations | Meaning |
|---|---|
| `s + t` `s * n` `n * s` | concatenation, repetition |
| `== != < <= > >=` | comparison in byte order (`"Z" < "a"`) |
| `len(s)` `upper(s)` `lower(s)` `reverse(s)` | length in bytes, ASCII case, reversal |
| `int(s)` `str(n)` `hex(n)` | conversions (`int("-12")`, `str(7)`, `hex(255) == "ff"`); `int` of a non-number fails |
| `substr(s, start, length)` | slice, clamped to the text (`substr("hi", 5, 2) == ""`) |
| `contains(s, t)` `startsWith(s, t)` `endsWith(s, t)` | searches |

A text built by an expression is limited to 16 MiB.

**When a condition applies.** A condition on a mandatory path of the pattern (outside any alternative or optional
part) is active **from the start**: that is what lets Algex deduce `p` as soon as `n` and `m` are known. A condition
inside an alternative or an optional part only applies when the engine goes through it:

```text
(a{n}(?{ n > 1 })|b{m})     "b" matches: the condition is not on the path taken
(a{n}|b{m})(?{ n > 1 })     "b" does not match: n was never measured
```

### 4. Captured variables and `\k{…}`

A named group **becomes a variable as soon as an expression mentions its name** — in a condition, a quantifier or a
`\k{…}`. Its value is read when the group closes:

| Group | Variable |
|---|---|
| `(?<n>\d+)` `(?<n>[0-9]{2})` | **natural number**: the body can only consume digits (inferred) |
| `(?<w>[a-z]+)` `(?<w>\d\|x)` | **text**: anything else |
| `(?<t:int>[+-]?\d+)` | signed integer (an optional `+` or `-`, then digits) |
| `(?<x:hex>[0-9a-fA-F]+)` | hexadecimal number |
| `(?<s:str>\d+)` | text, even if the body only reads digits |

```text
(?<n>\d+):.{n},                     netstring: n is read, then .{n} requires exactly n bytes
a{n}:(?<n>\d+)                      both directions: the count is measured first, then the number is checked
(?<w>[a-z]+)-\k{reverse(w)}         \k{expr} matches the text computed by expr
(?<n>\d+)\+1=\k{n + 1}              an integer is matched in decimal: "41+1=42"
```

```sh
algex -x '(?<a>\d{1,3})\.(?<b>\d{1,3})\.(?<c>\d{1,3})\.(?<d>\d{1,3})' --where 'max(a, b, c, d) <= 255' hosts.txt
algex -x '(?<y>\d{4})-(?<m>\d\d)-(?<d>\d\d)' --where '1 <= m <= 12 and 1 <= d <= 28 + (m + m / 8) % 2 + 2 % m + 2 * (1 / m)' dates.txt
```

- A text that is not a number (an empty `\d*`, a value above 2⁶³−1) makes the path **fail**, like a byte that does
  not match: the engine backtracks.
- The same-value rule applies: a group inside a loop must read the same value on every iteration
  (`(?:(?<n>\d),)+` matches `3,3,3,` but not `3,4,`).
- Captured variables take part in the deduction: with `c == a + b`, `c` is computed as soon as `a` and `b` are read,
  and the group `c` then **checks** what it reads (hence the `--explain` above). Besides affine equalities, any
  equality `x == expression` deduces `x` once the expression is known: `c == a * b`, `b == reverse(a)`.
- `\k{…}` needs its variables already known on the path taken; it follows `(?i)`. Unlike `\k<n>`, which repeats the
  raw text (`007`), `\k{n}` writes the value (`7`).
- A named group that no expression mentions stays a plain capture: no binding, no cost, classic regex semantics.

### 5. Lists `[]` and recursion

One rule for everything that repeats: **a plain variable has one value; a variable declared with `[]` collects a
value each time it is measured or read.**

| Written | Meaning |
|---|---|
| `a{c[]}` | each time this quantifier runs, its count is appended to the list `c` |
| `(?<n[]>\d+)` | each time this group closes, its value (typed as in section 4) is appended to `n` |
| `c` in an expression | the **last** value of the list (the one of the current iteration) |
| `c[0]` `c[-1]` `count(c)` `sum(c)` `min(c)` `max(c)` | elements and aggregates |

```text
(?:(?<n[]>\d+):.{n},)*                       netstrings of different lengths: .{n} uses the n just read
(?:a{c[]}b)*         where sum(c) == 5       "aabaaab" matches, c = [2, 3]
(?:a{c[]}b{c})*                              each block of b as long as the block of a before it
(?:(?<w[]>[a-z]+);)* where w[0] == reverse(w[-1])
```

- A condition that reads a list is checked **where it is placed**, with the values collected so far (it is not
  hoisted to the start like the other conditions); inside a loop, it is checked on every iteration. A `--where`
  condition sits at the end, so it sees the complete lists.
- A count that uses a list (`.{n}`, `x{2*c}`) is computed when the quantifier is reached; the variables it uses
  must be known by then (`--explain` says which one is missing).
- `c[i]` out of range, or the last value of an empty list, makes the condition false.

**Recursion.** `(?R)` (or `(?0)`) calls the whole pattern, `(?&name)` (or `(?P>name)`, `(?1)`…) calls a group, as in
PCRE2: `(?<p>a(?&p)?b)` is aⁿbⁿ, `(?<p>(.)(?&p)\2|.?)` a palindrome, `\((?:[^()]|(?R))*\)` balanced parentheses.

- A call can be backtracked into (not atomic). The captures — and the loop counters — of the caller are restored when
  the call returns, so `\2` above compares the character of the current level.
- Variables follow the rule above: a plain variable is shared by every level (`(?<p>x{n}(?:-(?&p))?)` requires the
  same n everywhere), a list collects one value per level (`(?<p>a{c[]}(?:,(?&p))?)` on `aa,aaa,a` gives
  `c = [2, 3, 1]`).
- A call that would re-enter the same group at the same position (left recursion, `(?<p>(?&p)a|b)`) fails instead
  of looping; recursion is limited to 100,000 nested calls.

### 6. Deliberate differences with classic regexes

- `a{n}` is a literal in PCRE; here it is a variable. A literal brace is written `\{`, and a lone brace is an
  **explicit error** instead of a silent literal.
- `$` means "end of the text" (not "before a final `\n`"); use `\Z` for the latter.
- A backreference to a group that did not participate fails (as in PCRE, unlike JavaScript); a backreference inside
  its own group (`(a|b\1)+`) refers to the previous value of the group, as in PCRE.
- An empty iteration of a loop is rejected once the minimum is reached, as in ECMAScript (PCRE accepts it and stops:
  `(?:[ab]??)?` on `b` matches `b` in Algex and V8, the empty text in PCRE).

### 7. What the compiler checks

Besides syntax and type errors, every compilation runs a **static analysis** of the conditions. It produces
diagnostics (`Pattern::diagnostics()`, `algex --check`), never errors: the pattern stays usable.

```text
$ algex 'a{n}b{m}a{p}' --where 'p == n + m and p < n' --check
Warning in the condition at position 0: `p == n + m` and `p < n` contradict each other (m is a natural number): no text can match
  p == n + m and p < n
  ^
```

| Warning or note | Example |
|---|---|
| conditions that contradict each other — on every path, or only inside one alternative | `n > 3 and n < 2`, `2*n == 2*m + 1`, `(?<n>\d+)(?{ n < 0 })` |
| a variable that is not known on every path, or that nothing measures | `(a{n}\|b{m})(?{ n > 1 })`, `a{n,m}` alone |
| a value used before it can be read | `\k{w}(?<w>a)`, `(?:(?<n[]>\d+):.{n+m},)*b{m}` |
| a condition that always holds (note) | `n >= 0`, or `n > 0` after `n >= 1` |

The arithmetic part works on the **affine** conditions (`==`, `<`, `<=`… between sums of multiples of variables)
together with the quantifier counts and the fact that counts are natural numbers. It eliminates the equalities
(with the gcd test that proves `2n = 2m + 1` impossible), then the variables one by one (Fourier–Motzkin, with the
bounds rounded to integers). Every "no text can match" is a **proof**, and the warning names a minimal set of
conditions that contradict each other; non-linear conditions (`n*m == 12`, `isPrime(n)`, texts, lists) are left
out, so the analysis can miss a problem but does not invent one.

---

## C++ API

```cpp
#include "Algex/Algex.hpp"

auto pattern = Algex::Pattern::compile("a{n}b{m}a{p}", "p == n + m");
if (!pattern) {
    std::println("{}", pattern.error().describe("a{n}b{m}a{p}", "p == n + m"));
    return;
}

if (auto match = pattern->matchWhole("aaabbbaaaaaa")) {
    std::println("n = {}", *match->variable("n"));               // 3
}

auto mirrored = Algex::Pattern::compile(R"((?<w>[a-z]+)=(?<n>\d+))", "len(w) == n");
if (auto match = mirrored->matchWhole("abc=3")) {
    std::println("{}", *match->textVariable("w"));              // abc
    for (const Algex::VariableValue& variable : match->variables()) {
        std::println("{}", variable.describe());                 // w = "abc", then n = 3
    }
}

auto blocks = Algex::Pattern::compile("(?:a{c[]}b)*", "sum(c) == 5");
const std::vector<Algex::Integer>* counts = blocks->matchWhole("aabaaab")->integerListVariable("c");   // {2, 3}

for (const Algex::Match& match : pattern->findAll(text)) { /* match.text(), match.group("name"), … */ }

std::println("{}", pattern->explain("aaabbbaaaa").toText());     // readable diagnosis
auto examples = pattern->generateExamples({.count = 10, .maximumLength = 24});
auto counterExamples = pattern->generateCounterExamples({.count = 10});

pattern->matchesWhole(hostileInput, Algex::MatchLimits{.maximumBacktracks = 1'000'000});   // throws MatchBudgetExceeded
```

- `Pattern` is immutable and costs a `shared_ptr` to copy; it can be shared between threads.
- The execution machine is reused per thread: once warm, `matchesWhole` and `containsMatch` allocate nothing (only
  the returned `Match` objects do).
- A `Match` refers to the matched text (`std::string_view`): keep the text alive while you use it. Its variables
  are copies: `VariableValue::value` is a `std::variant<Integer, std::string, std::vector<Integer>,
  std::vector<std::string>>`.
- Compile errors are values (`std::expected<Pattern, CompileError>`) with a position and a message.

---

## Python (`export/PYTHON`)

A [nanobind](https://github.com/wjakob/nanobind) module with the shape of `re`, typed (`.pyi` stubs, `py.typed`):

```python
import algex

netstring = algex.compile(r"(?<n>\d+):(?<data>.{n}),")
match = netstring.search("xx 3:abc,5:hello,")
match.span(), match["data"], match.variables         # (3, 9) 'abc' {'n': 3}
[m["data"] for m in netstring.finditer("3:abc,5:hello,")]

addition = algex.compile(r"(?<a>\d+)\+(?<b>\d+)=(?<c>\d+)", where="c == a + b")
addition.matches("12+30=42")                         # True: whole text, faster than fullmatch
print(addition.explain("12+30=43"))                  # the same report as algex --explain
addition.examples(5), addition.counter_examples(5)
algex.compile("(?:a{c[]}b)*", "sum(c) == 5").fullmatch("aabaaab").variables   # {'c': [2, 3]}

try:
    algex.compile("a{n}", "n >")
except algex.CompileError as error:                  # a ValueError: error.msg, error.pos, error.source
    print(error)                                     # the message with a caret under the position
```

- `compile(pattern, where="", *, ignore_case, multiline, dot_all, verbose)`; a `Pattern` has `fullmatch`, `search`
  (with `pos`), `finditer`, `matches`, `contains`, `explain`, `examples`, `counter_examples`, `disassemble`,
  `groups`, `groupindex`, `variables` and `diagnostics` (the warnings of section 7). Every matching method takes
  `max_backtracks=` and raises `BudgetExceeded` beyond it.
- A `Match` has `group` (by index or name, several at once), `[]`, `groups`, `groupdict`, `start`, `end`, `span`,
  `string`, `re` and `variables`: `int`, `str`, `list[int]` or `list[str]`, as typed by the pattern.
- `str` and `bytes` texts are accepted and the results follow the type of the text. Matching reads bytes (UTF-8 for a
  `str`); positions are given in characters, so `text[m.start():m.end()] == m.group()` holds.
- Patterns are immutable, can be pickled and shared between threads: matching releases the GIL on texts of 4 KiB and
  more.

`make python` builds the package in `.build/linux/python/algex` (`PYTHONPATH=.build/linux/python python3`), and
`pip install ./export/PYTHON` installs it (scikit-build-core + CMake ≥ 3.30, which pip fetches if needed; the compiler
must handle C++23 at least: `CXX=g++-14 pip install ./export/PYTHON`). From Python 3.12 on, the module uses the
stable ABI (`_algex.abi3.so`): one build serves every later CPython. Each release attaches wheels built and tested by
cibuildwheel (see below), and pip picks the right one, without a compiler:

```sh
pip install algex                                    # from PyPI, once publishing is set up (see Publishing)
pip install algex --find-links https://github.com/ITGourmand/Algex/releases/expanded_assets/v1.1.0
```

## WebAssembly and the playground (`export/WEB`)

`make web` compiles the library with Emscripten (≥ 4.0, with `-fwasm-exceptions`) into `.build/web/bin`:

| File | What it is |
|---|---|
| `algex.mjs`, `algex-api.mjs`, `algex-core.mjs`, `algex.d.mts`, `package.json` | the npm package: the WebAssembly is embedded in `algex-core.mjs`, so nothing has to be served beside it |
| `index.html`, `playground.css`, `playground.mjs` | the playground, to serve over HTTP |
| `algex-playground.html` | the same playground in one file, modules and WebAssembly inlined: it opens from the disk, without a server |

```sh
make web && python3 -m http.server -d .build/web/bin    # then open http://localhost:8000
npm install ./.build/web/bin                             # or the algex-*.tgz attached to a release
npm install algex                                        # from npm, once publishing is set up (see Publishing)
```

The playground highlights the matches and lists their variables, checks a text line by line with the explanation of
each failure, generates examples and counter-examples, shows the compiled program and the warnings of the analysis,
and keeps the whole state in the address so that a link reproduces it. Each final release puts its single-file
playground on GitHub Pages: <https://itgourmand.github.io/Algex/>.

```js
import { loadAlgex, AlgexCompileError } from './algex.mjs';

const algex = await loadAlgex();
const pattern = algex.compile(String.raw`(?<n>\d+):(?<data>.{n}),`);
const match = pattern.search('xx 3:abc,5:hello,');
match.index, match[0], match.groups.data, match.variables.n;    // 3 '3:abc,' 'abc' 3
pattern.findAll('3:abc,5:hello,').length;                     // 2; also matchWhole, test, testWhole, explain, examples
pattern.dispose();                                             // or let the garbage collector release it
```

Matches look like those of `RegExp.prototype.exec` (an array with `index`, `groups`, `indices`), plus `end` and
`variables`; positions are UTF-16 indices, as everywhere in JavaScript. Integers beyond 2⁵³ come back as `BigInt`.

---

## How it works

```text
pattern ─▶ PatternParser ─▶ tree ─▶ ProgramCompiler ─▶ Program (bytecode) ─▶ BacktrackingMachine ─▶ Match
condition ─▶ ExpressionParser ─▶ CompiledExpression (stack) + AffineForm ─▶ ConstraintCatalog ─▶ VariableBindings
                                  tree ─▶ Nfa (forward, reverse) ─▶ LazyDfa ─▶ verdicts and match starts
                                                        annotated tree ─▶ ExampleGenerator, StaticAnalysis
                                                       failure journal ─▶ Explanation
```

| File | Role |
|---|---|
| `Base.hpp`, `Version` | shared types, options, limits; library version |
| `ByteSet` | set of 256 bytes (four 64-bit words), readable description |
| `ExpressionSyntax` | parser of expressions (integers, conditions, texts), function signatures |
| `ExpressionTypeChecker` | typing of every expression once the kind of each variable is known |
| `CompiledExpression` | expression compiled to a stack program, short-circuit, checked arithmetic; an integer-only stack when no text is involved |
| `Arithmetic` | checked operations, division and modulo rounding towards −∞, power, Miller-Rabin |
| `AffineForm` | `Σ aᵢ·xᵢ + b` form of an equality, to solve for the last unknown |
| `PatternSyntax` | parser of the pattern (regex + extensions), error messages with positions |
| `VariableTable`, `ConstraintCatalog` | count, captured and hidden variables, constraints and their dependency index |
| `VariableBindings` | integer and text values, constraint activation, propagation, undo journal |
| `ProgramCompiler` | bytecode generation, analyses (lengths, first bytes, prefix), safe rewrites |
| `Program` | instruction set, disassembler |
| `BacktrackingMachine` | iterative execution (no C++ recursion), choice points, call frames, memoization, choice between engine and automaton |
| `ContextualMemo` | failure memo for states inside loops: (instruction, position, loop counters, progress bits) |
| `Nfa` | Thompson automaton of the pattern, forward and reversed; exact for a pure regex, a relaxed superset otherwise |
| `LazyDfa` | deterministic automaton built on demand from the NFA (byte classes, bounded cache) |
| `Match`, `Pattern` | public API |
| `TextOffsets` | byte offsets ↔ code points or UTF-16 indices, for the Python and JavaScript APIs |
| `Explanation` | diagnosis of the furthest failure |
| `StaticAnalysis` | integer feasibility (gcd test, Fourier–Motzkin with rounding), compile-time diagnostics |
| `ExampleGenerator` | enumeration by increasing length, verified by the engine |

The optimizations that matter:

1. **Propagation of equalities.** `p == n + m` is stored as `n + m − p = 0`. As soon as one unknown is left, its
   value is computed and bound: `a{p}` becomes an exact count, with no trial. Quantifiers with an expression
   (`b{2*n+1}`) use the same mechanism in both directions. An equality `x == expression` that is not affine
   (`c == a * b`, `b == reverse(a)`) is also a definition of `x`, used once the expression can be computed.
2. **Compact repetitions.** `x{…}` over a byte or a class (`RepeatByteSet`) and `(abc){…}` (`RepeatLiteral`)
   measure the whole run at once and set **a single** choice point that enumerates the counts. Run lengths are
   cached during the call.
3. **Adaptive memoization.** For a pure regex, the state `(instruction, position)` determines the future: after a
   given amount of backtracking, the machine turns on a bit table (and skip lists for greedy repetitions). Inside
   counted loops (`(?:x|y?){1,2}`) and optional parts that can match nothing, the key also holds the loop counters
   (saturated at the minimum when there is no maximum) and one bit per "has this iteration consumed anything yet":
   exactly what decides the future there, so the memo stays exact and these loops no longer explode either.
4. **Lazy DFA.** The pattern is also compiled into a Thompson NFA, from which a DFA is built on demand (states are
   NFA state sets, transitions are cached per class of equivalent bytes, the cache is bounded and cleared when
   full). For a pure regex the automaton is **exact**: `matchesWhole` and `containsMatch` are decided in one pass,
   without backtracking; `findFirst`/`findAll` run the reversed automaton once over the text to mark every position
   where a match starts, then the engine only runs at those positions, each of which succeeds. For an algebraic
   pattern the automaton is a **skeleton** — counts become `*`, conditions and lookarounds disappear, `\k{…}` and
   backreferences accept anything — a superset of the language: it rejects lines that cannot match before the
   engine starts. The machine uses the automaton from the start for pure patterns with loops over choices
   (`(a+)+b`, `(a|aa)*`), and switches to it during a call as soon as the engine spends more than two steps per
   byte; simple searches (a literal prefix, `\d+`) stay on the engine and its `memchr`/`find` prefilters, which
   are faster there.
5. **Safe rewrite.** `(X*)*` is compiled as `(X+)*` (same results and captures in ECMAScript), which removes the
   progress check and makes the loop memoizable.
6. **Search prefilters.** Literal prefix (`find`), single first byte (`memchr`), set of first bytes, minimum length,
   anchoring at the start of the text.
7. **No allocation once warm**: `thread_local` machine (with its DFA caches), reused stacks and journals; the NFAs
   are built on first use, once per pattern, and shared between threads.

---

## Tests and quality

- `tests/RegexConformanceTests.cpp` + `tests/data/RegexConformance.tsv`: 122 reference regex behaviours.
- `tests/DifferentialTests.cpp`:
  - 18,000 comparisons with a frozen corpus produced by **V8** (the ECMAScript engine of Node), regenerated with
    `node tests/tools/GenerateEcmaScriptCorpus.mjs > tests/data/EcmaScriptCorpus.tsv`; the environment variable
    `ALGEX_ECMASCRIPT_CORPUS` points the test at another corpus;
  - random algebraic patterns compared with an independent **brute force**.
- `tests/RobustnessTests.cpp`: random syntax never crashes, and `explain` always agrees with `matchesWhole`.
- `tests/CaptureTests.cpp`: captured numbers and texts, `\k{…}`, deductions, typing errors, generation.
- `tests/ListAndRecursionTests.cpp`: lists `[]`, aggregates, recursion, capture restoration, left recursion, depth.
- `tests/StaticAnalysisTests.cpp`: the integer solver, each kind of diagnostic, and ordinary patterns that must stay
  silent. A fuzzer also checked thousands of "no text can match" warnings against the engine (none was false).
- `tests/tools/differential/CompareWithPcre2.py`: random recursive patterns compared with **PCRE2** (its comments
  explain how to run it); every bug it found is now a regression test.
- `tests/AutomatonTests.cpp`: exact and relaxed automata, match starts, size limits, the switch to the automaton.
  `make VARIANT=always-dfa test` (automaton on every call) and `make VARIANT=eager-memo test` (memo from the first
  backtrack) run the whole suite with those code paths forced: both pass it, V8 corpora included, which is how the
  automaton and the loop memo were validated; the CI runs them on every push.
- `tests/TextOffsetsTests.cpp`: conversions between byte offsets, code points and UTF-16 indices.
- `export/PYTHON/tests` (pytest) and `export/WEB/tests` (`node --test`): the two APIs, typed values, offsets on
  accented texts and emoji, errors, budgets, pickling and threads (Python), memory growth and release, the npm
  manifest and the single-file playground (WebAssembly).
- Unit tests of expressions, algebra, explanations, generation and the performance guards.
- The project builds without any warning under `-Wall -Wextra -Wpedantic -Werror` and passes ASan/UBSan.

`std::regex` of libstdc++ is not used as a reference: it departs from the ECMAScript standard on loops whose body can
match the empty string.

---

## Known limits and leads

- **UTF-8**: the text is bytes; `.` and `{n}` count bytes. The Python and JavaScript APIs convert positions to
  characters, but `.` still matches one byte of an accented letter.
- **Python wheels**: Linux wheels are required for a release; macOS (Apple Clang) and Windows (clang-cl) ones are
  attached only when cibuildwheel managed to build and test them. No source distribution is published: the package
  builds from the repository (`pip install ./export/PYTHON`), whose C++ sources live outside `export/PYTHON`.
- **Lookbehind** of variable length is not supported.
- The automaton does not handle anchors inside the pattern, lookarounds or atomic groups exactly: for those, it is
  only a prefilter and the engine decides (with its memo, in polynomial time for a pure regex).
- A DFA can need exponentially many states (`(a|b)*a(a|b){14}`): the cache is then cleared, and after too many
  clearings in one call the engine takes over.
- An algebraic pattern **that fails** with a non-linear condition can take quadratic work;
  `MatchLimits::maximumBacktracks` bounds that cost.

## License

[MIT](LICENSE): use, copy, modify, publish, distribute, sublicense and sell, provided the copyright and license notice
stay with the copies.
