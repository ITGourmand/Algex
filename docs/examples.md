# Examples of words

`Pattern::generate(count, seed)` gives words that a pattern accepts. They show what the pattern means, words that its author
did not think of included, and they feed a program that has to read such words.

## 1. What is given

The words are all different, and as many as asked, or all of them when the pattern has fewer. The seed 0, the default, gives
the first words. Any other seed draws words at random, the same ones on every system for one version of the library.

```cpp
const auto address = Algex::Pattern::compile(R"(\w+@\w+\.(com|org))");
address->generate(3);       // "a@a.com"  "a@a.org"  "a@b.com"
address->generate(3, 6);    // "sUJvoTS@DV6w.com"  "z@AlNGmG.org"  "pp@N.com"
```

## 2. The first words

They go from the shortest to the longest and, for one length, in the order `a` to `z`, `A` to `Z`, `0` to `9`, the other
visible ASCII characters, the space, then everything else.

`FirstWords` fills a table by increasing length: for each part of a rule, the first words of this length that it matches,
with the values of the variables that go with them. It follows the equations of [semantics.md](semantics.md), and keeps only
as many words as were asked. The search ends when it has them, or when the table shows that there are no others: if its
longest word has m characters and nothing comes between m + 1 and 2m, nothing comes after.

## 3. The words drawn at random

`RandomWords` writes a word from left to right and chooses a branch, then a number of turns, whenever there is a choice.

- **Every branch has the same chance**, whatever the number of its words: `x|[a-z]{8}` gives `x` one time out of two.
- **Words stay small.** A repetition takes the fewest turns that its condition allows, or one of the next few numbers that it
  allows: under `n == 0 or n > 4`, no turn, or 5, or 6… When there are a hundred at most, any of them has a chance.
- **Words come to an end.** After 25 rules, the others take the shortest way. Where rules call themselves, this number is
  drawn for each word, and most often it is a small one: some words are simple, others nested.
- **Characters stay readable.** A set written by what it leaves out, as `[^\n]`, gives a visible ASCII character or a space.

When ten draws in a row give nothing new, the next ones may be larger, more and more so. When a hundred do, the first words
complete the list.

## 4. Limits

| Exception | When |
|---|---|
| `WordsOutOfReach` | the next word in order takes too long to find: the shortest one has tens of thousands of characters, or one condition ties many counts of the same letter. The message says how many words were found. |
| `SolverLimitExceeded`, `std::overflow_error` | a condition is too hard, as for `accepts` ([reader.md](reader.md), section 5) |

A draw does not go through the shorter words, so `a{n}` with `n == 1000000` is out of reach of the seed 0 and no trouble for
the others. A million words of `\w+` take 0.5 s in order and 3.5 s at random.
