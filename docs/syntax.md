# Syntax

## 1. The base: classic regexes

The text is read **character by character** as UTF-8 (the Unicode mode, below), or **byte by byte** if you turn
that mode off. Algex follows the ECMAScript / PCRE "leftmost, first alternative" semantics:

| Construct | Meaning |
|---|---|
| `abc` `.` `[a-z]` `[^…]` `[[:alpha:]]` | literals, dot (except `\n`), classes, POSIX classes (ASCII) |
| `\d \D \w \W \s \S` `\n \t \r \f \v \0 \e \a \xHH` | shorthand classes and escapes |
| `\p{L}` `\p{Lu}` `\pN` `\P{L}` `\p{^L}` | Unicode general categories, and their complement |
| `\uHHHH` `\u{H…}` `\x{H…}` | a Unicode code point, one atom: `\u{e9}{2}` is `éé` |
| `^ $ \A \z \Z \b \B` | anchors (`$` = end of text, `\Z` = end or before a final `\n`) |
| `* + ? {n} {n,} {n,m} {,m}` | greedy quantifiers; suffix `?` for lazy, `+` for possessive |
| `(…)` `(?:…)` `(?<name>…)` `(?P<name>…)` | capturing, non-capturing and named groups |
| `\1`…`\9` `\k<name>` `(?P=name)` | backreferences |
| `(?R)` `(?&name)` `(?P>name)` `(?1)` | recursion, as in PCRE2 ([section 5](#5-lists--and-recursion)) |
| `(?=…)` `(?!…)` `(?<=…)` `(?<!…)` `(?>…)` | lookarounds (a lookbehind needs a bounded length), atomic group |
| `(?i)` `(?m)` `(?s)` `(?x)` `(?u)` `(?-u)` `(?i-s:…)` `(?#…)` | options (case, multiline, dot matches all, extended, Unicode), comment |

**The Unicode mode** is the default, as with `re` for a `str` and Rust's `regex`. Turn it off with `(?-u)`,
`algex --bytes`, `unicode=False` in Python (a `bytes` pattern starts with it off) or `{ unicode: false }` in
JavaScript:

| | Unicode mode (default) | bytes mode |
|---|---|---|
| `.{3}` on `été` | yes: 3 characters | no: 5 bytes |
| `é{2}`, `[à-ü]`, `[^a]` | whole characters | `{2}` repeats the second byte of `é`; a class holds bytes |
| `\w` `\W` `\b` `\B` | letters, marks, decimal digits and `_` of every script: `\w+` takes `déjà` | ASCII only |
| `\s` `\S` | the Unicode spaces (`\u{A0}`, `\u{3000}`…) | ASCII only |
| `\p{…}` | general categories: `L` `Lu` `Ll` `Lt` `Lm` `Lo` `M` `N` `Nd` `P` `S` `Z` `C`…, long names (`Letter`, `Uppercase_Letter`), `Any`, `ASCII`, `Assigned`, `White_Space` | refused |
| `(?i)ÉTÉ` on `été` | yes: simple case folding of Unicode (`σ ς Σ`, `k K K`) | no: only ASCII letters fold |
| `len(w)`, `reverse(w)`, `substr`, `upper`, `lower` | characters, every letter | bytes, ASCII letters |
| `\xE9` | the character U+00E9 (`é`) | the byte E9 |
| `(?<=.)`, `(?<=é\|ab)` | step back by whole characters | bytes |
| invalid UTF-8 in the text | never matched by `.` or a class | read as bytes |

`\d` stays `[0-9]` in both modes, as in JavaScript, so that a typed capture such as `(?<n>\d+)` always reads an
integer; write `\p{Nd}` for the decimal digits of every script. The POSIX classes stay ASCII. Positions stay byte
offsets in the C++ API (the Python and JavaScript APIs give characters or UTF-16 indices). The Unicode data is that of
Unicode 15.1.

## 2. Algebraic quantifiers

Between braces, anything that is not a number is an **integer expression**:

| Written | Meaning |
|---|---|
| `a{n}` | the first occurrence of `n` **measures** the number of `a`; the following ones **require** it |
| `a{2*n+1}` | the number of `a` is `2n+1`; if `n` is still unknown, it is **deduced** from the measured count |
| `a{n,2*n}` `a{,n}` `a{n,}` | computed bounds |
| `a{3}` `a{2*3}` | constants, as in a classic regex |

Rules:

- count variables are **natural numbers** (≥ 0);
- a variable keeps **the same value on every iteration of a loop**: in `((\w+,){c}\w+\n){r}`, `c` is measured on
  the first line and then required on the following ones — unless it is declared as a list with `[]` ([section 5](#5-lists--and-recursion));
- every variable used in a condition must appear in a quantifier or be read by a named group ([section 4](#4-captured-variables-and-k)).

## 3. Conditions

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
| functions | `min(…)` `max(…)` `abs(x)` `gcd(…)` `isPrime(x)` (exact below 2⁶⁴, Baillie–PSW above, up to 4,096 bits) |
| lists ([section 5](#5-lists--and-recursion)) | `c[i]` (from 0; `c[-1]` is the last value) `count(c)` `sum(c)` `min(c)` `max(c)` |

Integers have **no 64-bit limit**: as in Python, `c == a + b` holds on numbers of a thousand digits. Values stay on
a fast 64-bit path and switch to arbitrary precision when they leave it, up to 65,536 bits (about 19,700 digits). A
result beyond that limit, a division by zero or a negative exponent makes the condition false (and `--explain`
says so).

Expressions are **typed** (integer, condition, text) when the pattern is compiled: `n + "a"` or `a{w}` with a text
`w` are compile errors that point at the faulty operand. Texts come from named groups ([section 4](#4-captured-variables-and-k)) or from literals
(`"abc"` or `'abc'`, with the escapes `\" \' \\ \n \t \r \0 \xHH`):

| Text operations | Meaning |
|---|---|
| `s + t` `s * n` `n * s` | concatenation, repetition |
| `== != < <= > >=` | comparison in byte order (`"Z" < "a"`) |
| `len(s)` `upper(s)` `lower(s)` `reverse(s)` | length in bytes, ASCII case, reversal |
| `int(s)` `str(n)` `hex(n)` | conversions (`int("-12")`, `str(7)`, `hex(255) == "ff"`); `int` of a non-number fails |
| `substr(s, start, length)` | slice, clamped to the text (`substr("hi", 5, 2) == ""`) |
| `contains(s, t)` `startsWith(s, t)` `endsWith(s, t)` | searches |

A text built by an expression is limited to 16 MiB. A condition holds at most 100 levels of parentheses (or of
`not`, signs and powers) and 1,000 levels of operations (`n == 1 or n == 2 or …` with 1,000 terms).

**When a condition applies.** A condition on a mandatory path of the pattern (outside any alternative or optional
part) is active **from the start**: that is what lets Algex deduce `p` as soon as `n` and `m` are known — and at once
when the condition fixes its variable alone (`n == 3`, `2*n == 6`, `w == "ab"`): `(?:x?){n}` with `n == 3` is
`(?:x?){3}`. A condition inside an alternative or an optional part only applies when the engine goes through it:

```text
(a{n}(?{ n > 1 })|b{m})     "b" matches: the condition is not on the path taken
(a{n}|b{m})(?{ n > 1 })     "b" does not match: n was never measured
```

## 4. Captured variables and `\k{…}`

A named group **becomes a variable as soon as an expression mentions its name** — in a condition, a quantifier or a
`\k{…}` — or as soon as it is given a type (`:int`, `:hex`, `:str`). Its value is read when the group closes:

| Group | Variable |
|---|---|
| `(?<n>\d+)` `(?<n>[0-9]{2})` | **natural number**: the body can only consume digits (inferred) |
| `(?<w>[a-z]+)` `(?<w>\d\|x)` | **text**: anything else |
| `(?<t:int>[+-]?\d+)` | signed integer (an optional `+` or `-`, then digits) |
| `(?<x:hex>[0-9a-fA-F]+)` | hexadecimal number |
| `(?<s:str>\d+)` | text, even if the body only reads digits |

```text
(?<n>\d+):.{n},                     netstring: n is read, then .{n} requires exactly n bytes
a{n}:(?<n>\d+)                      both directions: the count is measured first, then the number is checked
(?<w>[a-z]+)-\k{reverse(w)}         \k{expr} matches the text computed by expr
(?<n>\d+)\+1=\k{n + 1}              an integer is matched in decimal: "41+1=42"
```

```sh
algex -x '(?<a>\d{1,3})\.(?<b>\d{1,3})\.(?<c>\d{1,3})\.(?<d>\d{1,3})' --where 'max(a, b, c, d) <= 255' hosts.txt
algex -x '(?<y>\d{4})-(?<m>\d\d)-(?<d>\d\d)' --where '1 <= m <= 12 and 1 <= d <= 28 + (m + m / 8) % 2 + 2 % m + 2 * (1 / m)' dates.txt
```

- A text that is not a number (an empty `\d*`, a number of more than 65,536 bits) makes the path **fail**, like a
  byte that does not match: the engine backtracks.
- The same-value rule applies: a group inside a loop must read the same value on every iteration
  (`(?:(?<n>\d),)+` matches `3,3,3,` but not `3,4,`).
- Captured variables take part in the deduction: with `c == a + b`, `c` is computed as soon as `a` and `b` are read,
  and the group `c` then **checks** what it reads (hence the `--explain` above). Besides affine equalities, any
  equality `x == expression` deduces `x` once the expression is known: `c == a * b`, `b == reverse(a)`.
- `\k{…}` needs its variables already known on the path taken; it follows `(?i)`. Unlike `\k<n>`, which repeats the
  raw text (`007`), `\k{n}` writes the value (`7`).
- A named group that no expression mentions and that has no type stays a plain capture: no binding, no cost,
  classic regex semantics.

## 5. Lists `[]` and recursion

One rule for everything that repeats: **a plain variable has one value; a variable declared with `[]` collects a
value each time it is measured or read.**

| Written | Meaning |
|---|---|
| `a{c[]}` | each time this quantifier runs, its count is appended to the list `c` (a list of integers: one that a group fills with texts cannot take counts) |
| `(?<n[]>\d+)` | each time this group closes, its value (typed as in [section 4](#4-captured-variables-and-k)) is appended to `n` |
| `c` in an expression | the **last** value of the list (the one of the current iteration) |
| `c[0]` `c[-1]` `count(c)` `sum(c)` `min(c)` `max(c)` | elements and aggregates |
| `(?<-c>…)` | matches its body, then **removes** the last value of `c`; on an empty list, the path fails |

```text
(?:(?<n[]>\d+):.{n},)*                       netstrings of different lengths: .{n} uses the n just read
(?:a{c[]}b)*         where sum(c) == 5       "aabaaab" matches, c = [2, 3]
(?:a{c[]}b{c})*                              each block of b as long as the block of a before it
(?:(?<w[]>[a-z]+);)* where w[0] == reverse(w[-1])
```

- A condition that reads a list is checked **where it is placed**, with the values collected so far (it is not
  hoisted to the start like the other conditions); inside a loop, it is checked on every iteration. A `--where`
  condition sits at the end, so it sees the complete lists.
- A count that uses a list (`.{n}`, `x{2*c}`) is computed when the quantifier is reached; the variables it uses
  must be known by then (`--explain` says which one is missing).
- `c[i]` out of range, or the last value of an empty list, makes the condition false.

**Recursion.** `(?R)` (or `(?0)`) calls the whole pattern, `(?&name)` (or `(?P>name)`, `(?1)`…) calls a group, as in
PCRE2: `(?<p>a(?&p)?b)` is aⁿbⁿ, `(?<p>(.)(?&p)\2|.?)` a palindrome, `\((?:[^()]|(?R))*\)` balanced parentheses.

- A call can be backtracked into (not atomic). The captures — and the loop counters — of the caller are restored when
  the call returns, so `\2` above compares the character of the current level.
- Variables follow the rule above: a plain variable is shared by every level (`(?<p>x{n}(?:-(?&p))?)` requires the
  same n everywhere), a list collects one value per level (`(?<p>a{c[]}(?:,(?&p))?)` on `aa,aaa,a` gives
  `c = [2, 3, 1]`).
- A call that would re-enter the same group at the same position (left recursion, `(?<p>(?&p)a|b)`) fails instead
  of looping; recursion is limited to 100,000 nested calls.

**Lists as stacks.** Collecting pushes, `c` reads the top, `(?<-c>…)` pops and `count(c) == 0` says the stack is
empty. The pop comes from the balancing groups of .NET, where every group keeps a stack; in Algex only a list declared
with `[]` does. Like an append, a pop is undone when the engine backtracks. Brackets of three kinds, nested
correctly:

```text
(?:(?<o[]>[(\[{])|(?<c[]>[)\]}])(?{ contains("()[]{}", o + c) })(?<-o>)|[^()\[\]{}])*    where count(o) == 0
```

An opening bracket is pushed on `o`. A closing one is read into `c`, checked against the top (`o` is always an
opening bracket, and of the nine pairs only `()`, `[]` and `{}` occur in `"()[]{}"`), then the top is popped by the
empty `(?<-o>)`. `([]{x})` matches; `([)]` fails at `)`, whose top is `[`; `())(` fails at the second `)`, as the
stack is empty; `((` fails on `count(o) == 0`, which the `--where` checks at the end — leave it out to accept unclosed
brackets. `c` is a list too, because a plain variable keeps one value in a loop.

With recursion, a pop at the end of the called group gives **each level its own value**, which a plain variable (shared
by every level) or a list without pop (whose last value is the one of the last level called) cannot:

```text
(?<r>(?<n[]>\d+)\[(?:x|(?&r))*\]\k{2*n}(?<-n>))      each block closed by twice its number: 2[x3[x]6]4
```

## 6. Deliberate differences with classic regexes

- `a{n}` is a literal in PCRE; here it is a variable. A literal brace is written `\{`, and a lone brace is an
  **explicit error** instead of a silent literal.
- `$` means "end of the text" (not "before a final `\n`"); use `\Z` for the latter.
- A backreference to a group that did not participate fails (as in PCRE, unlike JavaScript); a backreference inside
  its own group (`(a|b\1)+`) refers to the previous value of the group, as in PCRE.
- An empty iteration of a loop is rejected once the minimum is reached, as in ECMAScript (PCRE accepts it and stops:
  `(?:[ab]??)?` on `b` matches `b` in Algex and V8, the empty text in PCRE).
- A group inside a loop keeps the value of the last iteration **in which it took part**, as in PCRE and Python
  (ECMAScript forgets it at each new iteration): `(?:(a)|b)+` on `ab` gives `a` for group 1, `undefined` in V8.
- In the Unicode mode, a match never starts or stops inside a character: after an empty match, the search moves
  on by one character, not one byte.
- Groups nest 250 levels deep at most (as in PCRE2); a deeper pattern is a compile error, never a crash.

## 7. What the compiler checks

Besides syntax and type errors, every compilation runs a **static analysis** of the conditions. It produces
diagnostics (`Pattern::diagnostics()`, `algex --check`), never errors: the pattern stays usable.

```text
$ algex 'a{n}b{m}a{p}' --where 'p == n + m and p < n' --check
Warning in the condition at position 0: `p == n + m` and `p < n` contradict each other (m is a natural number): no text can match
  p == n + m and p < n
  ^
```

| Warning or note | Example |
|---|---|
| conditions that contradict each other — on every path, or only inside one alternative | `n > 3 and n < 2`, `2*n == 2*m + 1`, `(?<n>\d+)(?{ n < 0 })` |
| a variable that is not known on every path, or that nothing measures | `(a{n}\|b{m})(?{ n > 1 })`, `a{n,m}` alone |
| a value used before it can be read | `\k{w}(?<w>a)`, `(?:(?<n[]>\d+):.{n+m},)*b{m}` |
| a condition that always holds (note) | `n >= 0`, or `n > 0` after `n >= 1` |

The arithmetic part works on the **affine** conditions (`==`, `<`, `<=`… between sums of multiples of variables)
together with the quantifier counts and the fact that counts are natural numbers. It eliminates the equalities
(with the gcd test that proves `2n = 2m + 1` impossible), then the variables one by one (Fourier–Motzkin, with the
bounds rounded to integers). Every "no text can match" is a **proof**, and the warning names a minimal set of
conditions that contradict each other; non-linear conditions (`n*m == 12`, `isPrime(n)`, texts, lists) are left
out, so the analysis can miss a problem but does not invent one.
