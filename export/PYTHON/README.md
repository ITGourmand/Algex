# Algex for Python

Regular expressions that can count, read numbers and check conditions: `a{n}b{n}c{n}`, a length followed by that many
bytes, `c == a + b` between captured numbers. A C++26 engine with the shape of `re`.

```python
import algex

netstring = algex.compile(r"(?<n>\d+):(?<data>.{n}),")
match = netstring.search("xx 3:abc,5:hello,")
match.span(), match["data"], match.variables      # (3, 9) 'abc' {'n': 3}

addition = algex.compile(r"(?<a>\d+)\+(?<b>\d+)=(?<c>\d+)", where="c == a + b")
addition.matches("12+30=42")                      # True
print(addition.explain("12+30=43"))               # where and why it fails
addition.examples(5), addition.counter_examples(5)
```

- `fullmatch`, `search`, `finditer` (lazy), `matches`, `contains`, `explain`, `examples`, `counter_examples`;
  variables come back typed (`int`, `str`, `list[int]`, `list[str]`).
- A `str` pattern reads characters, as `re` does: `.{3}` matches `"été"`, `\w+` takes `"déjà"`, `\p{Lu}` and `(?i)`
  know every letter, `len(w)` counts characters. A `bytes` pattern reads bytes; `unicode=` chooses explicitly.
- `str` and `bytes`, thread-safe patterns (the GIL is released on long texts), typed like `re`: `Pattern[str]`,
  `Match[bytes]`.
- Wheels for Linux (glibc and musl, x86-64 and ARM64), macOS and Windows; one stable-ABI wheel serves Python 3.12 and
  later.

Documentation: <https://itgourmand.github.io/Algex/docs/python.html>; syntax: <https://itgourmand.github.io/Algex/docs/syntax.html>;
source and the C++, JavaScript and command-line versions: <https://github.com/ITGourmand/Algex>.
Try it in the browser: <https://itgourmand.github.io/Algex/>.
