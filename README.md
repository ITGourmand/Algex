# Algex — algebraic regular expressions (C++26)

Algex keeps the syntax of regular expressions and adds **integer variables** on repetition counts, plus **algebraic
conditions** on those variables. A classic regex is still valid; an Algex pattern can also describe what no regex can:

```text
a{n}b{n}c{n}                       aⁿbⁿcⁿ (neither regular nor context-free)
a{n}b{m}a{p}  where  p == n + m    the last block is as long as the first two together
((\w+,){c}\w+\n){r}                a CSV whose lines all have the same number of columns
.{n}(?{ isPrime(n) })              texts whose length is a prime number
x{n,2*n}y{n}                       between n and 2n "x", then exactly n "y"
```

On top of matching, Algex **explains failures**, **generates examples** and **counter-examples**, and ships an
`algex` command that works like `grep`.

---

## Getting started

```sh
direnv allow            # or: nix develop  (the flake provides g++, MinGW, make, gdb)
make linux              # → .build/linux/bin/algex and .build/linux/bin/libAlgex.a
make windows            # → .build/windows/bin/algex.exe (MinGW, static)
make test               # 48 tests, including 18,000 comparisons with the ECMAScript engine of V8
make bench              # benchmark against std::regex
make SANITIZE=1 test    # tests under AddressSanitizer + UndefinedBehaviorSanitizer (.build/linux-sanitize)
```

`make` without a target builds Linux then Windows, like the original template. Header dependencies are tracked
(`-MMD -MP`): editing a `.hpp` recompiles exactly what needs it. The version comes from the `VERSION` file
(`algex --version`).

### The `algex` command

```sh
algex 'a{n}b{m}a{p}' --where 'p == n + m' -x words.txt     # whole lines that satisfy the condition
algex '^(\w+,){c}\w+$' -V data.csv                          # print c for every line
algex 'a{n}b{n}c{n}' --explain aaabbcc                      # why it does not match
algex 'x{n}y{2*n}' -g 5                                     # 5 examples
algex 'a{n}b{n}' -G 4                                       # 4 counter-examples, with the reason
algex '(a|bc)*d' --disassemble                              # the compiled program
```

```text
$ algex 'a{n}b{m}a{p}' --where 'p == n + m' --explain aaabbbaaaa
✗ "aaabbbaaaa" does not match — blocked at position 6
  aaabbb▸aaaa
  • `a{p}` needs 6 repetitions of 'a', only 4 available here
    with n = 3, m = 3, p = 6 (deduced from `p == n + m`)
```

Options: `-W/--where`, `-x`, `-i`, `-v`, `-o`, `-n`, `-c`, `-V/--show-variables`, `--color`, `-e/--explain`,
`-g/--generate`, `-G/--counter-examples`, `--max-length`, `--seed`, `--budget`, `--disassemble`, `--version`.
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

- variables are **natural numbers** (≥ 0);
- a variable keeps **the same value on every iteration of a loop**: in `((\w+,){c}\w+\n){r}`, `c` is measured on
  the first line and then required on the following ones;
- every variable used in a condition must appear in at least one quantifier.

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

64-bit arithmetic is **checked**: an overflow, a division by zero or a negative exponent makes the condition false
(and `--explain` says so).

**When a condition applies.** A condition on a mandatory path of the pattern (outside any alternative or optional
part) is active **from the start**: that is what lets Algex deduce `p` as soon as `n` and `m` are known. A condition
inside an alternative or an optional part only applies when the engine goes through it:

```text
(a{n}(?{ n > 1 })|b{m})     "b" matches: the condition is not on the path taken
(a{n}|b{m})(?{ n > 1 })     "b" does not match: n was never measured
```

### 4. Deliberate differences with classic regexes

- `a{n}` is a literal in PCRE; here it is a variable. A literal brace is written `\{`, and a lone brace is an
  **explicit error** instead of a silent literal.
- `$` means "end of the text" (not "before a final `\n`"); use `\Z` for the latter.
- A backreference to a group that did not participate fails (as in PCRE, unlike JavaScript).
- An empty iteration of a loop is rejected once the minimum is reached, as in ECMAScript.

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

for (const Algex::Match& match : pattern->findAll(text)) { /* match.text(), match.group("name"), … */ }

std::println("{}", pattern->explain("aaabbbaaaa").toText());     // readable diagnosis
auto examples = pattern->generateExamples({.count = 10, .maximumLength = 24});
auto counterExamples = pattern->generateCounterExamples({.count = 10});

pattern->matchesWhole(hostileInput, Algex::MatchLimits{.maximumBacktracks = 1'000'000});   // throws MatchBudgetExceeded
```

- `Pattern` is immutable and costs a `shared_ptr` to copy; it can be shared between threads.
- The execution machine is reused per thread: once warm, `matchesWhole` and `containsMatch` allocate nothing (only
  the returned `Match` objects do).
- A `Match` refers to the matched text (`std::string_view`): keep the text alive while you use it.
- Compile errors are values (`std::expected<Pattern, CompileError>`) with a position and a message.

---

## How it works

```text
pattern ─▶ PatternParser ─▶ tree ─▶ ProgramCompiler ─▶ Program (bytecode) ─▶ BacktrackingMachine ─▶ Match
condition ─▶ ExpressionParser ─▶ CompiledExpression (stack) + AffineForm ─▶ ConstraintCatalog ─▶ VariableBindings
                                                        annotated tree ─▶ ExampleGenerator
                                                       failure journal ─▶ Explanation
```

| File | Role |
|---|---|
| `Base.hpp`, `Version` | shared types, options, limits; library version |
| `ByteSet` | set of 256 bytes (four 64-bit words), readable description |
| `ExpressionSyntax` | parser of integer expressions and conditions, integer / boolean typing |
| `CompiledExpression` | expression compiled to a stack program, short-circuit, checked arithmetic |
| `Arithmetic` | checked operations, division and modulo rounding towards −∞, power, Miller-Rabin |
| `AffineForm` | `Σ aᵢ·xᵢ + b` form of an equality, to solve for the last unknown |
| `PatternSyntax` | parser of the pattern (regex + extensions), error messages with positions |
| `VariableTable`, `ConstraintCatalog` | named and hidden variables, constraints and their dependency index |
| `VariableBindings` | bound values, constraint activation, propagation, undo journal |
| `ProgramCompiler` | bytecode generation, analyses (lengths, first bytes, prefix), safe rewrites |
| `Program` | instruction set, disassembler |
| `BacktrackingMachine` | iterative execution (no recursion), choice points, memoization |
| `Match`, `Pattern` | public API |
| `Explanation` | diagnosis of the furthest failure |
| `ExampleGenerator` | enumeration by increasing length, verified by the engine |

The optimizations that matter:

1. **Propagation of affine equalities.** `p == n + m` is stored as `n + m − p = 0`. As soon as one unknown is
   left, its value is computed and bound: `a{p}` becomes an exact count, with no trial. Quantifiers with an
   expression (`b{2*n+1}`) use the same mechanism in both directions.
2. **Compact repetitions.** `x{…}` over a byte or a class (`RepeatByteSet`) and `(abc){…}` (`RepeatLiteral`)
   measure the whole run at once and set **a single** choice point that enumerates the counts. Run lengths are
   cached during the call.
3. **Adaptive memoization.** For a pure regex, the state `(instruction, position)` determines the future: after a
   given amount of backtracking, the machine turns on a bit table (and skip lists for greedy repetitions). The
   classic catastrophic patterns become linear.
4. **Safe rewrite.** `(X*)*` is compiled as `(X+)*` (same results and captures in ECMAScript), which removes the
   progress check and makes the loop memoizable.
5. **Search prefilters.** Literal prefix (`find`), single first byte (`memchr`), set of first bytes, minimum length,
   anchoring at the start of the text.
6. **No allocation once warm**: `thread_local` machine, reused stacks and journals.

---

## Tests and quality

- `tests/RegexConformanceTests.cpp` + `tests/data/RegexConformance.tsv`: 122 reference regex behaviours.
- `tests/DifferentialTests.cpp`:
  - 18,000 comparisons with a frozen corpus produced by **V8** (the ECMAScript engine of Node), regenerated with
    `node tests/tools/GenerateEcmaScriptCorpus.mjs > tests/data/EcmaScriptCorpus.tsv`; the environment variable
    `ALGEX_ECMASCRIPT_CORPUS` points the test at another corpus;
  - random algebraic patterns compared with an independent **brute force**.
- `tests/RobustnessTests.cpp`: random syntax never crashes, and `explain` always agrees with `matchesWhole`.
- Unit tests of expressions, algebra, explanations, generation and the performance guards.
- The project builds without any warning under `-Wall -Wextra -Wpedantic -Werror` and passes ASan/UBSan.

`std::regex` of libstdc++ is not used as a reference: it departs from the ECMAScript standard on loops whose body can
match the empty string.

---

## Known limits and leads

- **UTF-8**: the text is bytes; `.` and `{n}` count bytes.
- **Per-iteration variables** (`{c[]}` with `sum(c)`, `max(c)`…): not implemented, the value is shared.
- **Numeric captures** (`(?<n:int>\d+):.{n},` for netstrings, bencode, TLV): the most promising next step.
- **Lookbehind** of variable length is not supported.
- An algebraic pattern **that fails** with a non-linear condition can take quadratic work;
  `MatchLimits::maximumBacktracks` bounds that cost.
