# What a pattern means

The notation of [syntax.md](syntax.md) is translated to a small kernel: five kinds of expression, linear conditions, and
rules. This page defines the words that a kernel accepts. A recognizer is correct when it accepts these words and no other.
In the code, the kernel is `include/Algex/Kernel.hpp`.

## 1. Words

The alphabet Σ is the set of Unicode scalar values, which is finite. A word is a finite sequence of characters, ε is the
empty word, and a language is a set of words. L·M is the set of the words uv with u in L and v in M; L⁰ = {ε} and
Lᵏ⁺¹ = Lᵏ·L. A text is decoded from UTF-8 before anything else; one that is not valid UTF-8 is not a word.

## 2. The kernel

N is the set of the names of rules. Each rule has its own finite set of variables, whose values are in ℕ.

```
e ::= C                    one character of the set C ⊆ Σ, which may be empty
    | e₁ e₂ … eₖ           concatenation; the empty word when k = 0
    | e₁ | e₂ | … | eₖ     alternative; nothing when k = 0
    | A                    call of the rule A ∈ N
    | e{x}                 repetition counted by the variable x

t ::= c + c₁·x₁ + … + cₘ·xₘ                      c and the cᵢ are in ℤ
φ ::= t ≤ 0 | φ₁ ∧ … ∧ φₖ | φ₁ ∨ … ∨ φₖ | ¬φ     the empty ∧ is true, the empty ∨ is false

rule      A = e where φ
pattern   a finite set of rules with distinct names, one of which is the start
```

A pattern is well-formed when every rule that is called is defined, when the variables of a rule are its own, and when
**no counted repetition lies inside another**: `e{x}` holds no `e′{y}`. A call is allowed there, and the rule that is
called may count.

There is no star: `e*` is the call of a rule `R = e{x}` without condition.

## 3. Meaning

A valuation ν of the rule A gives a natural number to each of its variables. Terms are computed in ℤ, and ν ⊨ φ has its
usual meaning. The language of an expression under ν, and the language L(A) of a rule, are defined together:

```
⟦C⟧ν              = C                              the one-character words
⟦e₁ … eₖ⟧ν        = ⟦e₁⟧ν · … · ⟦eₖ⟧ν
⟦e₁ | … | eₖ⟧ν    = ⟦e₁⟧ν ∪ … ∪ ⟦eₖ⟧ν
⟦B⟧ν              = L(B)                           whatever ν is
⟦e{x}⟧ν           = (⟦e⟧ν)^ν(x)

L(A)              = ⋃ { ⟦e_A⟧ν  |  ν ⊨ φ_A }
```

Rules may call one another in a circle. The languages L(A) are the **least** solution of these equations: start from
L(A) = ∅ for every rule, apply them again and again, and take the union of what comes out.

**The language of a pattern is the language of its start rule.** Nothing else is defined: no search inside a longer text, no
captured group, no preference between two ways to match.

## 4. What follows

- **One call, one valuation.** `a{n}b{n}c{n}` asks for three blocks of the same length.
- **Each call has its own.** No value passes between a rule and the rules that it calls. With `Line = a{n}b{n};`, the rule
  `Lines = <Line>*` accepts `ab;aabb;`.
- **Values are guessed, not measured.** In `a{n}b{m}a{p} where p == n + m`, the word `aaaa` is accepted with n = 2, m = 0,
  p = 2: the condition says where the first block ends.
- **A variable that a path does not go through is free.** `(a{n}|x)c{n}` accepts `xccc`.
- **A turn may take no character.** With n = 3, `(a|()){n}` matches ε, `a`, `aa` and `aaa`. With n = 0, `e{n}` matches ε,
  even when `e` matches nothing.
- **Left recursion has a meaning.** `S = <S>a|b` is `b`, `ba`, `baa`… `A = <A>` matches nothing.

## 5. Two examples

**`S = \(<S>\)<S>|()`.** There is no variable. The equation is L(S) = {(}·L(S)·{)}·L(S) ∪ {ε}. From ∅ come {ε}, then
{ε, ()}, then {ε, (), (()), ()(), (())()}, and so on: the balanced parentheses. `(()` never appears, since every word has as
many `(` as `)`.

**`SUM = a{n}b{m}a{p} where p == n + m`.** The equality becomes two inequalities, `-n - m + p <= 0 and n + m - p <= 0`. Under
n = i, m = j, p = k the expression matches aⁱbʲaᵏ, and the condition holds when k = i + j. So L(SUM) = {aⁱbʲaⁱ⁺ʲ}. This
language needs no condition: `SUM = a<SUM>a|<T>` with `T = b<T>a|()` defines it too. The crossed counts of
`a{n}b{m}c{n}d{m}`, on the other hand, are beyond every context-free grammar.

## 6. What is left out

Three features of regular-expression engines are missing for a reason, and not for want of a notation:

- **lookahead and lookbehind** are intersection and complement, which no algorithm can translate to the kernel
  ([theory.md](theory.md), section 3);
- **backreferences** compare the text of two parts of a word, where the kernel only compares counts;
- **atomic groups and possessive quantifiers** depend on the order in which an engine tries things, and a set of words has
  no order.
