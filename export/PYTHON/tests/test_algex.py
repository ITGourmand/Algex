import pickle
import re
import sys
import threading
from pathlib import Path

import pytest

import algex

NETSTRING = r"(?<n>\d+):(?<data>.{n}),"


def test_version_comes_from_the_version_file():
    version_file = Path(__file__).resolve().parents[3] / "VERSION"
    assert algex.__version__ == version_file.read_text().strip()


def test_compile_exposes_the_pattern():
    pattern = algex.compile("a{n}(?<tail>b+)", where="n > 1", ignore_case=True)
    assert isinstance(pattern, algex.Pattern)
    assert pattern.pattern == "a{n}(?<tail>b+)"
    assert pattern.where == "n > 1"
    assert pattern.groups == 1
    assert pattern.groupindex == {"tail": 1}
    assert pattern.variables == ["n"]
    assert (pattern.ignore_case, pattern.multiline, pattern.dot_all, pattern.verbose) == (True, False, False, False)
    assert repr(pattern) == "algex.compile('a{n}(?<tail>b+)', where='n > 1', ignore_case=True)"
    assert repr(algex.Pattern("x")) == "algex.compile('x')"


def test_fullmatch_search_and_finditer():
    pattern = algex.compile(NETSTRING)
    match = pattern.search("xx 3:abc,5:hello,")
    assert match is not None
    assert match.span() == (3, 9)
    assert match.group() == match[0] == "3:abc,"
    assert match.group("data") == match["data"] == match[2] == "abc"
    assert match.group(1, "data") == ("3", "abc")
    assert match.groups() == ("3", "abc")
    assert match.groupdict() == {"n": "3", "data": "abc"}
    assert match.variables == {"n": 3}
    assert match.re is pattern
    assert match.string == "xx 3:abc,5:hello,"
    assert repr(match) == "<algex.Match object; span=(3, 9), match='3:abc,', variables={'n': 3}>"
    assert pattern.fullmatch("3:abcd,") is None
    assert pattern.fullmatch("4:abcd,").variables == {"n": 4}
    found = pattern.finditer("3:abc,5:hello,2:zz,")
    assert iter(found) is found
    assert [m.group("data") for m in found] == ["abc", "hello", "zz"]
    assert pattern.search("3:abc,5:hello,", pos=1).group() == "5:hello,"
    assert pattern.matches("3:abc,") and not pattern.matches("3:abc,x")
    assert pattern.contains("..3:abc,..") and not pattern.contains("3:ab,")


def test_variables_are_typed():
    assert algex.compile(r"(?<w>[a-z]+)-\k{reverse(w)}").fullmatch("abc-cba").variables == {"w": "abc"}
    assert algex.compile(r"(?<t:int>[+-]?\d+)", "t < 0").fullmatch("-12").variables == {"t": -12}
    assert algex.compile(r"(?:a{c[]}b)*", "sum(c) == 5").fullmatch("aabaaab").variables == {"c": [2, 3]}
    words = algex.compile(r"(?:(?<w[]>[a-z]+);)*", "w[0] == reverse(w[-1])").fullmatch("abc;x;cba;")
    assert words.variables == {"w": ["abc", "x", "cba"]}
    assert algex.compile(r"\((?:[^()]|(?R))*\)").matches("(a(b)(c(d)))")
    assert algex.compile("a{n}b{m}a{p}", "p == n + m").fullmatch("aabbbaaaaa").variables == {"n": 2, "m": 3, "p": 5}


def test_lists_are_stacks():
    brackets = algex.compile(r"""(?:(?<o[]>[(\[{])|(?<c[]>[)\]}])(?{ contains("()[]{}", o + c) })(?<-o>)|[^()\[\]{}])*""", "count(o) == 0")
    assert brackets.fullmatch("([]{x})").variables == {"o": [], "c": ["]", "}", ")"]}
    assert brackets.fullmatch("([)]") is None
    assert "the list o is empty, nothing to pop" in str(algex.compile(r"(?:(?<o[]>\()|(?<-o>\))|x)*").explain("x)"))


def test_groups_that_did_not_participate():
    match = algex.compile("(a)|(b)").fullmatch("a")
    assert match.group(2) is None
    assert match.start(2) == match.end(2) == -1
    assert match.span(2) == (-1, -1)
    assert match.groups(default="") == ("a", "")
    with pytest.raises(IndexError):
        match.group(3)
    with pytest.raises(IndexError):
        match.group("missing")
    with pytest.raises(IndexError):
        match.start(-1)


def test_bytes_subjects_give_bytes():
    pattern = algex.compile(rb"(?<n>\d+):(?<data>.{n}),")
    assert pattern.pattern == rb"(?<n>\d+):(?<data>.{n}),"
    match = pattern.fullmatch(b"2:\xff\xfe,")
    assert match.group("data") == b"\xff\xfe"
    assert match.variables == {"n": 2}
    assert algex.compile(NETSTRING).fullmatch(b"1:x,").group() == b"1:x,"
    text = algex.compile(r"(?<w>.+)!", "len(w) == 1").fullmatch(b"\xc3\xa9!")
    assert text.variables == {"w": b"\xc3\xa9"}
    assert algex.compile(r"(?<w>.+)!", "len(w) == 2", unicode=False).fullmatch(b"\xc3\xa9!") is not None


def test_str_offsets_are_code_points():
    pattern = algex.compile(NETSTRING)
    text = "é 2:ab,"
    match = pattern.search(text)
    assert match.span() == (2, 7)
    assert text[match.start():match.end()] == match.group() == "2:ab,"
    assert pattern.fullmatch("1:é,").group("data") == "é"
    assert pattern.fullmatch("2:é,") is None
    assert algex.compile(NETSTRING, unicode=False).fullmatch("2:é,").group("data") == "é"
    stream = "é1:a,1:b,"
    assert pattern.search(stream, pos=5).span() == (5, 9)
    assert pattern.search(stream, pos=1).span() == (1, 5)
    assert algex.compile(r"(?<w>[^!]+)!", "len(w) == 1").fullmatch("é!").variables == {"w": "é"}
    assert algex.compile(r"(?<w>[^!]+)!", "len(w) == 2", unicode=False).fullmatch("é!").variables == {"w": "é"}


def test_explanations():
    failure = algex.compile("a{n}b{n}c{n}").explain("aaabbcc")
    assert not failure.matched
    assert failure.match is None
    assert failure.blocked_at == 3
    assert failure.details and all(isinstance(detail.reason, str) for detail in failure.details)
    assert "does not match" in str(failure)
    assert failure.summary.startswith("no match")
    success = algex.compile("a{n}b{n}").explain("aabb")
    assert success.matched
    assert success.match.variables == {"n": 2}
    budget = algex.compile("(?<a>\\d+)\\+(?<b>\\d+)=(?<c>\\d+)", "c == a + b").explain("12+30=43")
    assert any("c = 42" in line for detail in budget.details for line in detail.variables)


def test_examples_and_counter_examples():
    pattern = algex.compile("x{n}y{2*n}")
    examples = pattern.examples(5)
    assert len(examples) == 5 and all(pattern.matches(example) for example in examples)
    assert pattern.examples(5) == examples
    counter = algex.compile("a{n}b{n}")
    wrong = counter.counter_examples(4, max_length=10)
    assert wrong and all(not counter.matches(text) and len(text) <= 10 for text in wrong)


def test_compile_errors_say_where():
    with pytest.raises(algex.CompileError) as raised:
        algex.compile("a{n}", "n >")
    error = raised.value
    assert isinstance(error, ValueError) and isinstance(error, algex.AlgexError)
    assert (error.msg, error.pos, error.source) == ("incomplete expression", 3, algex.Source.CONDITION)
    assert (error.pattern, error.where) == ("a{n}", "n >")
    assert "position 3" in str(error) and "^" in str(error)
    copy = pickle.loads(pickle.dumps(error))
    assert (copy.msg, copy.pos, copy.source, str(copy)) == (error.msg, error.pos, error.source, str(error))
    with pytest.raises(algex.CompileError) as raised:
        algex.compile("é(")
    assert raised.value.source == algex.Source.PATTERN
    assert raised.value.pos == 1
    assert str(raised.value).endswith("position 1: missing `)` to close this group\n  é(\n   ^")


def test_diagnostics():
    diagnostics = algex.compile("a{n}", "n > 2 and n < 1").diagnostics
    assert len(diagnostics) == 1
    diagnostic = diagnostics[0]
    assert diagnostic.severity == algex.Severity.WARNING
    assert diagnostic.source == algex.Source.CONDITION
    assert diagnostic.position == 0
    assert "contradict" in diagnostic.message
    assert str(diagnostic) == diagnostic.description
    assert algex.compile("a{n}b{n}").diagnostics == []


def test_budget():
    pattern = algex.compile("a{n}b{m}a{p}", "p == n + m + 1")
    text = "a" * 3000 + "b" * 3000 + "a" * 3000
    with pytest.raises(algex.BudgetExceeded):
        pattern.matches(text, max_backtracks=1000)
    with pytest.raises(algex.AlgexError):
        pattern.fullmatch(text, max_backtracks=1000)


def test_patterns_pickle():
    pattern = algex.compile("a{n}b{m}a{p}", "p == n + m", multiline=True)
    copy = pickle.loads(pickle.dumps(pattern))
    assert repr(copy) == repr(pattern)
    assert copy.fullmatch("abaa").variables == {"n": 1, "m": 1, "p": 2}


def test_wrong_argument_types():
    pattern = algex.compile("a")
    with pytest.raises(TypeError):
        pattern.fullmatch(42)
    with pytest.raises(TypeError):
        algex.compile(None)
    with pytest.raises(TypeError):
        pattern.matches("a", max_backtracks=-1)


@pytest.mark.skipif(sys.platform == "emscripten", reason="Pyodide has no threads")
def test_threads_share_a_pattern():
    pattern = algex.compile(NETSTRING)
    text = "3:abc,5:hello," * 20000
    expected = sum(1 for _ in pattern.finditer(text))
    counts = []

    def count_matches():
        counts.append(sum(1 for _ in pattern.finditer(text)))

    threads = [threading.Thread(target=count_matches) for _ in range(8)]
    for thread in threads:
        thread.start()
    for thread in threads:
        thread.join()
    assert counts == [expected] * 8 and expected == 40000


def test_disassemble():
    assert "Match" in algex.compile("ab").disassemble()


def test_str_patterns_read_characters_by_default():
    pattern = algex.compile(NETSTRING)
    match = pattern.search("x 3:été,")
    assert pattern.unicode and match is not None
    assert (match["data"], match.span(), match.span("data")) == ("été", (2, 8), (4, 7))
    assert algex.compile(r"[à-ü]+\W").fullmatch("éèü€") is not None
    assert algex.compile(r"(?<w>\w+) (?<n>\d+)", "n == len(w)").fullmatch("déjà 4") is not None
    assert algex.compile(r"\p{Lu}\p{Ll}+\b").search("à Paris") is not None
    assert algex.compile("ÉTÉ", ignore_case=True).fullmatch("été") is not None
    assert algex.compile(".{3}", unicode=False).fullmatch("été") is None
    assert algex.compile("ÉTÉ", ignore_case=True, unicode=False).fullmatch("été") is None


def test_bytes_patterns_read_bytes_by_default():
    assert not algex.compile(b".{2}").unicode
    assert algex.compile(b".{2}").fullmatch(b"\xc3\xa9") is not None
    assert algex.compile(b".{2}", unicode=True).fullmatch(b"\xc3\xa9\xc3\xa9") is not None
    assert algex.compile(b"(?u).{2}").fullmatch(b"\xc3\xa9\xc3\xa9") is not None


def test_unicode_flag_is_kept_by_repr_and_pickle():
    assert repr(algex.compile("(?<w>.{3})", "len(w) == 3")) == "algex.compile('(?<w>.{3})', where='len(w) == 3')"
    pattern = algex.compile("a.", unicode=False)
    assert repr(pattern) == "algex.compile('a.', unicode=False)"
    assert repr(algex.compile(b"a.", unicode=True)) == "algex.compile(b'a.', unicode=True)"
    copy = pickle.loads(pickle.dumps(pattern))
    assert not copy.unicode and copy.fullmatch("a\xe9") is None
    older = algex.Pattern.__new__(algex.Pattern)
    older.__setstate__(("a.", "", False, False, False, False))
    assert not older.unicode and older.fullmatch("ab") is not None


def test_finditer_is_lazy():
    pattern = algex.compile(r"\w+")
    iterator = pattern.finditer("un deux trois")
    assert iter(iterator) is iterator
    assert next(iterator).group() == "un"
    assert [match.group() for match in iterator] == ["deux", "trois"]
    assert [match.span() for match in pattern.finditer("un deux trois", 3)] == [(3, 7), (8, 13)]
    huge = "mot " * 1_000_000
    first = next(pattern.finditer(huge))
    assert first.span() == (0, 3)


def test_patterns_and_matches_are_generic():
    assert algex.Pattern[str] is not algex.Pattern
    assert algex.Match[bytes].__origin__ is algex.Match
    assert algex.Explanation[str].__args__ == (str,)


def test_integers_have_no_64_bit_limit():
    addition = algex.compile(r"(?<a>\d+)\+(?<b>\d+)=(?<c>\d+)", where="c == a + b")
    for digits in [10, 19, 20, 50, 100, 150, 200, 300, 500, 1000]:
        a, b = "9" * digits, "8" * digits
        total = int(a) + int(b)
        assert addition.matches(f"{a}+{b}={total}")
        assert not addition.matches(f"{a}+{b}={total + 1}")
    match = addition.fullmatch("99999999999999999999+1=100000000000000000000")
    assert match.variables == {"a": 99999999999999999999, "b": 1, "c": 100000000000000000000}
    assert algex.compile(r"\k{2**100}").fullmatch(str(2**100))
    assert algex.compile(r"(?<n>\d+)", "isPrime(n)").fullmatch(str(2**127 - 1))
    huge = "9" * 20_000
    assert not algex.compile(r"(?<n>\d+)", "n > 0").fullmatch(huge)
    assert "integer too large" in str(algex.compile(r"(?<n>\d+)", "n > 0").explain(huge))


def test_finditer_follows_re_after_empty_matches():
    for pattern, text in [(r"|a", "a"), (r"x*", "abxd"), (r"\b|\w+", "ab cd"), (r"(?=a)|a", "aa"), (r"", "éa"), (r"(?!.)", "aébcAA")]:
        assert [m.span() for m in algex.compile(pattern).finditer(text)] == [m.span() for m in re.finditer(pattern, text)], pattern


def test_lone_surrogates_are_accepted():
    text = "a1\ud8002b\udcff.txt"
    assert [m.span() for m in algex.compile(r"\d").finditer(text)] == [(1, 2), (3, 4)]
    assert algex.compile(r"\.txt$").search(text).span() == (6, 10)
    assert algex.compile(r"(?<w:str>\w+)\.txt").search("\udcffname.txt").variables == {"w": "name"}
    assert algex.compile(r"(?<w:str>x\W)").search("ax\ud800b") is None
    with pytest.raises(algex.CompileError, match="invalid UTF-8"):
        algex.compile("x\ud800")


def test_typed_groups_and_single_quotes():
    assert algex.compile(r"(?<t:int>[+-]?\d+)").fullmatch("-12").variables == {"t": -12}
    assert algex.compile(r"(?<w:str>\w+)", where="w == 'ab'").fullmatch("ab")


def test_deep_nesting_is_an_error_not_a_crash():
    with pytest.raises(algex.CompileError, match="nested too deeply"):
        algex.compile("(" * 251 + "a" + ")" * 251)
    assert algex.compile("(" * 250 + "a" + ")" * 250).search("a")


def test_match_is_anchored_at_pos_like_re():
    for pattern, text, pos in [(r"\d+", "12ab", 0), (r"\d+", "ab12", 0), (r"\d+", "ab12", 2), (r"", "abc", 1), (r"a|ab", "abc", 0), (r"é+", "xéé", 1)]:
        found = algex.compile(pattern).match(text, pos)
        expected = re.compile(pattern).match(text, pos)
        assert (found and found.span()) == (expected and expected.span()), (pattern, text, pos)
    assert algex.compile(r"(?<n>\d+):(?<d>.{n})").match("3:abcdef").variables == {"n": 3}


def test_huge_counts_over_empty_iterations_answer_at_once():
    counted = algex.compile(r"(?<n>\d+):(?:x?){n}")
    assert counted.fullmatch("999999999999:").variables == {"n": 999_999_999_999}
    assert counted.search("ab 999999999999:xx cd").span() == (3, 18)
    assert algex.compile(r"(?:(?:x?){1000000}){1000000}").fullmatch("")
    assert algex.compile(r"(?:a|b|(?=a)){1000000000}$").search("abbb").span() == (0, 4)
    assert "blocked at position 13" in str(counted.explain("999999999999:z"))


def test_lists_are_bounded_by_the_text():
    fields = algex.compile(r"(?<n>\d+):(?:(?<c[]:str>)){n}")
    assert len(fields.fullmatch("65536:").variables["c"]) == 65536
    assert fields.fullmatch("999999999999:") is None
    assert "already holds 66368 values" in str(fields.explain("999999999999:"))
    with pytest.raises(algex.BudgetExceeded):
        algex.compile(r"(?<n>\d+):(?:(?<o[]:str>)(?<-o>)){n}").fullmatch("999999999999:", max_backtracks=100_000)


def test_a_list_holds_texts_or_counts_not_both():
    with pytest.raises(algex.CompileError, match="holds texts"):
        algex.compile(r"(?<c[]:str>a)x{c[]}")
    assert algex.compile(r"(?:(?<c[]>\d)x{c[]})*").fullmatch("1xx2x").variables == {"c": [1, 2, 2, 1]}


def test_conditions_that_fix_a_variable_alone_are_deduced_from_the_start():
    assert algex.compile(r"x(?{ n == 2 })(?:y?){n}z").fullmatch("xz").variables == {"n": 2}
    assert algex.compile(r"(?:x?){n}", where="n == 3").fullmatch("x").variables == {"n": 3}
    assert algex.compile(r"(a{n}|b)", where="n == 3").fullmatch("b").variables == {"n": 3}
    assert algex.compile(r"(?:x?){n}y", where="n == 10**15").fullmatch("y").variables == {"n": 10**15}
    assert algex.compile(r"a{n}", where="n == 3 and n == 4").search("aaaa") is None


def test_impossible_whole_matches_do_not_exhaust_the_budget():
    ambiguous = algex.compile(r"(?<n>\d+):(y)?(?:(?:(?:x|y|(?=x))|(x)?x*)){n+1,}")
    assert ambiguous.fullmatch("40:xy")
    assert ambiguous.fullmatch("40:xy ") is None
    assert ambiguous.fullmatch("40:xy ", max_backtracks=100_000) is None
