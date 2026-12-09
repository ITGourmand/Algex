# The algex command

```sh
algex 'a{n}b{m}a{p}' --where 'p == n + m' -x words.txt     # whole lines that satisfy the condition
algex '^(\w+,){c}\w+$' -V data.csv                          # print c for every line
algex '(?<n>\d+):.{n},' -o -V stream.txt                   # every netstring, with its length
algex 'a{n}b{n}c{n}' --explain aaabbcc                      # why it does not match
algex 'x{n}y{2*n}' -g 5                                     # 5 examples
algex 'a{n}b{n}' -G 4                                       # 4 counter-examples, with the reason
algex '(a|bc)*d' --disassemble                              # the compiled program
algex 'a{n}b{m}a{p}' --where 'p == n + m and p < n' --check # contradictions found at compile time
```

```text
$ algex 'a{n}b{m}a{p}' --where 'p == n + m' --explain aaabbbaaaa
✗ "aaabbbaaaa" does not match — blocked at position 6
  aaabbb▸aaaa
  • `a{p}` needs 6 repetitions of 'a', only 4 available here
    with n = 3, m = 3, p = 6 (deduced from `p == n + m`)

$ algex '(?<a>\d+)\+(?<b>\d+)=(?<c>\d+)' --where 'c == a + b' --explain 12+30=43
✗ "12+30=43" does not match — blocked at position 8
  12+30=43▸
  • `(?<c>\d+)` read 43, but c = 42 (deduced from `c == a + b`)
    with a = 12, b = 30, c = 42 (deduced from `c == a + b`)
```

The text is read as UTF-8 characters ([the Unicode mode](syntax.md#1-the-base-classic-regexes)); `-b/--bytes`
reads raw bytes instead, for binary files or other encodings.

Options: `-W/--where`, `-x`, `-i`, `-b/--bytes`, `-v`, `-o`, `-n`, `-c`, `-V/--show-variables`, `--color`, `-e/--explain`,
`-g/--generate`, `-G/--counter-examples`, `--max-length`, `--seed`, `--budget`, `--disassemble`, `--check`,
`--no-warnings`, `--version`. The warnings of the analysis ([section 7](syntax.md#7-what-the-compiler-checks)) are printed on stderr, before the results.
Without a file, or for a file named `-`, the standard input is read (in binary on Windows too). Exit status as in
grep: 0 = found, 1 = nothing, 2 = error — a file that cannot be read (a directory, a missing file: the reason is
printed and the other files are still searched) or a line skipped because it exceeded `--budget` (10,000,000
backtracks by default; the line is named on stderr).
