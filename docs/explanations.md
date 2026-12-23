# Explanations

`Pattern::explain(word)` says why a pattern accepts a word or refuses it, for whoever debugs a pattern. `accepts` pays
nothing for it. The examples are about this report:

```
Report = (<Line>|<Comment>)*
  Line = <Word>: <Bar>\n
    Word = \w+
    Bar = \[={n}-{m}\] where n + m == 10
  Comment = #[^\n]*\n
```

## An accepted word

```
accepted
    Report "# build status\ncpu: [=======---]\n"
      Comment "# build status\n"
      Line "cpu: [=======---]\n"
        Word "cpu"
        Bar "[=======---]" with n = 7, m = 3
```

Each line is a rule, what it read and the values of its variables, with the rules that it called below it. When there are
several ways to read the word, one of them is shown. Rules that read nothing are left out, and beyond a hundred rules the
text only says how many are left.

## A refused word

```
refused at line 2, column 4: ` ` cannot come here
    ram : [==========]
       ^
    Word from column 1 expects `\w`
    Line from column 1 expects `:`
```

The place is the furthest one that any way to read the word reaches. The mistake itself may stand before it, where nothing
looked wrong yet. Below come the conditions that stopped the word, then what each rule expected there, the innermost first:

```
refused at line 1, column 17: `=` cannot come here
    cpu: [===========]
                    ^
    Bar from column 6 with n >= 11: n + m == 10 cannot hold
    Bar from column 6 with n = 10, m = 0 expects `]`
```

A condition is told on the turn that is one too many, not at the end of the rule. At most five conditions and five rules are
listed.

## How it works

`WordExplainer` reads the word again, as [reader.md](reader.md) says, without the shortcuts that lose what has to be told:
every written rule is called, every variable is counted to the end, and every reading is kept with the one that it comes
from. For an accepted word, the readings are followed back from the end. For a refused one, the conditions that failed at the
furthest place are taken as true, one step more is tried, and the conditions that this step needed are the ones to tell.
`ExplanationText` then writes the text.

This is slower than `accepts`: 0.1 s for a million characters of plain lines, 0.7 s for ten thousand characters of
`a{n}b{m}a{p}` with `p == n + m`. Beyond ten million readings or a gigabyte, the text gives the answer and the place only.

The tests (`tests/ExplanationTests.cpp`) check every explanation of random patterns: the lines of an accepted word against
the definition of a pattern, and the place, the expectations and the conditions of a refused one against the words that the
pattern accepts.
