# Algex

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
the browser.

## Try it

The [playground](https://itgourmand.github.io/Algex/) runs Algex in your browser: it highlights the matches and their
variables, explains each failure line by line, generates examples and counter-examples, and shows the compiled
program. A link reproduces what you typed.

## Install

| For | Get it |
|---|---|
| Command line | `algex` for Linux (fully static, x86-64 and ARM64), macOS and Windows, in the [releases](https://github.com/ITGourmand/Algex/releases) |
| Python 3.9+ | `pip install algex`: wheels for Linux, macOS, Windows and Pyodide, or the source |
| JavaScript | `npm install algex` (browsers and Node.js 18+) |
| C++26 | `libAlgex.a` and `include/Algex/` in the releases, or [build from source](building.md) |

## Documentation

| Page | What it covers |
|---|---|
| [Syntax](syntax.md) | classic regexes, algebraic quantifiers, conditions, captured variables, lists and recursion, the Unicode mode, what the compiler checks |
| [The algex command](command-line.md) | the `grep`-like command: options, explanations, examples, exit status |
| [Python](python.md) | the `re`-shaped module, its types and its wheels |
| [JavaScript and WebAssembly](javascript.md) | the npm package and the playground |
| [C++ API](cpp.md) | `Algex::Pattern`, matches, variables, limits |
| [Building from source](building.md) | `make`, the Nix toolchain, VS Code |
| [How it works](internals.md) | the engine, its automata and memo, the tests |
| [Continuous integration and releases](releasing.md) | workflows, versions, publishing |
| [Known limits and leads](limits.md) | what Algex does not do (yet) |
