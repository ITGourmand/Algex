# How a word is read

`Pattern::accepts` goes through the word once, from left to right, and follows every way to read it at the same time. It
gives the answers of [semantics.md](semantics.md) and nothing else.

| When | Code |
|---|---|
| once, when the pattern is compiled | `JoinedBlocks`, `ReadingPlan`, `WordBeginnings`, `ReadingSteps` |
| for each word | `WordReader`, `CountingSteps`, `Readings`, `Calls`, `PlaceSets`, `ConditionAnswers` |

## 1. The idea

A **reading** is one way to read the characters seen so far. Three things tell it from the others: the call of a rule in
which it is, the place where it stands in this rule, and what it counted. Two readings that agree on the three go on in the
same way, so they are one. The reader keeps the set of its readings; each character leads them to other ones, or nowhere.
The word is accepted when a reading ends the start rule after the last character.

Take `a{n}[ab]*c{n}` and the word `aabcc`:

| Read | Where the readings stand |
|---|---|
| nothing | before the first block |
| `aa` | in the first block, which counted 2; in `[ab]*`, with n = 0 or 1 |
| `aab` | in `[ab]*`, with n from 0 to 2 |
| `aabc` | in the last block, which counted 1, with n from 0 to 2 |
| `aabcc` | in the last block, which counted 2: the rule may end, with n = 2 |

This is Earley's algorithm [E70] with counts. A rule that is reached at a position is called once there, whoever asks for
it, and its end sends on everyone who waits for it.

## 2. What is prepared when the pattern is compiled

- **Neighbouring blocks become one.** `a{n}a{m}` reads like `a{t}` with `t == n + m`, so the word gives one number instead of
  every way to share its letters. This is done when the solver answers quickly.
- **Most calls disappear.** Only a rule that comes back to itself has to be called. The others are written in the place of
  their calls, unless they are long. A pattern without recursion and without counts is read like a regular expression.
- **A rule that ends with a call to itself is a loop**: `List = <Item>,<List>|<Item>`.
- **Only what a condition asks for is counted**, and no further than it can matter.
- **Branches that begin alike are read together**, as the words of a dictionary.
- **The characters that may come next are known** at each place. The reader looks at the next character before anything that
  costs: a call, the end of a block, a condition.

## 3. How the counts are carried

**A count is a range.** Readings that differ by one count, with no gap between its values, are put together. In the example
above, the readings in `[ab]*` are one, whatever the length of the first block.

**A condition is checked as soon as nothing more is counted**, and the counts are then forgotten. When every count has one
value, this is a calculation; otherwise the [solver](solver.md) answers.

**A turn that takes no character** changes no word and shows that there may be any number of turns, so the count becomes
"this many or more". Empty turns and empty rules are the delicate point of this family of algorithms [AH02, K23]; here, a
turn or a rule that read nothing is told from one that read something.

**A rule that ends with another call does not wait for it**: the reading that waits for the first is made to wait for the
second. Leo [L91] uses such a shortcut to make Earley's algorithm linear on every LR(k) grammar.

## 4. Memory

Where nothing is counted, the places of the readings say everything. Such a set of places gets a number, and where each
character leads it is remembered: ordinary text then costs one look in a table for each character. Calls that nobody can come
back to are let go. Most texts are read in a few megabytes, whatever their length.

## 5. Limits

A word has no greatest length, and a limit never gives a wrong answer: the reader throws.

| Exception | When |
|---|---|
| `TooManyReadings` | the readings kept at one time take more than a gigabyte |
| `SolverLimitExceeded` | a condition takes the solver more than 20 million steps, or bears on more than 128 variables whose values the word does not fix |
| `std::overflow_error` | a coefficient leaves the 64-bit range |

A gigabyte is about nine million parentheses open at the same time.

## 6. Cost

With n the length of the word, a pattern without recursion and without counts takes a time proportional to n. With recursion,
the bounds are those of Earley's algorithm: n³ at worst, n² when no word can be read in two ways, n for many grammars. Each
count that has to be carried may multiply the readings by n; ranges and joined blocks are there to avoid it.

Measured with `make benchmark`, on one core of a Xeon at 2.3 GHz:

| Pattern | 100 characters | 10 million |
|---|---|---|
| lines of text, `[^\n]*(\n[^\n]*)*` | 5 µs | 0.05 s |
| the tokens of a program, seven rules | 9 µs | 0.05 s |
| JSON, seven rules that call one another | 10 µs | 0.3 s |
| the report of the README | 6 µs | 0.25 s |
| `S = \(<S>\)<S>\|()`, parentheses side by side | 11 µs | 1.0 s |
| the same, one inside the other | 10 µs | 1.8 s |
| `a{n}b{n}c{n}` | 2 µs | 0.2 s |
| `a{n}b{m}a{p}` with `p == n + m` | 7 µs | 0.45 s |

What takes long:

- **a rule that reads one text in many ways**: `E = <E>\+<E>|1` takes 0.1 s on 1000 characters and 1 s on 2000;
- **a count that starts at many places**: `[ab]{n}b[ab]*c[ab]{n}` takes 2 s on 30 000 characters, `.*a.{5000}` 5 s on 20 000.

## 7. How it is tested

The answers are compared with a program that applies the equations of semantics.md as they are written, on every word up to
some length: for the patterns of the documentation, for random sets of rules and for random kernels
(`tests/EquationsTests.cpp`). Longer words are compared with a second recognizer, slow and simple
(`tests/tools/ReferenceRecognizer.hpp`). Other tests check that the time follows the length of the word, and that the memory
does not. More than 90 million questions were asked in this way outside the repository; the reader and the equations agreed on
all of them.

## Sources

- **[E70]** J. Earley, *An efficient context-free parsing algorithm*, Communications of the ACM 13(2), 1970.
- **[L91]** J. Leo, *A general context-free parsing algorithm running in linear time on every LR(k) grammar without using
  lookahead*, Theoretical Computer Science 82, 1991.
- **[AH02]** J. Aycock, N. Horspool, *Practical Earley parsing*, The Computer Journal, 2002.
  <https://webhome.cs.uvic.ca/~nigelh/Publications/PracticalEarleyParsing.pdf>
- **[K23]** J. Kegler, *Marpa and nullable symbols*, 2023. <https://arxiv.org/abs/2303.04093>
