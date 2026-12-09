# How it works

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
| `Unicode`, `UnicodeTables` | UTF-8 decoding, sorted code point sets, case orbits and general categories (generated from Unicode 15.1, about 20 KB), the matcher of a code point class |
| `LiteralScanner` | search of a literal from its rarest byte (both cases when the literal ignores case), with a cursor kept across calls |
| `ExpressionSyntax` | parser of expressions (integers, conditions, texts), function signatures |
| `ExpressionTypeChecker` | typing of every expression once the kind of each variable is known |
| `BigInteger` | exact integer up to 65,536 bits: an `int64_t` while it fits, 32-bit limbs beyond (schoolbook product, Knuth division, Baillie–PSW primality) |
| `CompiledExpression` | expression compiled to a stack program, short-circuit; run on 64-bit integers first, run again on `BigInteger` when a value or a result leaves 64 bits; an integer-only stack when no text is involved |
| `Arithmetic` | checked operations, division and modulo rounding towards −∞, power, Miller-Rabin, on 64-bit and big integers |
| `AffineForm` | `Σ aᵢ·xᵢ + b` form of an equality, to solve for the last unknown |
| `PatternSyntax` | parser of the pattern (regex + extensions), error messages with positions; recursive with small frames, 250 nesting levels at most |
| `VariableTable`, `ConstraintCatalog` | count, captured and hidden variables, constraints and their dependency index |
| `VariableBindings` | integer and text values, list appends and pops, constraint activation, propagation, undo journal |
| `ProgramCompiler` | bytecode generation, analyses (lengths, first bytes, prefix, required literal), safe rewrites |
| `Program` | instruction set, disassembler |
| `BacktrackingMachine` | iterative execution (no C++ recursion), choice points, call frames, memoization, choice between engine and automaton; a long numeric capture is converted once per start and updated digit by digit when backtracking shortens it |
| `ContextualMemo` | failure memo for states inside loops: (instruction, position, loop counters, progress bits) |
| `Nfa` | Thompson automaton of the pattern, forward and reversed; exact for a pure regex, a relaxed superset otherwise; a code point class becomes a minimal UTF-8 automaton |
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
   (`c == a * b`, `b == reverse(a)`) is also a definition of `x`, used once the expression can be computed. A
   condition that leaves a single unknown from the start (`n == 3`) is settled before each attempt.
2. **Compact repetitions.** `x{…}` over a byte or a class (`RepeatByteSet`), over a class of characters
   (`RepeatCodePointSet`) and `(abc){…}` (`RepeatLiteral`) measure the whole run at once and set **a single**
   choice point that enumerates the counts; a run of characters keeps a byte cursor and gives back one whole
   character at a time. Run lengths are cached during the call. When what follows the run cannot start with a
   byte the run contains (`(\S+) \1`, `\w+@`), the compiler makes the run possessive, as PCRE does: shorter runs
   could only fail.
3. **Adaptive memoization.** For a pure regex, the state `(instruction, position)` determines the future: after a
   given amount of backtracking, the machine turns on a bit table (and skip lists for greedy repetitions). Inside
   counted loops (`(?:x|y?){1,2}`) and optional parts that can match nothing, the key also holds the loop counters
   (saturated at the minimum when there is no maximum) and one bit per "has this iteration consumed anything yet":
   exactly what decides the future there, so the memo stays exact and these loops no longer explode either.
4. **Lazy DFA, first on long texts.** The pattern is also compiled into a Thompson NFA, from which a DFA is built
   on demand (states are NFA state sets, transitions are cached per class of equivalent bytes, each entry holds the
   next row offset with an "accepting" and a "dead" bit, the cache is bounded and cleared when full). For a pure
   regex the automaton is **exact**; for an algebraic pattern it is a **skeleton** — counts become `*`, conditions
   and lookarounds disappear, `\k{…}` and backreferences accept anything — a superset that the engine confirms.
   On a text of 256 bytes or more whose matches cannot be located by `memchr`/`find`:
   - a single search runs the forward automaton up to the earliest end of a match (or the end of the text: no
     match, decided in one pass); when the length of a match is bounded, the reversed automaton then marks the
     possible starts in that window only, and the engine runs there;
   - `findAll`, `finditer` and `findEach` find their first match that way, then continue on the engine, which
     is cheapest when matches are dense; if it spends more than two steps per byte over the enumeration, the
     reversed automaton marks every position where a match starts in the rest of the text, and the engine only
     runs at those positions.
   Shorter texts, literal prefixes and small sets of first bytes stay on the engine; it switches to the automaton
   during a search, or for the rest of a `findAll`, under the same two-steps-per-byte rule. A code point
   class becomes a minimal UTF-8 automaton (a trie whose identical subtrees are shared: about 300 states for `\w`,
   cached per thread) whose states test byte ranges.
5. **Safe rewrite.** `(X*)*` is compiled as `(X+)*` (same results and captures in ECMAScript), which removes the
   progress check and makes the loop memoizable.
6. **Search prefilters.** Literal prefix, single first byte (`memchr`), two or three first bytes (one `memchr` per
   byte, positions remembered), set of first bytes, minimum length, anchoring at the start of the text, and a
   **required literal**: the rarest string every match contains, wherever it is (`@` rather than `.com` in
   `\w+@\w+\.com`, `oobar` in `(?:foo|goo)bar`, the text of a positive lookahead, ignoring case when the pattern
   does); a text without it is rejected before any matching. Literals are searched from their rarest byte.
7. **Inner literal.** When a literal inside the pattern cannot appear in what precedes it (`@` after `\w+`), the
   search jumps from one occurrence of the literal to the next, runs the reversed automaton of the part before it
   back to the previous occurrence to find the possible starts, and runs the engine there; every match starting
   before that occurrence must use it, so nothing is skipped. On 8 MB of words with an address every 1,000 bytes,
   `\w+@\w+\.com` takes 2.4 ms (Python's `re`: 167 ms).
8. **Unicode without a detour.** A class of characters is one instruction (`MatchCodePointSet`): a bit table for
   ASCII and for the two-byte characters, a binary search in the ranges beyond; `\b` decodes the characters around
   it. The Unicode mode, the default, costs about as much as the bytes mode.
9. **No allocation once warm**: `thread_local` machine (with its DFA caches), reused stacks and journals, no undo
   journal while no choice point is pending; a `Match` holds its own span, so only its groups take memory (one
   block of the exact size). The NFAs are built on first use, once per pattern, and shared between threads.
10. **Idle iterations.** A loop that still owes iterations runs them even when they match nothing, and a count read
    in the text can owe billions (`(?<n>\d+):(?:x?){n}`). At the end of an owed iteration that consumed nothing,
    the loop keeps a witness of what its body can change: the captures of its groups and the mark of the bindings
    journal. If the next iteration ends in that same state, it was *idle*, and so can every following one be.
    - When the idle iteration left no choice point and no other path of the body had completed, the body has a
      single path from that state: all the owed iterations are that same one, and the counter jumps to the minimum.
    - Otherwise the counter jumps so that `(bytes left + variables + conditions + 1) × (groups of the body + 1)`
      iterations remain. An iteration that is not idle consumes, binds a variable, activates a condition, or gives
      a group of the body the only value it can take at this position: no path holds more of them than that
      product, minus one. The paths that put them later are explored in the same order as before, and the paths
      skipped only differ by where their idle iterations stand, so the first success is the same one.
    The second jump needs a body whose outcomes are bounded that way: no list operation, no back-reference, no
    call, and a count that no longer depends on an unknown variable. The witness is tied to its place in the
    search by a serial number kept in an undone register, so backtracking never leaves a stale one. A loop whose
    empty iterations keep changing something stops taking witnesses for a while (16 iterations, then twice as many
    each time, up to 4,096), so that they cost it next to nothing.
11. **The automaton as a last word.** When backtracking reaches the threshold where a pure regex turns its memo on
    and no memo applies (variables, back-references), the automaton — a superset of the matches — runs once: if
    it rejects the whole text, or finds no possible match after the origin of the search, the call ends there.

## Tests and quality

- `tests/RegexConformanceTests.cpp` + `tests/data/RegexConformance.tsv`: 122 reference regex behaviours.
- `tests/DifferentialTests.cpp`:
  - 18,000 comparisons with a frozen corpus produced by **V8** (the ECMAScript engine of Node), regenerated with
    `node tests/tools/GenerateEcmaScriptCorpus.mjs > tests/data/EcmaScriptCorpus.tsv`; the environment variable
    `ALGEX_ECMASCRIPT_CORPUS` points the test at another corpus;
  - random algebraic patterns compared with an independent **brute force**.
- `tests/RobustnessTests.cpp`: random syntax never crashes, and `explain` always agrees with `matchesWhole`, also on
  random push and pop patterns.
- `tests/CaptureTests.cpp`: captured numbers and texts, `\k{…}`, deductions, typing errors, generation.
- `tests/ListAndRecursionTests.cpp`: lists `[]`, aggregates, pops `(?<-c>…)`, recursion, capture restoration, left
  recursion, depth.
- `tests/StaticAnalysisTests.cpp`: the integer solver, each kind of diagnostic, and ordinary patterns that must stay
  silent. A fuzzer also checked thousands of "no text can match" warnings against the engine (none was false).
- `tests/tools/differential/CompareWithPcre2.py`: random recursive patterns compared with **PCRE2** (its comments
  explain how to run it); every bug it found is now a regression test.
- `tests/AutomatonTests.cpp`: exact and relaxed automata, match starts, size limits, the switch to the automaton.
- `tests/StrategyTests.cpp`: on texts of 300 to 2,000 bytes, random patterns (classes, Unicode, lookarounds,
  backreferences, quantifiers of every mode) searched with the automata and literals, then with the engine alone:
  the matches and their groups must be the same; `ALGEX_STRATEGY_ROUNDS` and `ALGEX_STRATEGY_SEED` run it longer.
- `tests/UnicodeTests.cpp`: UTF-8 sequences checked on every code point, case orbits, properties, `\b`, bounded
  lookbehind; the case and category tables were also compared with Python on all 1,112,064 scalar values.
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
