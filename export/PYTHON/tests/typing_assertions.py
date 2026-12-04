"""Static typing checks of the stubs, run by pyright in the CI (pytest does not collect this file)."""

# pyright: strict, reportUnnecessaryTypeIgnoreComment=true

from typing import Any, assert_type

import algex

text_pattern = algex.compile(r"(?<n>\d+):(?<data>.{n}),")
assert_type(text_pattern, algex.Pattern[str])
bytes_pattern = algex.compile(rb"(?<n>\d+)")
assert_type(bytes_pattern, algex.Pattern[bytes])
assert_type(text_pattern.pattern, str)

match = text_pattern.search("xx 3:été,")
assert_type(match, algex.Match[str] | None)
if match is not None:
    assert_type(match.group(), str)
    assert_type(match[0], str)
    assert_type(match.group("data"), str | Any)
    assert_type(match.group(1, "data"), tuple[str | Any, ...])
    assert_type(match.groups(""), tuple[str, ...])
    assert_type(match.groupdict(), dict[str, str | Any])
    assert_type(match.span("data"), tuple[int, int])
    assert_type(match.string, str)
    assert_type(match.re, algex.Pattern[str])
    assert_type(match.variables, dict[str, Any])

for found in bytes_pattern.finditer(b"12 34"):
    assert_type(found.group(), bytes)
assert_type(next(text_pattern.finditer("3:abc,", 0)), algex.Match[str])
assert_type(algex.compile(b".", unicode=True), algex.Pattern[bytes])
assert_type(algex.compile(".", unicode=None).unicode, bool)

explanation = text_pattern.explain("3:ab,")
assert_type(explanation.match, algex.Match[str] | None)
assert_type(text_pattern.examples(3), list[str])
assert_type(algex.Pattern("a{n}", "n > 1", ignore_case=True), algex.Pattern[str])

text_pattern.search(b"bytes")  # pyright: ignore[reportArgumentType]
algex.compile("a", unicod=True)  # pyright: ignore[reportCallIssue]
