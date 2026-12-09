# Python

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

- `compile(pattern, where="", *, ignore_case, multiline, dot_all, verbose, unicode)`; a `Pattern` has `fullmatch`, `match`
  and `search` (with `pos`), `finditer` (lazy, with `pos`), `matches`, `contains`, `explain`, `examples`, `counter_examples`, `disassemble`,
  `groups`, `groupindex`, `variables` and `diagnostics` (the warnings of [section 7](syntax.md#7-what-the-compiler-checks)). Every matching method takes
  `max_backtracks=` and raises `BudgetExceeded` beyond it.
- A `Match` has `group` (by index or name, several at once), `[]`, `groups`, `groupdict`, `start`, `end`, `span`,
  `string`, `re` and `variables`: `int`, `str`, `list[int]` or `list[str]`, as typed by the pattern. The integers
  are Python integers of any size (up to 65,536 bits): `c == a + b` holds on numbers of a thousand digits.
- `finditer` continues after an empty match exactly as `re` does: a non-empty match may start where the empty one
  was (`\b|\w+` on `"ab cd"` gives `""`, `"ab"`, `""`…). The JavaScript `matchAll` follows ECMAScript instead.
- `str` and `bytes` texts are accepted and the results follow the type of the text. As with `re`, a `str` pattern
  reads characters ([the Unicode mode](syntax.md#1-the-base-classic-regexes)) and a `bytes` pattern reads bytes;
  `unicode=False` or `unicode=True` chooses explicitly. Positions are given in characters, so
  `text[m.start():m.end()] == m.group()` holds. A `str` may contain lone surrogates (file names decoded with
  `surrogateescape`): no class or `.` matches them, but the rest of the text is searched normally.
- Typed as precisely as `re`: `compile` returns a `Pattern[str]` or a `Pattern[bytes]`, its methods take that type of
  text and return `Match[str]` or `Match[bytes]`, `match.group()` is a `str` and `match["name"]` a `str | Any` (`Any`
  because a group can be absent, as in typeshed's `re`). `export/PYTHON/tests/typing_assertions.py` checks it with
  pyright in the CI.
- Patterns are immutable, can be pickled and shared between threads: matching releases the GIL on texts of 4 KiB and
  more.

`make python` builds the package in `.build/linux/python/algex` (`PYTHONPATH=.build/linux/python python3`), and
`pip install .` at the root of the repository installs it (scikit-build-core + CMake ≥ 3.30, which pip fetches if
needed; the compiler must handle C++23: `CXX=g++-14 pip install .`). From Python 3.12 on, the module uses the stable
ABI (`_algex.abi3.so`): one build serves every later CPython. Each release publishes, on PyPI and in its assets:

- wheels built and tested by cibuildwheel: Linux (glibc and musl, x86-64 and ARM64), macOS (Apple silicon and Intel),
  Windows (x86-64 and ARM64), and Pyodide for Python in the browser;
- the source distribution, which pip builds wherever no wheel fits (GCC 14, Clang 19, Apple Clang 16 or clang-cl).

```sh
pip install algex
pip install algex --find-links https://github.com/ITGourmand/Algex/releases/expanded_assets/v1.2.0
```

The second line takes the files of one release, without PyPI ([Publishing](releasing.md#publishing) says how PyPI
is set up).
