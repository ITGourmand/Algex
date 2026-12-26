# How it works

1. [What a pattern means](#1-what-a-pattern-means)
2. [Reading a text](#2-reading-a-text)
3. [Rules that call themselves](#3-rules-that-call-themselves)
4. [Counts and conditions](#4-counts-and-conditions)
5. [Explaining and generating](#5-explaining-and-generating)
6. [Cost and limits](#6-cost-and-limits)
7. [What can be decided](#7-what-can-be-decided)
8. [Tests](#8-tests)

## 1. What a pattern means

The notation of [guide.md](guide.md) is rewritten as a small kernel (`Kernel.hpp`): five kinds of expression, and conditions
made of comparisons with zero.

```
e ::= C                    one character of the set C
    | e₁ e₂ … eₖ           one after the other; the empty text when k = 0
    | e₁ | e₂ | … | eₖ     a choice; nothing when k = 0
    | A                    a call of the rule A
    | e{x}                 e, as many times as the variable x says

φ ::= t ≤ 0 | φ₁ ∧ … ∧ φₖ | φ₁ ∨ … ∨ φₖ | ¬φ
t ::= c + c₁·x₁ + … + cₘ·xₘ        with integer coefficients

rule   A = e where φ
```

A valuation ν gives a natural number to each variable of a rule. The texts that an expression matches under ν, and the texts
L(A) of a rule, are defined together:

```
⟦C⟧ν              = the texts of one character of C
⟦e₁ … eₖ⟧ν        = ⟦e₁⟧ν · … · ⟦eₖ⟧ν
⟦e₁ | … | eₖ⟧ν    = ⟦e₁⟧ν ∪ … ∪ ⟦eₖ⟧ν
⟦A⟧ν              = L(A)
⟦e{x}⟧ν           = (⟦e⟧ν)^ν(x)

L(A)              = ⋃ { ⟦the expression of A⟧ν  |  ν satisfies the condition of A }
```

They are the least solution of these equations: start from L(A) = ∅ for every rule and apply them again and again. A pattern
accepts the texts of its first rule, and everything in the library is checked against this definition. It says in particular
that:

- each call of a rule chooses its own values, and nothing passes between a rule and those that it calls;
- values are chosen, not measured: `a{n}b{m}a{p}` with `p == n + m` matches `aaaa`, with n = 2, m = 0 and p = 2;
- a variable that a branch does not go through is free: `(a{n}|x)c{n}` matches `xccc`;
- a turn may take no character: with n = 3, `(a|()){n}` matches `a`.

`KernelTranslator` rewrites the rest of the notation, and `Pattern::_show()` prints the result:

| Written in the rule `A` | Kernel |
|---|---|
| `x?` | `x\|()` |
| `x*` | `<A#1>` with `A#1 = x{#1}` |
| `x+` | `<A#1>` with `A#1 = x{#1} where -#1 + 1 <= 0` |
| `x{2,4}` | `<A#1>` with `A#1 = x{#1} where -#1 + 2 <= 0 and #1 - 4 <= 0` |
| `(a{n}b){3}` | `a{n}ba{n}ba{n}b` |
| `x{2*n+1}` | `x{#1}`, and `A` gains the condition `#1 == 2*n + 1` |
| `t < u` | `t - u + 1 <= 0` |
| `t % 3` | a new variable `r`, and `A` gains the condition `t == 3*q + r and r <= 2`, `q` being new too |

## 2. Reading a text

`accepts` goes through the text once, from left to right, and follows every way to read it at the same time. This is Earley's
algorithm [E70] with counts.

A **reading** is one way to read the characters seen so far. Three things tell it from the others: the call of a rule in which
it is, the place where it stands in this rule, and what it counted. Two readings that agree on the three are one. The text is
accepted when a reading ends the first rule after the last character. With `a{n}[ab]*c{n}` and `aabcc`:

| Read | Where the readings stand |
|---|---|
| nothing | before the first block |
| `aa` | in the first block, which counted 2; in `[ab]*`, with n = 0 or 1 |
| `aab` | in `[ab]*`, with n from 0 to 2 |
| `aabc` | in the last block, which counted 1, with n from 0 to 2 |
| `aabcc` | in the last block, which counted 2: the rule may end, with n = 2 |

A rule that is reached at a position is called once there, whoever asks for it, and its end sends on every reading that waits
for it. When the pattern is compiled, the rules are written as places, with the steps from one to another:

| Code | What it does |
|---|---|
| `ReadingPlan` | decides which rules are called, and what has to be counted. A rule that does not come back to itself is written in the place of its calls |
| `ReadingSteps` | writes the steps. What several branches begin with is read once (`AlikeParts`) |
| `CallsToItself` | changes the rules that call themselves (section 3) |
| `RuleFollowers` | finds what may come after each rule |
| `StepLayout` | keeps what a reading may reach |
| `WordReader` | reads a text, with `Readings`, `Calls` and `PlaceSets` |

What makes it fast:

- **The readings of a call that count nothing are one set of places.** Where a character leads the set is worked out once, calls
  and ends of rules included, and written down (`PlaceSets`). Most characters of most texts then cost one look in a table.
- **Characters that no step tells apart are one** (`CharacterClasses`): the table has a column for all the letters of `[a-z]+`.
- **The next character is looked at first**, before a call, the end of a rule or of a block, and a condition.
- **The last call of a rule waits for nobody.** When nothing is left to do after a call, the reading that waits for the first
  rule waits for the second one instead [L91]. A list that ends with a list ends at once.
- **What is over is let go.** Most texts are read in a few megabytes, whatever their length.
- **What was learned from a text serves for the next one** (`ReadersAtRest`): a pattern that is asked about many short texts
  works out each thing once.

## 3. Rules that call themselves

`S = <S>,<S>|x` reads a list of twenty items in more than a billion ways, which all give the same answer. When the pattern is
compiled, such a rule is written so that few ways are left:

| Change | Rule | Read as |
|---|---|---|
| a call at the beginning is left out, and what comes after it comes after each end of the rule | `S = <S>,x\|x` | `x(,x)*` |
| a call that can read all that is left starts the rule again | `S = x,<S>\|x` | `(x,)*x` |
| any other call leaves to its caller what both could read | `S = <S><S><S>\|a` | `a(aa)*` |
| a rule that only reads characters after that is written in the place of its calls | `L = <S>;` | `x(,x)*;` |

The rule itself does not change: `show` and `explain` tell it as it was written.

**The third change** gives the rule one form for each kind of call (`RuleForms`). A form begins only as its caller cannot, and
it ends as soon as its caller can do the rest. `PlaceComparison` finds this out by following two readings side by side: one can
do all that the other does when each step of the other has a counterpart. When it does not know, nothing is left out.

**No text is added or lost.** The first two changes add ways to read, each of which stands for a call that was there. The others
only leave steps out. Among all the ways to read a text, take the one whose calls are the shortest: it takes none of these
steps, since its caller could have read what follows by itself, and the calls would have been shorter.

**Some rules cannot be reduced to a regular expression.** `S = <S>,<S>,<S>|<S>;<S>;<S>|a` matches `a(,a;a){i}(;a,a){j}` only when
i = j. No program can tell these rules from the others in every case [HU79]: the comparison has a limited time, and a rule that
it does not understand is read as it is written.

## 4. Counts and conditions

- **Only what a condition asks for is counted**, and no further than it can matter: three places are enough to know `n % 3`.
- **What a condition says of one variable alone is settled where its repetition ends** (`ConditionParts`). `n % 2 == 0 and m < 9`
  leaves nothing to count, and the rule is read like a regular expression.
- **A count is a range.** Two readings that differ by one count, with no gap between its values, are put together, and so are
  two readings of which one allows all that the other does.
- **Neighbouring blocks become one.** `a{n}a{m}` reads like `a{t}` with `t == n + m`, instead of every way to share the letters
  (`JoinedBlocks`).
- **A condition is checked as soon as nothing more is counted**, and the counts are then forgotten.
- **A turn that takes no character** shows that there may be any number of turns: the count becomes "this many or more".

When every count has one value, checking a condition is a calculation, and when some have several, the least and the greatest
value of each comparison often tell enough. Otherwise `LinearConstraintSolver` tells whether some values satisfy the condition.
It explores the alternatives, then eliminates the variables one by one: by pairing their bounds when their coefficients are 1
or −1, which is exact [P91], and with Cooper's method otherwise [C72]. The answer is yes exactly when there is a solution.

## 5. Explaining and generating

**`explain`** reads the text again without the changes of section 3 (`WordExplainer`): every rule is called, every variable is
counted to the end, and every reading is kept with the one that it comes from. When the text is accepted, one way to read it is
followed back from the end. When it is refused, the conditions that failed at the furthest place are taken as true for one more
step, to see what they prevented. When this would take more than a few seconds or a gigabyte, the explanation gives the answer
and the place only.

**`generate(count)`** fills a table by increasing length: for each part of a rule, the first texts of this length
(`FirstWords`). **`generate(count, seed)`** writes each text from left to right and draws a branch, then a number of turns
(`RandomWords`). Every branch has the same chance, a repetition takes one of the fewest turns that its condition allows, and
after 25 rules the shortest way is taken, so that the text comes to an end.

## 6. Cost and limits

With n the length of the text, a pattern without recursion and without counts takes a time proportional to n. With recursion,
the bounds are those of Earley's algorithm: n for many grammars, n² when no text can be read in two ways, n³ at worst. Each count
that has to be carried may multiply this by n. Measured with `make benchmark`, on one core of a Xeon at 2.8 GHz, for a pattern
that was asked before:

| | 100 characters | 10 million | 100, explained |
|---|---|---|---|
| the tokens of a program | 0.6 µs | 35 ms | 190 µs |
| a text made of lines, words and letters, with four rules | 0.4 µs | 34 ms | 150 µs |
| `S = <S><S><S>\|a` | 0.4 µs | 34 ms | 1500 µs |
| JSON | 1.6 µs | 77 ms | 200 µs |
| the report of the README | 1.8 µs | 163 ms | 100 µs |
| sums and products, with one rule | 0.7 µs | 62 ms | 250 µs |
| parentheses, side by side | 1.3 µs | 118 ms | 60 µs |
| parentheses, one inside the other | 2.2 µs | 1010 ms | 67 µs |
| `a{n}b{n}c{n}` | 0.7 µs | 35 ms | 34 µs |
| `a{n}b{m}a{p}` with `p == n + m` | 3.7 µs | 400 ms | 520 µs |

What takes long:

| | For example | Time |
|---|---|---|
| marks that open and close alike | `T = <T><T>\|\*<T>\*\|_<T>_\|[a-z ]+` on `*a**a**a*…` | 0.5 s for 2000 characters |
| an `else` that may belong to many `if` | `S = <S><S>\|if c <S> else <S>\|if c <S>\|x;` on `if c if c x; else x;…` | 0.4 s for 16 000 characters |
| a middle that nothing marks | `S = a<S>a\|b<S>b\|[ab]\|()` on `aaaa…` | 2 s for 10 000 characters |
| a count that starts at many places | `[ab]{n}b[ab]*c[ab]{n}` on `abab…cabab…` | 2 s for 30 000 characters |
| a long way to go from many places | `.*a.{5000}` on `abab…` | 5 s for 20 000 characters |

A text twice as long takes eight times longer in the first two, and four times longer in the next two.

A text has no greatest length, and a limit never gives a wrong answer: `accepts` throws ([guide.md](guide.md), section 4). The
readings kept at one time may take a gigabyte, and one question to the solver 20 million steps, about a second, on 128 variables
at most. The compiler gives the solver less time and does without the answer.

## 7. What can be decided

| Question | Answer |
|---|---|
| Does the pattern accept this text? | yes, in polynomial time for a fixed pattern |
| Does this rule match any text? | yes: the compiler warns when it matches none |
| Do two patterns accept the same texts? Is there a text that both accept? Is a pattern a regular expression? | no algorithm can tell [HU79] |

The second answer follows the equations (`EmptinessAnalysis`). Start with no rule, and add each one whose condition is satisfied
by some values for which its expression has a text, when it only calls the rules that were added. Go on until nothing is added.

The rules without variable are the context-free grammars, so what is undecidable for them is undecidable here. The counts go
further: no context-free grammar generates the texts of `a{n}b{n}c{n}` [HU79].

What the language leaves out would cost these answers:

- **a counted repetition inside another one**: `(a{n}){m}`, with `n > 1 and m > 1`, would match the texts of composite length;
- **values passed to a rule**: two of them, recursion and a comparison simulate any computer [M67];
- **products of variables** in a condition: no algorithm tells whether a polynomial has a natural root [Mat70];
- **lookahead and lookbehind**: they are intersection and complement, and would tell whether two patterns accept a common text.

Back references compare texts, where a pattern compares counts. Atomic groups and lazy quantifiers depend on an order of trials,
and a set of texts has none.

## 8. Tests

`tests/EquationsTests.cpp` applies the equations of section 1 as they are written, on every text up to some length, and compares
the answers of the reader: for written patterns, random rules, random kernels, and rules made to mislead it
(`tests/tools/ViciousRules.hpp`). Longer texts are compared with a second recognizer, slow and simple
(`tests/tools/ReferenceRecognizer.hpp`). Each explanation of a random pattern is checked against the definition of a pattern, and
the solver against plain enumeration. Other tests check that the time follows the length of the text and that the memory does
not.

## Sources

- **[C72]** D. C. Cooper, *Theorem proving in arithmetic without multiplication*, Machine Intelligence 7, 1972.
- **[E70]** J. Earley, *An efficient context-free parsing algorithm*, Communications of the ACM 13(2), 1970.
- **[HU79]** J. Hopcroft, J. Ullman, *Introduction to automata theory, languages, and computation*, 1979.
- **[L91]** J. Leo, *A general context-free parsing algorithm running in linear time on every LR(k) grammar without using
  lookahead*, Theoretical Computer Science 82, 1991.
- **[M67]** M. Minsky, *Computation: finite and infinite machines*, 1967.
- **[Mat70]** Y. Matiyasevich, *Enumerable sets are Diophantine*, 1970.
- **[P91]** W. Pugh, *The Omega test: a fast and practical integer programming algorithm for dependence analysis*, 1991.
