import copy
import gc
import sys
import threading
import time
import unittest

import algex
from algex import Pattern, Rule, RulePart, Rules


def report_and_its_bar() -> tuple[Rules, Rule]:
    word = Rule("Word", r"\w+")
    comment = Rule("Comment", r"#[^\n]*\n")
    bar = Rule("Bar", r"\[={n}-{m}\]", "n + m == 10")
    line = Rules("Line", r"<Word>: <Bar>\n", word, bar)
    return Rules("Report", "(<Line>|<Comment>)*", line, comment), bar


def accepts(rules: Rule | Rules, word: str) -> bool:
    return Pattern.compile(rules).accepts(word)


class RuleTests(unittest.TestCase):
    def test_holds_three_texts(self) -> None:
        rule = Rule("Bar", "a{n}", "n > 1")
        self.assertEqual((rule.name(), rule.expression(), rule.condition()), ("Bar", "a{n}", "n > 1"))
        self.assertEqual(Rule("Word", r"\w+").condition(), "")

    def test_changes_with_its_setters(self) -> None:
        rule = Rule("Bar", "a{n}")
        rule.setName("Pair")
        rule.setExpression("é{m}")
        rule.setCondition("m == 2")
        self.assertEqual((rule.name(), rule.expression(), rule.condition()), ("Pair", "é{m}", "m == 2"))
        self.assertTrue(accepts(rule, "éé"))

    def test_copy_is_another_rule(self) -> None:
        rule = Rule("A", "a", "")
        for copied in (Rule(rule), copy.copy(rule)):
            rule.setExpression("b")
            self.assertEqual((copied.name(), copied.expression()), ("A", "a"))
            rule.setExpression("a")

    def test_gives_back_a_text_that_has_no_utf8_form(self) -> None:
        self.assertEqual(Rule("A", "a\ud800b").expression(), "a\ud800b")

    def test_calls_itself(self) -> None:
        self.assertTrue(accepts(Rule("S", r"\(<S>\)<S>|()"), "(())()"))


class RulesTests(unittest.TestCase):
    def test_calls_the_rules_it_was_given(self) -> None:
        report, _ = report_and_its_bar()
        self.assertTrue(accepts(report, "# build status\ncpu: [=======---]\n"))
        self.assertFalse(accepts(report, "ram: [=====----]\n"))

    def test_sees_the_changes_of_its_rules_at_the_next_compilation(self) -> None:
        report, bar = report_and_its_bar()
        before = Pattern.compile(report)
        bar.setCondition("n + m == 9")
        self.assertFalse(before.accepts("ram: [=====----]\n"))
        self.assertTrue(accepts(report, "ram: [=====----]\n"))

    def test_starts_with_a_copy_of_a_rule(self) -> None:
        start = Rule("S", "<A>{n}", "n == 2")
        rules = Rules(start, Rule("A", "a"))
        start.setCondition("n == 3")
        self.assertEqual(rules.condition(), "n == 2")
        self.assertTrue(accepts(rules, "aa"))

    def test_copy_was_given_the_same_rules(self) -> None:
        word = Rule("Word", "a")
        line = Rules("Line", "<Word>", word)
        for copied in (Rules(line), copy.copy(line)):
            copied.setExpression("<Word><Word>")
            word.setExpression("b")
            self.assertTrue(accepts(line, "b") and accepts(copied, "bb"))
            word.setExpression("a")

    def test_adds_and_removes_rules(self) -> None:
        a, b, other_a = Rule("A", "a"), Rules("B", "b"), Rule("A", "x")
        rules = Rules("S", "<A><B>")
        rules.add(a, b, a)
        self.assertTrue(accepts(rules, "ab"))
        self.assertEqual(rules.remove(a, other_a), 1)
        self.assertEqual(rules.remove(a, b), 1)
        self.assertEqual(rules.remove(), 0)
        rules.add(other_a, b)
        self.assertTrue(accepts(rules, "xb"))
        self.assertEqual((rules.remove("A"), rules.remove("A")), (1, 0))

    def test_keeps_alive_the_rules_it_needs(self) -> None:
        report, bar = report_and_its_bar()
        del bar
        gc.collect()
        self.assertTrue(accepts(report, "cpu: [=======---]\n"))

    def test_rules_may_call_one_another(self) -> None:
        group = Rules("Group", r"\[<List>\]")
        items = Rules("List", "(<Group>|x)*", group)
        group.add(items)
        self.assertTrue(accepts(items, "[x[]]x"))

    def test_takes_nothing_but_rules(self) -> None:
        a = Rule("A", "a")
        rules = Rules("S", "<A>")
        for wrong in ("A", None, 3):
            with self.assertRaises(TypeError):
                rules.add(a, wrong)  # type: ignore[arg-type]
        self.assertEqual(rules.remove(a), 0)
        with self.assertRaises(TypeError):
            Rules("S", "<A>", "A")  # type: ignore[call-overload]


class PatternTests(unittest.TestCase):
    def test_accepts_a_whole_word(self) -> None:
        pattern = Pattern.compile("a{n}b{m}a{p}", "p == n + m")
        self.assertTrue(pattern and pattern.has_value())
        self.assertTrue(pattern.error().empty() and pattern.warnings().empty())
        self.assertTrue(pattern.accepts("aabaaa"))
        self.assertFalse(pattern.accepts("aabaa"))

    def test_is_false_when_it_is_refused(self) -> None:
        refused = Pattern.compile("a{n")
        self.assertFalse(refused or refused.has_value())
        self.assertEqual(refused.error().size(), 1)
        for question in (refused.warnings, refused.show, lambda: refused.accepts("a"), lambda: refused.explain("a"), lambda: refused.generate(1)):
            with self.assertRaisesRegex(ValueError, r"(?s)this pattern was refused.*test_algex\.py:\d+: error: expression, column 4"):
                question()

    def test_reads_a_str_or_utf8_bytes(self) -> None:
        pattern = Pattern.compile("[é😀]{2}")
        self.assertTrue(pattern.accepts("é😀") and pattern.accepts("é😀".encode()))
        self.assertTrue(pattern.explain("é😀") == pattern.explain("é😀".encode()) == 'accepted\n    the pattern "é😀"\n')

    def test_refuses_what_is_not_text(self) -> None:
        pattern = Pattern.compile(".*")
        for word in ("a\ud800", b"a\xff"):
            self.assertFalse(pattern.accepts(word))
            self.assertTrue(pattern.explain(word).startswith("refused at column 2: the text is not valid UTF-8 here\n"))
        self.assertIn("not valid UTF-8", str(Pattern.compile("a\ud800").error()))

    def test_explains_an_answer(self) -> None:
        report, _ = report_and_its_bar()
        self.assertEqual(
            Pattern.compile(report).explain("ram: [=====----]\n"),
            "refused at line 1, column 17: `\\n` cannot come here\n"
            "    ram: [=====----]\n"
            "                    ^\n"
            '    Bar from column 6 read "[=====----]" with n = 5, m = 4: n + m == 10 does not hold\n',
        )

    def test_generates_the_words_of_the_cpp_library(self) -> None:
        address = Pattern.compile(r"\w+@\w+\.(com|org)")
        self.assertEqual(address.generate(3), ["a@a.com", "a@a.org", "a@b.com"])
        self.assertEqual(address.generate(3, 6), ["sUJvoTS@DV6w.com", "z@AlNGmG.org", "pp@N.com"])
        self.assertEqual(address.generate(exampleCount=3, seed=6), address.generate(3, 6))

    def test_shows_its_rules(self) -> None:
        pattern = Pattern.compile(Rules("Line", "<Word>*", Rule("Word", "a{n}", "n > 1")))
        self.assertEqual(pattern.show(), "Line = <Word>*\n  Word = a{n} where n > 1\n")
        self.assertIn("Word = a{n} where", pattern._show())

    def test_raises_the_exceptions_of_the_cpp_library(self) -> None:
        variables = [f"v{number}" for number in range(300)]
        beyond_the_solver = Pattern.compile("".join(f"{'ab'[number % 2]}{{{name}}}" for number, name in enumerate(variables)), " and ".join(f"{name} != 3" for name in variables))
        with self.assertRaises(algex.SolverLimitExceeded):
            beyond_the_solver.accepts("ab")
        with self.assertRaises(algex.WordsOutOfReach):
            Pattern.compile("a{n}", "n == 9223372036854775807").generate(1)
        with self.assertRaises(OverflowError):
            Pattern.compile("a{n}b{9223372036854775807*n}").accepts("aabb")
        self.assertTrue(issubclass(algex.TooManyReadings, RuntimeError))

    @unittest.skipIf(sys.platform == "emscripten", "Pyodide has no threads")
    def test_lets_other_threads_go_on_while_it_reads(self) -> None:
        pattern = Pattern.compile(Rule("E", r"<E>\+<E>|1"))
        word = "1" + "+1" * 700
        moments: list[float] = []
        is_read = threading.Event()

        def note_the_time() -> None:
            while not is_read.wait(0.001):
                moments.append(time.perf_counter())

        other = threading.Thread(target=note_the_time)
        other.start()
        begin = time.perf_counter()
        self.assertTrue(pattern.accepts(word))
        end = time.perf_counter()
        is_read.set()
        other.join()
        self.assertGreater(sum(begin < moment < end for moment in moments), 3)


class DiagnosticsTests(unittest.TestCase):
    def test_print_shows_them_in_the_format_of_a_compiler(self) -> None:
        rules = Rules("Lines", "<Lnie>*", Rule("Line", "a"))
        error = Pattern.compile(rules).error()
        self.assertRegex(str(error), r"(?s)^.*test_algex\.py:\d+: error: expression of rule Lines, column 1: .*\n    <Lnie>\*\n    \^\^\^\^\^\^$")
        self.assertEqual(str(error) + "\n", error.describe())

    def test_can_be_read_one_by_one(self) -> None:
        error = Pattern.compile("(a", "n >").error()
        self.assertEqual((error.size(), len(error), error.empty()), (2, 2, False))
        self.assertEqual([one.message for one in error], [error[0].message, error[-1].message])
        self.assertEqual([one.span.part for one in error], [RulePart.Expression, RulePart.Condition])
        for index in (2, -3):
            with self.assertRaises(IndexError):
                error[index]

    def test_a_span_counts_the_characters_of_the_text(self) -> None:
        error = Pattern.compile("é😀{n}<b", "").error()
        [refusal] = error
        self.assertEqual(error.textOf(refusal)[refusal.span.begin : refusal.span.end], "<b")
        self.assertEqual((refusal.span.begin, refusal.span.end, refusal.span.rule), (5, 7, 0))
        self.assertEqual(error.placeOf(refusal), "expression, column 6")
        with self.assertRaises(IndexError):
            Pattern.compile("a").error().textOf(refusal)

    def test_warnings_come_with_the_pattern(self) -> None:
        pattern = Pattern.compile(Rules("Lines", "Line*", Rule("Line", "a")))
        self.assertTrue(pattern)
        warnings = pattern.warnings()
        self.assertGreater(len(warnings), 0)
        self.assertIn("warning: expression of rule Lines, column 1", str(warnings))


class LibraryVersionTests(unittest.TestCase):
    def test_is_a_dotted_number(self) -> None:
        self.assertRegex(algex.libraryVersion(), r"^\d+\.\d+\.\d+")


if __name__ == "__main__":
    unittest.main()
