# Python and JavaScript

Both have the classes of the C++ library, under the same names and with the same answers. [syntax.md](syntax.md) holds for the
three languages; this page says what differs.

## The same program

| C++ | Python | JavaScript |
|---|---|---|
| `Rule bar("Bar", "={n}", "n > 1")` | `Rule("Bar", "={n}", "n > 1")` | `new Rule('Bar', '={n}', 'n > 1')` |
| `Rules line("Line", "<Bar>", bar)` | `Rules("Line", "<Bar>", bar)` | `new Rules('Line', '<Bar>', bar)` |
| `Rules line(rule, bar)` | `Rules(rule, bar)` | `new Rules(rule, bar)` |
| `Rule copy = bar` | `Rule(bar)` | `new Rule(bar)` |
| `line.add(a, b)` `line.remove(a, b)` `line.remove("Bar")` | the same | the same |
| `bar.setCondition("n > 2")`, the other getters and setters | the same | the same |
| `Pattern::compile(line)` | `Pattern.compile(line)` | `Pattern.compile(line)` |
| `if (!pattern)` | `if not pattern:` | `if (!pattern.has_value())` |
| `pattern.error()` `pattern->warnings()` | `pattern.error()` `pattern.warnings()` | `pattern.error()` `pattern.warnings()` |
| `pattern->accepts(word)` `explain` `generate` `show` | `pattern.accepts(word)` … | `pattern.accepts(word)` … |
| `std::print("{}", pattern.error())` | `print(pattern.error())` | `` console.log(`${pattern.error()}`) `` |

Expressions are full of backslashes: `R"(\w+)"` is `r"\w+"` in Python and `` String.raw`\w+` `` in JavaScript. Type stubs come
with the Python package, TypeScript types with the JavaScript one.

## What differs

**A refused pattern** is an object whose `error()` is not empty. In Python it is false; in JavaScript, where every object is
true, `has_value()` tells. Asking it about a word raises an exception that holds the errors.

**Exceptions:**

| C++ | Python | JavaScript |
|---|---|---|
| `TooManyReadings` `SolverLimitExceeded` `WordsOutOfReach` | the same, each a `RuntimeError` | the same, each an `Error` |
| `std::overflow_error` | `OverflowError` | `RangeError` |
| `std::bad_alloc` | `MemoryError` | `RangeError` |
| a question to a refused pattern | `ValueError` | `Error` |

**Texts** are strings. A word may also be given as UTF-8 bytes, `bytes` or `Uint8Array`, which saves a conversion for a large
file.

**The span of a diagnostic** counts bytes in C++, characters in Python and UTF-16 units in JavaScript: in each language it
cuts the text where the message says.

**The place of the call** starts a message in C++ and in Python, `report.py:12: error: …`. JavaScript has no standard way to
know it.

**Threads.** In Python, other threads run while `accepts`, `explain` and `generate` work. In a page, a long word blocks the
page unless a worker asks the question.

**Memory.** A WebAssembly module has two gigabytes at most.

## Where they are

| | Python | JavaScript |
|---|---|---|
| Sources | `export/PYTHON`, with nanobind | `export/WEB`, with embind |
| Built by `make` in | `.build/Python/<system>/bin/algex` | `.build/Web/<system>/bin`, an npm package |
| Needs | Python 3.10 | Node 20, or a browser later than 2022 |

Without npm, a page imports `algex.mjs`, with `_algex.mjs` beside it. The demonstration page, `export/WEB/index.html`, does
that:

```sh
make ONLY=web
python3 -m http.server -d .build/Web/linux/bin    # then http://localhost:8000
```

A push to `main` publishes it (`.github/workflows/pages.yml`), once Settings > Pages > Source is set to GitHub Actions.
