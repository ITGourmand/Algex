# Algex

[![CI](https://github.com/ITGourmand/Algex/actions/workflows/ci.yml/badge.svg)](https://github.com/ITGourmand/Algex/actions/workflows/ci.yml)

Regular expressions with rules that call one another and repetitions that are counted. A C++23 library without
dependencies, also usable from Python and JavaScript.

**[Try it in your browser](https://itgourmand.github.io/Algex/)**

| Rule | Expression | Condition | Matches |
|---|---|---|---|
| `S` | `\(<S>\)<S>\|()` | | balanced parentheses |
| `ABC` | `a{n}b{n}c{n}` | | three blocks of the same length |
| `SUM` | `a{n}b{m}a{p}` | `p == n + m` | a block as long as the two before it |

A pattern tells whether a whole text matches, explains why, and gives texts that match. It does not search inside a text, and
it captures nothing.

## Example

```cpp
#include "Algex/Algex.hpp"

#include <print>

int main()
{
    // A report: comments, and lines with a progress bar of exactly ten signs.
    Algex::Rule word("Word", R"(\w+)");
    Algex::Rule bar("Bar", R"(\[={n}-{m}\])", "n + m == 10");
    Algex::Rule comment("Comment", R"(#[^\n]*\n)");
    Algex::Rules line("Line", R"(<Word>: <Bar>\n)", word, bar);
    Algex::Rules report("Report", "(<Line>|<Comment>)*", line, comment);

    const auto pattern = Algex::Pattern::compile(report);
    if (!pattern) {
        std::print("{}", pattern.error());
        return 1;
    }
    std::println("{}", pattern->accepts("# build status\ncpu: [=======---]\n"));
    std::print("{}", pattern->explain("ram: [=====----]\n"));
}
```

```
true
refused at line 1, column 17: `\n` cannot come here
    ram: [=====----]
                    ^
    Bar from column 6 read "[=====----]" with n = 5, m = 4: n + m == 10 does not hold
```

## Installing

- **C++**: add `include/` to the include path and `include/Algex/*.cpp` to the sources of your program. GCC 14, Clang 18 with
  libc++, or later.
- **Python** 3.10 or later: `pip install algex`
- **JavaScript**, in a browser or with Node 20 or later: `npm install algex`

## Using it

A `Rule` is a name, an expression, and a condition if there is something to ask. A `Rules` is a rule that calls others, written
`<Name>` in its expression. `Pattern::compile` takes one of them, or just an expression, and returns the pattern or the errors.

| `Pattern` | Gives |
|---|---|
| `accepts(text)` | whether the whole text matches |
| `explain(text)` | why it matches, rule by rule, or where it stops and what was expected |
| `generate(count, seed)` | texts that match: the first ones, or some drawn at random when a seed is given |
| `warnings()` | what looks like a mistake |
| `show()` | the rules, as a tree |

| Written | Matches |
|---|---|
| `abc` `.` `[a-z0-9_]` `[^"]` | characters, any character, one of a set, one outside a set |
| `\d` `\w` `\s` `\n` `\u{E9}` `\.` | the usual classes and escapes |
| `x\|y` `(x)` `()` | a choice, a group, the empty text |
| `x*` `x+` `x?` `x{3}` `x{2,4}` | repetitions |
| `x{n}` `x{2*n+1}` `x{n,m}` | repetitions counted by variables |
| `<Name>` | whatever the rule `Name` matches |

A condition compares linear terms: `p == n + m`, `0 < n <= m`, `n % 3 == 1 and not (m < n or m == 7)`.

[The guide](https://github.com/ITGourmand/Algex/blob/main/docs/guide.md) has the details.

## Python and JavaScript

```python
from algex import Pattern, Rule, Rules

bar = Rule("Bar", r"\[={n}-{m}\]", "n + m == 10")
line = Rules("Line", "<Word>: <Bar>", Rule("Word", r"\w+"), bar)

pattern = Pattern.compile(line)
pattern.accepts("cpu: [=======---]")    # True
pattern.generate(2, 1)                  # ['Zs2jQu: [===-------]', 'TC7cTFv: [==--------]']
```

```js
import { Pattern, Rule, Rules } from 'algex';

const bar = new Rule('Bar', String.raw`\[={n}-{m}\]`, 'n + m == 10');
const line = new Rules('Line', '<Word>: <Bar>', new Rule('Word', String.raw`\w+`), bar);

const pattern = Pattern.compile(line);
pattern.accepts('cpu: [=======---]');    // true
pattern.generate(2, 1);                  // [ 'Zs2jQu: [===-------]', 'TC7cTFv: [==--------]' ]
```

## Speed

A text is read once, from left to right, and has no greatest length. For ten million characters, on one core at 2.8 GHz:

| Pattern | Time |
|---|---|
| the tokens of a program | 0.04 s |
| JSON | 0.08 s |
| the report above | 0.16 s |
| `E = <E>[-+*/]<E>\|\(<E>\)\|\d+` | 0.06 s |
| `a{n}b{n}c{n}` | 0.04 s |

A short text, such as a date or an address, takes about 0.1 µs.

Rules may be written the way that comes to mind. `List = <List>,<List>|<Item>` is read as fast as `<Item>(,<Item>)*`.
[How it works](https://github.com/ITGourmand/Algex/blob/main/docs/engine.md) tells why, and what takes long.

## Building

```sh
make              # everything that this machine can build, in .build/
make test         # builds, then runs every test
make benchmark    # builds, then measures how fast texts are read
```

`nix develop` provides every tool. Without it, `make` skips the parts whose tools are missing.

## License

[MIT](https://github.com/ITGourmand/Algex/blob/main/LICENSE)
