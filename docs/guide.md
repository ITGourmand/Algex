# Using Algex

1. [Rules](#1-rules)
2. [Expressions](#2-expressions)
3. [Counts and conditions](#3-counts-and-conditions)
4. [Questions to a pattern](#4-questions-to-a-pattern)
5. [Errors and warnings](#5-errors-and-warnings)
6. [Python and JavaScript](#6-python-and-javascript)
7. [Grammar](#7-grammar)

## 1. Rules

A rule is a name, an expression that says what it matches, and a condition on the variables of the expression, if there is
something to ask.

```cpp
Algex::Rule sum("SUM", "a{n}b{m}a{p}", "p == n + m");
```

This page writes a rule on one line, as `Pattern::show()` prints it: `SUM = a{n}b{m}a{p} where p == n + m`.

**A `Rules` is a rule that calls others**, each of them a `Rule` or another `Rules`. A `Rule` calls no other rule than itself.

```cpp
Algex::Rule word("Word", "[a-z]+");
Algex::Rules line("Line", "<Word>( <Word>)*", word);
```

```
Line = <Word>( <Word>)*
  Word = [a-z]+
```

**`<Name>` is a rule given to this `Rules`, or this `Rules` itself.** Two `Rules` may each have a `Word` of their own. A name is
made of ASCII letters, digits and `_`, and does not start with a digit.

**Rules are referred to, not copied.** Change one with `setName`, `setExpression` or `setCondition`, compile again, and every
`Rules` that calls it follows. A `Rules` keeps its rules alive. `add` and `remove` change what it was given, and close a circle
of rules:

```cpp
Algex::Rules factor("Factor", R"(\(<Sum>\)|\d+)");
Algex::Rules product("Product", R"(<Product>\*<Factor>|<Factor>)", factor);
Algex::Rules sum("Sum", R"(<Sum>\+<Product>|<Product>)", product);
factor.add(sum);
```

A rule may be written the way that comes to mind: `List = <Item>,<List>|<Item>`, `List = <List>,<Item>|<Item>` and
`List = <List>,<List>|<Item>` match the same texts and are read as fast.

## 2. Expressions

Every character stands for itself, spaces included, except `\ . [ ] ( ) | * + ? { } < > ^ $`.

| Written | Matches |
|---|---|
| `abc` | these three characters |
| `.` | any character, line breaks included |
| `[a-z0-9_]` `[^"]` | one character of the set, one character outside it |
| `\d` `\w` `\s` | `[0-9]`, `[A-Za-z0-9_]`, an ASCII space; also inside brackets |
| `\D` `\W` `\S` | any other character |
| `\n` `\r` `\t` `\0` `\u{E9}` | a line feed, a carriage return, a tab, U+0000, the character with this hexadecimal number |
| `\.` `\(` `\<` `\\` … | the punctuation character itself |
| `x\|y` `(x)` `()` | a choice, a group, the empty text |
| `x*` `x+` `x?` | any number of times, at least once, at most once |
| `x{3}` `x{2,}` `x{,4}` `x{2,4}` | exactly 3 times, at least 2, at most 4, from 2 to 4 |
| `x{n}` `x{2*n+1}` `x{n,}` `x{,n}` `x{n,m}` | a number of times given by variables |
| `<Name>` | whatever the rule `Name` matches |

A suffix applies to what stands just before it: `ab*|c` is `(a(b*))|c`. Characters are Unicode characters, not bytes.

What a regular expression has and a pattern does not is refused, so that nothing silently changes its meaning:

| Written | Instead |
|---|---|
| `^a` `a$` | nothing: a pattern always matches the whole text |
| `(?:a)` `(?=a)` `(?i)` | `(a)`; there are no captures, lookaheads or options |
| `a+?` `a*+` `a{2}{3}` | `(a+)?`, `(a{2}){3}`: a suffix cannot follow a suffix |
| `\b` `\1` `\x41` | `\u{41}` for a character |

## 3. Counts and conditions

A variable is a natural number. It takes its value from the repetitions that it counts: in `a{n}b{n}`, both blocks have the
same length. A condition compares linear terms:

```
p == n + m
0 < n <= m
n % 3 == 1 and not (m < n or m == 7)
```

- **Terms**: 64-bit integers, variables, `+`, `-`, `*` by a constant, `%` by a positive constant, parentheses.
- **Comparisons**: `==` `!=` `<` `<=` `>` `>=`, which may be chained.
- **Connectives**: `not`, then `and`, then `or`.

**Variables belong to one call of one rule.** Each line chooses its own `n` in `Lines = <Line>*` with `Line = a{n}b{n};`, so
`ab;aabb;` matches. A part that needs its own variables is a rule of its own.

**`(){q}` declares a variable that counts nothing in the text.** Here the length is a sum of threes and fives:
`Coins = a{n}(){q}(){r} where n == 3*q + 5*r`.

What could be understood in two ways is refused:

| Refused | Because | Write |
|---|---|---|
| `Pairs = (a{n}b{n})*` | one `n` for the whole loop, or one for each turn? | `Pairs = <Pair>*` with `Pair = a{n}b{n}` |
| `A = a{n}\|x where n >= 5` | `n` has no value on the branch `x` | `A = <Long>\|x` with `Long = a{n} where n >= 5` |
| `A = a{n} where m > 0` | `m` counts nothing; it may be a typing mistake | `A = a{n}(){m} where m > 0` |
| two rules named `Word` in one `Rules` | `<Word>` could be either | give them two names, or give them to two `Rules` |

## 4. Questions to a pattern

`Pattern::compile` takes a `Rules`, a `Rule`, or just an expression and its condition. The pattern never changes afterwards.

**`accepts(text)`** tells whether the whole text matches.

**`explain(text)`** tells why, for whoever debugs a pattern. It is slower than `accepts`. When the text matches, each line is a
rule, what it read and its variables:

```
accepted
    Report "# build status\ncpu: [=======---]\n"
      Comment "# build status\n"
      Line "cpu: [=======---]\n"
        Word "cpu"
        Bar "[=======---]" with n = 7, m = 3
```

When it does not, the place is the furthest one that can be read. Then come the conditions that stopped the text and what each
rule expected:

```
refused at line 1, column 17: `=` cannot come here
    cpu: [===========]
                    ^
    Bar from column 6 with n >= 11: n + m == 10 cannot hold
    Bar from column 6 with n = 10, m = 0 expects `]`
```

**`generate(count, seed)`** gives texts that match, all different. The seed 0, the default, gives the first ones, from the
shortest to the longest. Any other seed draws them at random, always the same ones for one seed.

```cpp
const auto address = Algex::Pattern::compile(R"(\w+@\w+\.(com|org))");
address->generate(3);       // "a@a.com"  "a@a.org"  "a@b.com"
address->generate(3, 6);    // "sUJvoTS@DV6w.com"  "z@AlNGmG.org"  "pp@N.com"
```

**`show()`** gives the rules as a tree, and **`warnings()`** what looks like a mistake.

A question that is too large or too hard throws rather than give a wrong answer:

| Exception | When |
|---|---|
| `TooManyReadings` | reading the text would take more than a gigabyte: seven million parentheses open at once, for instance |
| `SolverLimitExceeded` | a condition is too hard, most often several `%` joined by `or` on variables that the text leaves free |
| `WordsOutOfReach` | the next text to generate has tens of thousands of characters |
| `std::overflow_error` | a number leaves the 64-bit range |

## 5. Errors and warnings

`compile` returns the pattern or the errors. They print with `{}`: where `compile` was called, which string of which rule is
wrong, why, and the place underlined. Each string reports its first mistake.

```
src/main.cpp:12:49: error: expression of rule Lines, column 1: rule Lnie is not defined: Lines was not given a rule of that name
    <Lnie>*
    ^^^^^^
```

`warnings()` lists what compiles and still looks like a mistake. The library prints nothing by itself.

| Warning | Example |
|---|---|
| the name of a rule stands without `<` and `>` | `Lines = Line*`, given the rule `Line`; write `[L]ine*` if the letters are meant |
| a rule is never called | `Lines = x*`, given the rule `Line` |
| a rule matches no text | `Group = \[<Group>\]`, where every way through the rule calls it again; `\[<Group>*\]` is fine |
| an invisible character | a no-break space copied from a web page |

## 6. Python and JavaScript

They have the same classes, with the same names and the same answers.

| C++ | Python | JavaScript |
|---|---|---|
| `Rule bar("Bar", "={n}", "n > 1")` | `Rule("Bar", "={n}", "n > 1")` | `new Rule('Bar', '={n}', 'n > 1')` |
| `Rules line("Line", "<Bar>", bar)` | `Rules("Line", "<Bar>", bar)` | `new Rules('Line', '<Bar>', bar)` |
| `R"(\w+)"` | `r"\w+"` | `` String.raw`\w+` `` |
| `Pattern::compile(line)` | `Pattern.compile(line)` | `Pattern.compile(line)` |
| `if (!pattern)` | `if not pattern:` | `if (!pattern.has_value())` |
| `std::print("{}", pattern.error())` | `print(pattern.error())` | `` console.log(`${pattern.error()}`) `` |
| `pattern->accepts(text)` | `pattern.accepts(text)` | `pattern.accepts(text)` |

- **A refused pattern** raises an exception when it is asked about a text: `ValueError` in Python, `Error` in JavaScript.
- **The exceptions of section 4** have the same names. `std::overflow_error` is `OverflowError` in Python and `RangeError` in
  JavaScript.
- **A text** may also be given as UTF-8, `bytes` or `Uint8Array`, which is faster for a large file.
- **Threads**: Python runs other threads while a text is read. In a web page, a worker keeps a long question from blocking the
  page.

Without npm, a page imports `algex.mjs`, with `_algex.mjs` beside it, as the demonstration page does (`export/WEB/index.html`).

## 7. Grammar

```
expression   = branch { "|" branch }
branch       = repeated { repeated }
repeated     = item [ "*" | "+" | "?" | "{" counts "}" ]
item         = character | escape | "." | set | "<" name ">" | "(" [ expression ] ")"
counts       = number | number "," | "," number | number "," number

character    = any character but  \ . [ ] ( ) | * + ? { } < > ^ $
escape       = "\n" | "\r" | "\t" | "\0" | "\u{" hexadecimal-digits "}" | "\" punctuation-or-space
               no digit follows "\0"
set          = "[" [ "^" ] { element } "]" | shorthand
element      = member | member "-" member | shorthand
member       = escape | any character but  \ ]
shorthand    = "\d" | "\w" | "\s" | "\D" | "\W" | "\S"

condition    = conjunction { "or" conjunction }            here and below, spaces mean nothing
conjunction  = negation { "and" negation }
negation     = "not" negation | comparison
comparison   = number { comparator number }
comparator   = "==" | "!=" | "<" | "<=" | ">" | ">="
number       = product { ( "+" | "-" ) product }
product      = opposite { ( "*" | "%" ) opposite }
opposite     = "-" opposite | integer | name | "(" condition ")"
name         = ( letter | "_" ) { letter | digit | "_" }   a variable is not and, or, not
```

Limits: 256 levels of nesting, 256 characters in a name, 1000 copies of a part that holds variables, 100 errors shown.
