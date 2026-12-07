# Algex — algebraic regular expressions (C++26)

[![CI](https://github.com/ITGourmand/Algex/actions/workflows/ci.yml/badge.svg)](https://github.com/ITGourmand/Algex/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/ITGourmand/Algex)](https://github.com/ITGourmand/Algex/releases)
[![PyPI](https://img.shields.io/pypi/v/algex)](https://pypi.org/project/algex/)
[![npm](https://img.shields.io/npm/v/algex)](https://www.npmjs.com/package/algex)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue)](LICENSE)
[![Playground](https://img.shields.io/badge/playground-online-b5175d)](https://itgourmand.github.io/Algex/)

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
(?:(?<o[]>[(\[{])|(?<c[]>[)\]}])(?{ contains("()[]{}", o + c) })(?<-o>)|[^()\[\]{}])*
                                   with count(o) == 0: (), [] and {} nested correctly, with a stack
```

On top of matching, Algex **explains failures**, **generates examples** and **counter-examples**, and ships an
`algex` command that works like `grep`, a **Python** module and a **WebAssembly** build with a playground that runs in
the browser: [try it](https://itgourmand.github.io/Algex/).

## Install

| For | Get it |
|---|---|
| Command line | `algex` for Linux (fully static, x86-64 and ARM64), macOS and Windows, in the [releases](https://github.com/ITGourmand/Algex/releases) |
| Python 3.9+ | `pip install algex`: wheels for Linux, macOS, Windows and Pyodide, or the source |
| JavaScript | `npm install algex` (browsers and Node.js 18+) |
| C++26 | `libAlgex.a` and `include/Algex/` in the releases, or build from source |

```python
import algex

netstring = algex.compile(r"(?<n>\d+):(?<data>.{n}),")
netstring.search("xx 3:été,").variables              # {'n': 3}
print(algex.compile(r"(?<a>\d+)\+(?<b>\d+)=(?<c>\d+)", where="c == a + b").explain("12+30=43"))
```

## Documentation

The full documentation is online, next to the playground, at
**[itgourmand.github.io/Algex/docs](https://itgourmand.github.io/Algex/docs/)**, and in [`docs/`](docs/):

- [Syntax](docs/syntax.md): classic regexes, algebraic quantifiers, conditions, captured variables, lists and
  recursion, the Unicode mode, what the compiler checks
- [The algex command](docs/command-line.md), [Python](docs/python.md), [JavaScript and WebAssembly](docs/javascript.md)
  and [C++](docs/cpp.md) APIs
- [Building from source](docs/building.md), [How it works](docs/internals.md),
  [Continuous integration and releases](docs/releasing.md), [Known limits and leads](docs/limits.md)

## Building

```sh
nix develop             # or direnv allow: every toolchain (g++, MinGW, Wine, Python, Emscripten, Node)
make                    # Linux, Windows, Python and WebAssembly
make test               # every suite
make docs               # the documentation site, in .build/site/docs
```

See [CONTRIBUTING.md](CONTRIBUTING.md) to propose a change.

## License

[MIT](LICENSE): use, copy, modify, publish, distribute, sublicense and sell, provided the copyright and license notice
stay with the copies.
