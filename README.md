# Algex

[![CI](https://github.com/ITGourmand/Algex/actions/workflows/ci.yml/badge.svg)](https://github.com/ITGourmand/Algex/actions/workflows/ci.yml)

Regular expressions with named rules that call one another, and repetitions whose counts are tied by linear conditions.
A C++23 library without dependencies, also usable from Python and JavaScript.

**[Try it in your browser](https://itgourmand.github.io/Algex/)**

| Rule | Expression | Condition | Matches |
|---|---|---|---|
| `S` | `\(<S>\)<S>\|()` | | balanced parentheses |
| `ABC` | `a{n}b{n}c{n}` | | three blocks of the same length |
| `SUM` | `a{n}b{m}a{p}` | `p == n + m` | a block as long as the two before it |

A pattern answers one question: does the whole word match? It does not search inside a text and it captures nothing. In
return its answer is exact, the library can explain it, and it can list words that match.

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

## Rules and patterns

A `Rule` is a name, an expression and a condition. A `Rules` is a rule that calls others, written `<Name>` in its
expression. It refers to the rules it was given: change one of them, compile again, and the change is there.

`Pattern::compile` takes a `Rules`, a `Rule`, or just an expression and its condition. It returns the pattern or the errors,
which print like those of a compiler:

```
src/main.cpp:12:49: error: expression of rule Lines, column 1: rule Lnie is not defined: Lines was not given a rule of that name
    <Lnie>*
    ^^^^^^
```

| `Pattern` | Gives |
|---|---|
| `accepts(word)` | whether the whole word matches |
| `explain(word)` | why it matches, rule by rule, or where it stops and which condition fails |
| `generate(count, seed)` | words that match: the first ones in order, or words drawn at random when a seed is given |
| `warnings()` | what looks like a mistake, such as `Line` written for `<Line>`, or a rule that no word can match |
| `show()` | the rules, as a tree |

## Notation

| Written | Matches |
|---|---|
| `abc` `.` `[a-z0-9_]` `[^"]` | characters, any character, one of a set, one outside a set |
| `\d` `\w` `\s` `\D` `\W` `\S` | the usual classes, on ASCII |
| `\n` `\t` `\u{E9}` `\.` `\<` | escapes |
| `x\|y` `(x)` `()` | a choice, a group, the empty word |
| `x*` `x+` `x?` `x{3}` `x{2,4}` | repetitions |
| `x{n}` `x{2*n+1}` `x{n,m}` | repetitions counted by variables |
| `<Name>` | whatever the rule `Name` matches |

A condition compares linear terms: `p == n + m`, `0 < n <= m`, `n % 3 == 1 and not (m < n or m == 7)`.

Every character counts, spaces included. What a regular expression has and a pattern does not (`^`, `$`, `(?…)`, lazy
quantifiers, backreferences) is refused with a message that says why. [docs/syntax.md][syntax] has the details.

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

## Installing

- **C++**: add `include/` to the include path and `include/Algex/*.cpp` to the sources of your program. It takes GCC 14,
  Clang 18 with libc++, or later.
- **Python** 3.10 or later: `pip install algex`.
- **JavaScript**, in a browser or with Node 20 or later: `npm install algex`.

Versions 1.x are an earlier prototype, with another syntax.

## Building and testing

```sh
make              # everything that this machine can build, in .build/
make test         # builds, then runs every test
make benchmark    # builds, then measures how fast words are read
```

`nix develop` provides every tool. Without it, `make` skips the parts whose tools are missing. The options are at the top of
the `Makefile`.

## Limits

- A word has no greatest length: ten million characters of plain lines are read in 0.05 s, ten million of JSON in 0.3 s. A
  rule that can read one text in many ways, such as `E = <E>\+<E>|1`, takes a time that grows with the cube of its length.
- When something is too large or too hard, `accepts` throws instead of guessing ([docs/reader.md][reader]).

## Documentation

- [Writing rules][syntax]: the notation, the errors, the warnings
- [Python and JavaScript][bindings]: what differs from C++
- [What a pattern means][semantics]: the five constructions behind the notation
- [What can be decided][theory]: the place of the language, and why it stops there
- [Design decisions][decisions]: the choices, and what they cost
- How it works: [reading a word][reader], [explaining an answer][explanations],
  [finding examples][examples], [solving conditions][solver]

## License

[MIT][license]

[syntax]: https://github.com/ITGourmand/Algex/blob/main/docs/syntax.md
[reader]: https://github.com/ITGourmand/Algex/blob/main/docs/reader.md
[bindings]: https://github.com/ITGourmand/Algex/blob/main/docs/bindings.md
[semantics]: https://github.com/ITGourmand/Algex/blob/main/docs/semantics.md
[theory]: https://github.com/ITGourmand/Algex/blob/main/docs/theory.md
[decisions]: https://github.com/ITGourmand/Algex/blob/main/docs/decisions.md
[explanations]: https://github.com/ITGourmand/Algex/blob/main/docs/explanations.md
[examples]: https://github.com/ITGourmand/Algex/blob/main/docs/examples.md
[solver]: https://github.com/ITGourmand/Algex/blob/main/docs/solver.md
[license]: https://github.com/ITGourmand/Algex/blob/main/LICENSE
