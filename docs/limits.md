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
- The memo that keeps a pure regex polynomial cannot be used once variables are involved: an algebraic pattern
  **that fails** with a non-linear condition can take quadratic work, and a loop whose iterations can split the
  same text in many ways explodes like `(a|a)*` in a classic engine. `(?:a{c[]})*b` with `sum(c) == 3` tries every
  composition of the run of `a` (2²⁹ of them for 30 letters) before giving up on a start. The command line stops
  after 10,000,000 backtracks per line; the libraries have no limit unless you set one (`MatchLimits::maximumBacktracks`,
  `max_backtracks=` in Python, `maxBacktracks` in JavaScript). Separate the iterations (`(?:a{c[]};)*`) when you can.
  When backtracking gets expensive and no memo applies, the automaton is asked once whether the text can match at
  all: a whole match or a search it rules out is answered "no match" at once, budget or not.
- **Empty iterations**: a loop runs the iterations it owes even when they match nothing (`(?:x?){3}` on `x`), as
  Python and ECMAScript do. Once such an iteration has changed nothing — no capture, no variable, no list — the
  following ones are not run one by one, whatever the count: `(?<n>\d+):(?:x?){n}` answers at once on
  `999999999999:`, with the same result as running them all. Iterations that match nothing and still change
  something every time (a body that pops what it pushes, captures that alternate through a back-reference) cannot
  be skipped: when their loop owes more than 1,048,576 iterations, or after 16,777,216 of them in one call, each
  costs one unit of the backtracking budget.
- **Lists** hold at most 65,536 values plus 64 per byte of the text; one more makes the path fail, and `--explain`
  says so. Only a list filled with empty values can get there: `(?<n>\d+):(?:(?<c[]:str>\w*),?){n}` on
  `999999999999:a,b`.
- **A count still unknown when its loop runs** is measured: the loop then counts the iterations that consume, and
  rejects the empty ones. `(?<m>\d)(?:x?){n}y` with `n == m` matches `2xy` (n is known before the loop: one `x`,
  one empty iteration); `(?:x?){n}y(?<m>\d)` matches `xxy2` and not `xy2`. Let the number come first when empty
  iterations must count.
- **Integers** are exact up to 65,536 bits (about 19,700 decimal digits); `isPrime` accepts 4,096 bits. Reading
  or computing a larger number makes the path fail, and `--explain` says so. Converting a number of thousands of
  digits costs time quadratic in its length: a search that must try such a number at many start positions slows
  down accordingly (about 30 ms for a failing search over two 1,000-digit numbers).
- **Nesting**: 250 levels of groups in a pattern; 100 levels of parentheses and 1,000 levels of operations in a
  condition. The deepest accepted pattern or condition needs less than 200 KiB of stack (GCC and Clang builds):
  it fits in the 512 KiB stack of a secondary thread on macOS.
- **Case**: `(?i)` follows the simple case folding of Unicode, as ECMAScript does: `(?i)i` does not match `İ`, nor
  `(?i)ı` match `I` (Python's `re` adds these). `upper` and `lower` keep a character whose full mapping has several
  characters: `lower("İ")` stays `İ` and `upper("ᾳ")` stays `ᾳ`, where the simple Unicode mappings give `i` and `ᾼ`.
