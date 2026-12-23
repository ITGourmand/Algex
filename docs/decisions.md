# Design decisions

Why the language and the library are the way they are. Most of these choices follow one principle: **where a rule could
reasonably be read in two ways, it is refused.** An error can be lifted later without changing any valid rule; a meaning
chosen too early cannot be taken back.

**D1. A variable belongs to one call of a rule.** Each call chooses its own values, so every rule is a language by itself. A
variable shared by the whole pattern would make the meaning of a rule depend on who calls it. With values passed to rules, no
algorithm could tell whether a pattern accepts a word ([theory.md](theory.md), section 4).

**D2. No repetition counted by a variable inside a loop.** In `(a{n}b){m}`, one `n` for the whole loop or one for each turn?
The first would multiply two variables (theory.md, section 4). The second is written with a rule, which takes a new value at
each call: `<Line>*` with `Line = a{n}b`. The cost: a table with any number of rows that all have the same number of cells
cannot be written. With a fixed number of rows it can: `(<Cell>{c}<Last>){3}`.

**D3. Every variable of a condition has a value on every path.** Whether `a{n}|x where n >= 5` accepts `x` has three
defensible answers. Once the branch is a rule of its own, there is one.

**D4. Conditions have `and`, `or` and `not`, and variables of their own.** With these the remainder `%` is only a notation. A
variable that counts nothing is declared by `(){q}`, so that a misspelled name is an error.

**D5. The star is not in the kernel.** `x*` is a rule `R = x{n}` without condition. The kernel has five constructions, and a
recognizer has five things to get right.

**D6. An expression is written like a regular expression.** Every character stands for itself, spaces included, and
`<Name>` calls a rule. An earlier notation put characters between quotes; the language extends regular expressions, and
should read like them. A notation of theirs that means nothing here is an error.

**D7. Matching says yes or no.** No search inside a text, no captured group: a set of words has no order and no first match.
The one addition is `explain`, on request, for whoever debugs a pattern.

**D8. A rule is three strings, and rules are objects of the program.** No file format and no text with several rules in it.
A `Rules` refers to the rules it was given, so that changing one of them is enough.

**D9. Errors and warnings are values.** The library never prints anything. What `compile` returns prints in the format of a
compiler, so a terminal or an editor leads to the line of the call. Something that compiles and looks like a mistake is a
warning, not an error: `Line*` may be what its author wants.

**D10. The rule is the only scope.** A part that needs variables or a condition of its own is a rule, and it is called.

**D11. A name is found in the `Rules` where it is written.** Two rules of the same name live side by side in two different
`Rules`. Two of them in the same `Rules` are an error, since `<Word>` could be either.

**D12. A `Rule` calls no rule but itself.** It is a leaf of the tree; to call other rules it becomes a `Rules`. A rule that
calls itself may match no word at all, as `\[<Group>\]` does, so the compiler looks for these rules and warns.

**D13. A `Rules` keeps its rules alive.** A function may build rules and return the `Rules` that calls them. Rules that call
one another in a circle are freed together, once the program reaches none of them.

**D14. A compilation reports as much as it can be sure of.** It gives the first mistake of every string, and not one mistake
in all. What follows a mistake in the same string is not reported: a wrong message costs more than a late one.

**D15. A pattern gives examples of its words.** The first ones, in order, show the edge cases; the ones drawn at random look
like real data. One seed gives one list on every system.

**D16. A word is read once, from left to right.** The other ways were a table of every part of the word, which stops at a few
thousand characters, and trying one reading after the other, whose time can double at each character. This one reads files of
several million characters ([reader.md](reader.md)).

**D17. Python and JavaScript have the classes of C++, under the same names.** One documentation holds for the three. A
refused pattern is an object that says so, as `std::expected` is, and not an exception.
