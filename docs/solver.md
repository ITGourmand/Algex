# The solver of conditions

The library keeps asking one question: can the variables of a rule take natural values, each one within a range, so that the
condition holds? The reader asks it about what a word gave, the compiler about every value, `generate` about the values that
it may still choose. `LinearConstraintSolver` answers, and `ConditionAnswers` remembers.

## How it answers

Variables that have a single value are replaced by it. The others are unknowns.

1. Negations go down to the comparisons, which absorb them: `not (t <= 0)` is `-t + 1 <= 0`.
2. The alternatives are explored one after the other. What must hold in every case is checked first, and a branch without
   solution is abandoned at once.
3. In what is left, a list of comparisons that must all hold, the unknowns are eliminated one by one:
   - an unknown whose coefficients are all 1 or −1 is eliminated by pairing each of its lower bounds with each of its upper
     bounds. Over the integers this is exact for such coefficients: it is the exact shadow of the Omega test [P91];
   - any other unknown is eliminated by Cooper's method [C72]. Once its coefficient is brought to 1, which adds a condition of
     divisibility, a solution exists only if one stands just above a lower bound, within a known distance, and those values
     are tried.

Both steps keep the question equivalent, so the answer is yes exactly when there is a solution.

## Limits

| Exception | When |
|---|---|
| `SolverLimitExceeded` | the question takes more steps than its budget, or has more than 128 unknowns |
| `std::overflow_error` | a coefficient leaves the 64-bit range |

The budget is 20 million steps, about a second, when `accepts` cannot do without the answer. It is 100 000 steps when a
pattern is compiled: the compiler does without. In practice, what is too hard is several remainders joined by `or` or `!=` on
variables that the word leaves free.

## Tests

The solver is compared with plain enumeration on 1500 random conditions (`tests/LinearConstraintSolverTests.cpp`). It was
also compared once with Z3 on 20 000 of them: no answer differed, and it gave up on 576.

## Sources

- **[P91]** W. Pugh, *The Omega test: a fast and practical integer programming algorithm for dependence analysis*, 1991.
- **[C72]** D. C. Cooper, *Theorem proving in arithmetic without multiplication*, Machine Intelligence 7, 1972.
- Both methods are presented in M. Norrish, *Complete integer decision procedures as derived rules in HOL*.
  <https://www.trustworthy.systems/publications/nicta_full_text/2138.pdf>
