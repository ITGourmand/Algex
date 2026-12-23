# What can be decided

The kernel is kept small so that questions about a pattern have answers. This page says which ones do, which ones never
will, and what each restriction of the language buys. Published results are cited; the other arguments are given here and
have not been reviewed.

Patterns are the ones of [semantics.md](semantics.md), and rules are written as in [syntax.md](syntax.md).

## 1. Where the language stands

**It holds every context-free language.** A rule without variable is a nonterminal of a grammar: `S = \(<S>\)<S>|()`.

**It holds more.** `a{n}b{n}c{n}` and `a{n}b{m}c{n}d{m}` are the textbook examples of languages that no context-free grammar
generates [HU79].

**It stays low in a known hierarchy.** For a class C of languages, let SLI(C) be the languages obtained from one of C by
keeping the words whose numbers of each letter satisfy a linear constraint, then erasing or renaming letters; and let Alg(C)
be the languages of the grammars whose right-hand sides are languages of C. Zetzsche [Z15] studies the classes that these
two operations give in turn, starting from the finite languages. The language of every pattern is in Alg(SLI(Reg)), Reg
being the regular languages.

*Argument.* In the body of a rule, replace each counted repetition `c{x}` by `enter (turn c)*`, with two new letters `enter`
and `turn` for each of them. No counted repetition lies inside another, so this is an ordinary regular expression over the
characters and the names of the rules, and each `enter` is read once at most. Keep the words for which some values of the
variables satisfy the condition of the rule and give the number of `turn` of every repetition that was entered. This
constraint on the numbers of letters is semilinear [H18, section 4]. Then erase the new letters. What is left is a language
of SLI(Reg), and it is what the body of the rule matches, the names of rules standing for themselves. The pattern is a
grammar whose right-hand sides are these languages. ∎

## 2. What can be decided

| Question | Answer |
|---|---|
| Does the pattern accept this word? | decidable, in polynomial time for a fixed pattern |
| Does this rule match any word? | decidable; the compiler warns when the answer is no |
| Is the language finite? | decidable; the library does not do it |

**Membership.** Every part of a rule and every part of the word can be put in a table, with the values of the variables
under which the one matches the other; [reader.md](reader.md) does better. When the pattern is part of the question, the
problem is NP-hard: `A = (){x}(){y}… where φ` accepts the empty word exactly when φ has a solution in ℕ, which is an
NP-complete question [H18].

**Emptiness.** Let P be a set of rules and ν a valuation of a rule. An expression *has a word* when it is

- a character set that is not empty;
- a concatenation whose parts all have a word, or an alternative with a branch that has one;
- the call of a rule of P;
- a repetition `c{x}` where ν(x) = 0 or c has a word.

Start with P = ∅, add each rule for which some valuation satisfies its condition and gives its body a word, and go on until
nothing is added. The rules in P are then exactly the ones that match a word. By induction, the k-th step finds the rules
whose k-th approximation in semantics.md, section 3, is not empty: a product of languages is empty when a factor is, a union
when every member is, and a power Lᵐ when m ≥ 1 and L is. Each step asks whether a linear condition has a solution, which
[solver.md](solver.md) decides. The compiler gives the solver little time: beyond it, the rule is taken to match a word and
nothing is reported.

**Counting letters.** The letter counts of a language of Zetzsche's hierarchy form a semilinear set that can be computed
[Z15, proposition 3]. Whether the language is finite can be read from this set. So can what no pattern does: a semilinear
set of lengths is periodic from some point on, so no pattern accepts exactly the words whose length is a square, a prime, a
power of two, or a composite number.

## 3. What cannot be decided

Every context-free grammar is a pattern, so what is undecidable for grammars is undecidable for patterns [HU79, H, G]:

- **universality**: does the pattern accept every word?
- **equivalence and inclusion**: do two patterns accept the same words, or one all the words of the other?
- **disjointness**: is there a word that both accept?
- **regularity**: is the language regular?

Two consequences:

- **Intersection and complement cannot be added as a notation.** An algorithm that built a pattern for the intersection of
  two others would reduce disjointness to emptiness, which is decidable. Lookahead and lookbehind are these operations.
- **No tool can simplify any pattern to the smallest equivalent one**, nor prove in general that a change keeps the language.

## 4. What each restriction buys

**No counted repetition inside a loop.** `(a{n}){m}` would match aⁿᵐ. With n and m at least 2 these are the words of
composite length: letter counts would no longer be semilinear.

**No parameter passed to a rule.** With two of them, recursion and a comparison, rules simulate a machine with two counters:
`Q(x, y) = <R(x + 1, y)>` increments, and a choice between two rules with the conditions `x == 0` and `x >= 1` tests. Such
machines compute whatever a computer does [M67], and neither membership nor emptiness would be decidable.

**Linear conditions.** With products of variables, a condition can say that a polynomial has a root in ℕ. No algorithm
decides that: it is Hilbert's tenth problem [Mat70].

**No other test on the variables.** With "n is prime" as a condition, membership is still decidable, and the rest of section 2
falls.

**No comparison of texts.** The kernel compares counts only. We believe that no pattern accepts exactly the words `ww`, and
have no proof.

## 5. Sources

- **[Z15]** G. Zetzsche, *Computing downward closures for stacked counter automata*, STACS 2015.
  <https://arxiv.org/abs/1409.7922>
- **[H18]** C. Haase, *A survival guide to Presburger arithmetic*, ACM SIGLOG News, 2018.
  <https://www.cs.ox.ac.uk/people/christoph.haase/home/publication/haa-18/haa-18.pdf>
- **[HU79]** J. Hopcroft, J. Ullman, *Introduction to automata theory, languages, and computation*, 1979.
- **[H]** H. J. Hoogeboom, *Undecidable problems for context-free grammars*.
  <https://liacs.leidenuniv.nl/~hoogeboomhj/second/codingcomputations.pdf>
- **[G]** J. Gallier, lecture notes on the undecidability of inclusion.
  <https://www.cis.upenn.edu/~jean/cis511/Spring04/PCP.pdf>
- **[M67]** M. Minsky, *Computation: finite and infinite machines*, 1967.
- **[Mat70]** Y. Matiyasevich, *Enumerable sets are Diophantine*, 1970.
