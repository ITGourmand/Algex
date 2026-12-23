# Writing rules

A pattern is compiled from rules. A rule is three strings: a **name**, an **expression** that says what the rule matches,
and a **condition** on the variables of the expression, which may be left out.

```cpp
Algex::Rule sum("SUM", "a{n}b{m}a{p}", "p == n + m");
```

This page writes a rule on one line, as `Pattern::show()` prints it:

```
S = \(<S>\)<S>|()
ABC = a{n}b{n}c{n}
SUM = a{n}b{m}a{p} where p == n + m
```

The `=` after the name and the word `where` belong to this display. No text is ever read in this form.

## 1. Rules

A `Rule` stands alone: its expression may call itself and nothing else. A `Rules` is a rule with the rules that it calls,
each of them a `Rule` or another `Rules`. Rules form a tree, shown with each rule under the `Rules` that was given it:

```cpp
Algex::Rule word("Word", "[a-z]+");
Algex::Rules line("Line", "<Word>( <Word>)*", word);
```

```
Line = <Word>( <Word>)*
  Word = [a-z]+
```

The rule that is compiled is the start. A word is accepted when the start matches it from its first character to its last.

**Names.** `<Name>` is a rule that this `Rules` was given, or this `Rules` itself. Nothing else is seen from there, so two
`Rules` may each have a `Word` of their own. Here `name: Value42` is accepted and `Name: value` is not:

```
Line = <Key>: <Word>
  Key = <Word>
    Word = [a-z]+
  Word = \w+
```

Messages tell these two rules apart by their full names, `Line.Key.Word` and `Line.Word`. A name is made of ASCII letters,
digits and `_`, and does not start with a digit. A pattern compiled from an expression alone has no name.

**Rules are referred to, not copied.** When a rule changes, by a setter or an assignment, every `Rules` that was given it
sees the change at the next compilation. A `Rules` keeps its rules alive, so a function may build rules and return the
`Rules` that calls them. A `Pattern` never changes once compiled.

**Rules may call one another in a circle.** Build them, then close the circle with `add`:

```cpp
Algex::Rules factor("F", R"(\(<E>\)|[0-9])");
Algex::Rules term("T", R"(<T>\*<F>|<F>)", factor);
Algex::Rules expression("E", R"(<E>\+<T>|<T>)", term);
factor.add(expression);
```

**Layout.** Every character of an expression counts, so it has no comments and no indentation of its own. In C++, string
literals side by side do that job:

```cpp
Algex::Rule bar("Bar",
    R"(\[)"           // opening bracket
    R"(={n}-{m})"     // n signs "=", then m signs "-"
    R"(\])",          // closing bracket
    "n + m == 10");
```

## 2. Expressions

Every character stands for itself, except `\ . [ ] ( ) | * + ? { } < > ^ $`.

| Written | Matches |
|---|---|
| `abc` | these three characters |
| `.` | any character, line breaks included |
| `[a-z0-9_]` `[^"]` | one character of the set, one character outside it |
| `\d` `\w` `\s` | `[0-9]`, `[A-Za-z0-9_]`, an ASCII space; also inside brackets |
| `\D` `\W` `\S` | any other character |
| `\n` `\r` `\t` `\0` `\u{E9}` | a line feed, a carriage return, a tab, U+0000, the character with this hexadecimal number |
| `\.` `\(` `\<` `\\` … | the punctuation character itself |
| `x\|y` | `x` or `y` |
| `(x)` | a group; `()` is the empty word |
| `x*` `x+` `x?` | any number of times, at least once, at most once |
| `x{3}` `x{2,}` `x{,4}` `x{2,4}` | exactly 3 times, at least 2, at most 4, from 2 to 4 |
| `x{n}` `x{2*n+1}` `x{n,}` `x{,n}` `x{n,m}` | a number of times given by variables (section 3) |
| `<Name>` | whatever the rule `Name` matches |

A suffix applies to what stands just before it: `ab*|c` is `(a(b*))|c`. Inside brackets only `\ ] ^ -` have a meaning.
Characters are Unicode characters, not bytes: `é{n}` counts letters.

Notations of regular expressions that mean nothing here are refused, so that an expression copied from elsewhere does not
silently change its meaning:

| Written | Why it is refused |
|---|---|
| `^a` `a$` | a pattern always matches the whole word |
| `(?:a)` `(?=a)` `(?i)` | there are no captures, lookaheads or options |
| `a+?` `a*+` `a{2}{3}` | a suffix cannot follow a suffix; write `(a+)?` or `(a{2}){3}` |
| `\b` `\1` `\x41` | these escapes do not exist |
| `\033` | an octal number in a regular expression; write `\u{1B}` |

Three differences remain: `.` matches line breaks, `\d` `\w` `\s` know ASCII only, and `a{n}` is a repetition.

## 3. Counts and conditions

A variable is a natural number. It takes its value from the repetitions that it counts: in `a{n}b{n}` both blocks have the
same length. A condition compares linear terms on these variables:

```
p == n + m
0 < n <= m
n % 3 == 1 and not (m < n or m == 7)
```

- **Terms**: integers, variables, `+`, `-`, `*` by a constant, `%` by a positive constant, parentheses. A product keeps its
  sign: `2*n`, not `2n`. The product of two variables is refused.
- **Comparisons**: `==` `!=` `<` `<=` `>` `>=`. `0 < n <= m` means `0 < n and n <= m`.
- **Connectives**: `not`, then `and`, then `or`.

A term may be negative, a variable may not: `p == n - m` implies `n >= m`. `%` is never negative. Numbers must fit in 64 bits.

A variable may also serve the condition alone. It is then declared by `(){q}`, which takes no character. Here the length is
a sum of threes and fives:

```
Coins = a{n}(){q}(){r} where n == 3*q + 5*r
```

## 4. One scope: the rule

Variables and conditions belong to one call of one rule. A part that needs its own variables is another rule:

```
Lines = <Line>*
  Line = a{n}b{n};
```

Each line chooses its own `n`, so `ab;aabb;` is accepted.

## 5. Translation to the kernel

The kernel has five constructions (one character of a set, sequence, choice, call, and `x{n}`) and conditions made of
`t <= 0`, `and`, `or`, `not`. [semantics.md](semantics.md) defines them. The rest of the notation is rewritten, and
`Pattern::_show()` prints the result. Generated rules are named `A#1`, `A#2`…, generated variables `#1`, `#2`…

| Written in the rule `A` | Kernel |
|---|---|
| `x?` | `x\|()` |
| `x*` | `<A#1>` with `A#1 = x{#1}` |
| `x+` | `<A#1>` with `A#1 = x{#1} where -#1 + 1 <= 0` |
| `x{2,4}` | `<A#1>` with `A#1 = x{#1} where -#1 + 2 <= 0 and #1 - 4 <= 0` |
| `(a{n}b){3}` | `a{n}ba{n}ba{n}b`: the variables belong to `A`, so the copies share them |
| `x{2*n+1}` | `x{#1}`, and `A` gains the condition `#1 == 2*n + 1` |
| `x{n,m}` | `x{#1}`, and `A` gains the condition `n <= #1 <= m` |
| `t < u` `t == u` | `t - u + 1 <= 0`; `t - u <= 0 and u - t <= 0` |
| `t % 3` | a new variable `r`, and `A` gains the condition `t == 3*q + r and r <= 2`, `q` being new too |

## 6. Errors

`compile` returns the pattern or the errors. They print with `{}`, in the format of a compiler: where `compile` was called,
which string of which rule is wrong, why, and the place underlined.

```
src/main.cpp:12:49: error: expression of rule Lines, column 1: rule Lnie is not defined: Lines was not given a rule of that name
    <Lnie>*
    ^^^^^^
```

Each string reports its first mistake, so several errors can be fixed at once. A program can also go through them one by
one: each `Diagnostic` has a `message` and a `span`.

When a rule could be understood in two ways, it is refused rather than interpreted:

| Refused | Because | Write |
|---|---|---|
| two rules named `Word` in one `Rules` | `<Word>` could be either | rename one, or give them to two different `Rules` |
| `Pairs = (a{n}b{n})*` | one `n` for the whole loop, or one for each turn? | `Pairs = <Pair>*` with `Pair = a{n}b{n}` |
| `A = a{n}\|x where n >= 5` | `n` has no value on the branch `x` | `A = <Long>\|x` with `Long = a{n} where n >= 5` |
| `A = a{n} where m > 0` | `m` counts nothing; it may be a typing mistake | `A = a{n}(){m} where m > 0` |
| `A = a{n}x\|a{n}b{n-2}` | `n-2` requires `n >= 2`, on one branch only | `A = a{n}x\|<B>` with `B = a{n}b{n-2}` |

Some limits keep a damaged or hostile text from exhausting the program: 256 levels of nesting, 256 characters in a name,
1000 copies of a part that holds variables, and 100 errors shown.

## 7. Warnings

Some rules compile and still look like a mistake. `Pattern::warnings()` lists them, and prints like the errors. The library
never prints anything by itself.

**A bare name.** In `Lines = Line*`, given the rule `Line`, the expression matches the letters `Line`, the last one
repeated. If they are what you want, write one of them differently, as in `[L]ine*`, and the warning goes away.

> `Line` is the name of a rule: write \<Line\> to call it

**A rule that is never called.**

> rule Line is never used: Lines is given it and never calls it

**An invisible character**, such as a no-break space copied from a web page.

> a no-break space (U+00A0) stands here, where it cannot be seen; write \u{A0} if it is meant

**A rule that matches no word.** A rule that calls itself needs a way that does not:

| Rule | Its words |
|---|---|
| `Group = \[<Group>*\]`, `\[<Group>?\]`, `\[<Group>\]\|x` | some: one way makes no call |
| `Group = \[<Group>{n}\] where n < 8` | some: `n` may be 0 |
| `Group = \[<Group>\]`, `\[<Group>+\]`, `\[<Group>{7}\]` | none |

> rule Group matches no word: every way through it calls \<Group\> again; a rule that calls itself needs a way that does not

The same warning tells of a condition without solution, such as `n < m and m < n`. A rule that is reported matches nothing;
when a condition is too hard to decide quickly, nothing is reported.

## 8. Grammar

An expression is read character by character:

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
```

In counts and conditions, spaces between tokens mean nothing:

```
condition    = disjunction                        a truth value
number       = sum                                a number
disjunction  = conjunction { "or" conjunction }
conjunction  = negation { "and" negation }
negation     = "not" negation | comparison
comparison   = sum { comparator sum }
comparator   = "==" | "!=" | "<" | "<=" | ">" | ">="
sum          = product { ( "+" | "-" ) product }
product      = opposite { ( "*" | "%" ) opposite }
opposite     = "-" opposite | primary
primary      = integer | name | "(" disjunction ")"

name         = ( letter | "_" ) { letter | digit | "_" }       ASCII; a variable is not and, or, not
integer      = digit { digit }
```
