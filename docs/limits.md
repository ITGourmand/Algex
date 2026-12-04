# Known limits and leads

- **Unicode**: the general categories (`\p{L}`) are supported, the scripts (`\p{Greek}`) and the other binary
  properties are not; `\d` stays `[0-9]` on purpose. Case folding is simple (one character to one character): `ß`
  does not match `ss`. Grapheme clusters are not considered: `.` takes one code point, so `é` written as `e` plus a
  combining accent takes two.
- **Platforms**: a release needs the Linux builds (command line and wheels), the Windows command line, the
  WebAssembly package and the source distribution. The macOS and Linux ARM64 command lines and the macOS, Windows
  and Pyodide wheels do not hold a release back: if one fails, the release is published without it, the run turns
  red and the release notes name what is missing. The Intel macOS runner of GitHub Actions is the last one and stays
  until the autumn of 2027.
- **Lookbehind** needs a bounded length (`(?<=ab|c)`, `(?<=\w{1,3})`, `(?<=.)`): `*`, `+` and `{n,}` are refused
  inside, and each possible start is tried, the farthest first.
- The automaton does not handle anchors inside the pattern, lookarounds or atomic groups exactly: for those, it is
  only a prefilter and the engine decides (with its memo, in polynomial time for a pure regex).
- A DFA can need exponentially many states (`(a|b)*a(a|b){14}`): the cache is then cleared, and after too many
  clearings in one call the engine takes over.
- An algebraic pattern **that fails** with a non-linear condition can take quadratic work;
  `MatchLimits::maximumBacktracks` bounds that cost.
