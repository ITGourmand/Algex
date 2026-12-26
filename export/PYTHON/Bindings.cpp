#include "Algex/Algex.hpp"

#include <nanobind/nanobind.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/string_view.h>
#include <nanobind/stl/vector.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Algex for Python: the classes of the C++ library, under the same names (docs/guide.md, section 6).

namespace nb = nanobind;
using namespace nb::literals;

namespace {

// ─── Texts ───────────────────────────────────────────────────────────────────

// A str may hold halves of surrogate pairs, which have no form in UTF-8. The library is given bytes that it refuses, as it
// refuses any text that is not UTF-8.
std::string utf8Of(const nb::str& text)
{
    Py_ssize_t byteCount = 0;
    if (const char* const bytes = PyUnicode_AsUTF8AndSize(text.ptr(), &byteCount)) {
        return {bytes, static_cast<std::size_t>(byteCount)};
    }
    PyErr_Clear();
    const auto bytes = nb::steal<nb::bytes>(PyUnicode_AsEncodedString(text.ptr(), "utf-8", "surrogatepass"));
    if (!bytes.is_valid()) {
        throw nb::python_error();
    }
    return {bytes.c_str(), bytes.size()};
}

nb::str strOf(std::string_view utf8Text)
{
    auto text = nb::steal<nb::str>(PyUnicode_DecodeUTF8(utf8Text.data(), static_cast<Py_ssize_t>(utf8Text.size()), "surrogatepass"));
    if (!text.is_valid()) {
        throw nb::python_error();
    }
    return text;
}

std::string withoutTheLastLineBreak(std::string lines)
{
    if (lines.ends_with('\n')) {
        lines.pop_back();
    }
    return lines;
}

// ─── Rules ───────────────────────────────────────────────────────────────────

// Where Python has no global lock, two threads may touch the same rules.
struct OneThreadAtATime {
    OneThreadAtATime() { lock.lock(); }
    ~OneThreadAtATime() { lock.unlock(); }
    OneThreadAtATime(const OneThreadAtATime&) = delete;
    OneThreadAtATime& operator=(const OneThreadAtATime&) = delete;

    static inline nb::ft_mutex lock;
};

constexpr auto oneThreadAtATime = nb::call_guard<OneThreadAtATime>();

template <typename Use>
auto withTheRuleIn(nb::handle object, const Use& use)
{
    if (nb::isinstance<Algex::Rule>(object)) {
        return use(nb::cast<const Algex::Rule&>(object));
    }
    if (nb::isinstance<Algex::Rules>(object)) {
        return use(nb::cast<const Algex::Rules&>(object));
    }
    throw nb::type_error((std::string("Algex: a Rule or a Rules is expected here, not ") + nb::type_name(object.type()).c_str()).c_str());
}

void expectRules(const nb::args& objects)
{
    for (const nb::handle object : objects) {
        withTheRuleIn(object, [](const auto&) {});
    }
}

void add(Algex::Rules& rules, const nb::args& others)
{
    expectRules(others);
    for (const nb::handle other : others) {
        withTheRuleIn(other, [&](const auto& rule) { rules.add(rule); });
    }
}

std::size_t remove(Algex::Rules& rules, const nb::args& others)
{
    expectRules(others);
    std::size_t removedCount = 0;
    for (const nb::handle other : others) {
        removedCount += withTheRuleIn(other, [&](const auto& rule) { return rules.remove(rule); });
    }
    return removedCount;
}

void construct(Algex::Rules* place, Algex::Rule start, const nb::args& others)
{
    Algex::Rules rules(std::move(start));
    add(rules, others);
    new (place) Algex::Rules(std::move(rules));
}

template <typename RuleOrRules>
void defineTheTextsOf(nb::class_<RuleOrRules>& type)
{
    type.def("name", [](const RuleOrRules& rule) { return strOf(rule.name()); }, oneThreadAtATime)
        .def("expression", [](const RuleOrRules& rule) { return strOf(rule.expression()); }, oneThreadAtATime)
        .def("condition", [](const RuleOrRules& rule) { return strOf(rule.condition()); }, oneThreadAtATime)
        .def("setName", [](RuleOrRules& rule, const nb::str& name) { rule.setName(utf8Of(name)); }, "name"_a, oneThreadAtATime)
        .def("setExpression", [](RuleOrRules& rule, const nb::str& expression) { rule.setExpression(utf8Of(expression)); }, "expression"_a, oneThreadAtATime)
        .def("setCondition", [](RuleOrRules& rule, const nb::str& condition) { rule.setCondition(utf8Of(condition)); }, "condition"_a, oneThreadAtATime)
        .def("__copy__", [](const RuleOrRules& rule) { return RuleOrRules(rule); }, oneThreadAtATime);
}

void defineTheRulesIn(nb::module_& module)
{
    nb::class_<Algex::Rule> rule(module, "Rule", "One rule: a name, an expression and a condition. A Rules that is given it calls it by <name>.");
    rule.def("__init__", [](Algex::Rule* place, const nb::str& name, const nb::str& expression, const nb::str& condition) {
            new (place) Algex::Rule(utf8Of(name), utf8Of(expression), utf8Of(condition));
        }, "name"_a, "expression"_a, "condition"_a = "")
        .def(nb::init<const Algex::Rule&>(), "other"_a, "Another rule, which says the same.", oneThreadAtATime);
    defineTheTextsOf(rule);

    nb::class_<Algex::Rules> rules(module, "Rules",
        "A rule and the rules that its expression calls. They are referred to, not copied: a change made to one of them later is seen at the next compilation.");
    rules.def("__init__", [](Algex::Rules* place, const nb::str& name, const nb::str& expression, const nb::args& others) {
             construct(place, Algex::Rule(utf8Of(name), utf8Of(expression)), others);
         }, nb::sig("def __init__(self, name: str, expression: str, *others: Rule | Rules) -> None"), oneThreadAtATime)
        .def("__init__", [](Algex::Rules* place, const Algex::Rule& start, const nb::args& others) { construct(place, start, others); },
            nb::sig("def __init__(self, start: Rule, *others: Rule | Rules) -> None"), "With a copy of this rule as its own.", oneThreadAtATime)
        .def(nb::init<const Algex::Rules&>(), "other"_a, "Another Rules, which says the same and was given the same rules.", oneThreadAtATime)
        .def("add", &add, nb::sig("def add(self, *others: Rule | Rules) -> None"), "Refers to these rules too.", oneThreadAtATime)
        .def("remove", [](Algex::Rules& self, const nb::str& name) { return self.remove(utf8Of(name)); }, "name"_a,
            "Stops referring to the rules that bear this name, and answers how many there were.", oneThreadAtATime)
        .def("remove", &remove, nb::sig("def remove(self, *others: Rule | Rules) -> int"), "Stops referring to these rules, and answers how many of them there were.", oneThreadAtATime);
    defineTheTextsOf(rules);
}

// ─── Diagnostics ─────────────────────────────────────────────────────────────

// The library counts the bytes of its texts. For Python the span counts the characters of a str.
struct DiagnosticOfAStr {
    Algex::Diagnostic diagnostic;
    Algex::SourceSpan span;
};

DiagnosticOfAStr diagnosticAt(const Algex::Diagnostics& diagnostics, std::size_t index)
{
    const Algex::Diagnostic& diagnostic = diagnostics[index];
    const std::string_view text = diagnostics.textOf(diagnostic);
    const auto charactersBefore = [&](std::size_t byteOffset) { return nb::len(strOf(text.substr(0, byteOffset))); };
    Algex::SourceSpan span = diagnostic.span;
    span.begin = charactersBefore(diagnostic.span.begin);
    span.end = charactersBefore(diagnostic.span.end);
    return {diagnostic, span};
}

DiagnosticOfAStr diagnosticAtAnyIndex(const Algex::Diagnostics& diagnostics, std::ptrdiff_t index)
{
    const auto size = static_cast<std::ptrdiff_t>(diagnostics.size());
    const std::ptrdiff_t fromTheFirst = index < 0 ? index + size : index;
    if (fromTheFirst < 0 || fromTheFirst >= size) {
        throw nb::index_error("Algex: there is no diagnostic at this index");
    }
    return diagnosticAt(diagnostics, static_cast<std::size_t>(fromTheFirst));
}

std::vector<DiagnosticOfAStr> everyOneOf(const Algex::Diagnostics& diagnostics)
{
    std::vector<DiagnosticOfAStr> list;
    for (std::size_t index = 0; index < diagnostics.size(); ++index) {
        list.push_back(diagnosticAt(diagnostics, index));
    }
    return list;
}

void defineTheDiagnosticsIn(nb::module_& module)
{
    nb::enum_<Algex::RulePart>(module, "RulePart", "The three texts of a rule.")
        .value("Name", Algex::RulePart::Name)
        .value("Expression", Algex::RulePart::Expression)
        .value("Condition", Algex::RulePart::Condition);

    nb::class_<Algex::SourceSpan>(module, "SourceSpan", "The characters [begin:end] of one text of one rule; the rules are numbered in the order they are compiled.")
        .def_ro("begin", &Algex::SourceSpan::begin)
        .def_ro("end", &Algex::SourceSpan::end)
        .def_ro("rule", &Algex::SourceSpan::rule)
        .def_ro("part", &Algex::SourceSpan::part);

    nb::class_<DiagnosticOfAStr>(module, "Diagnostic", "Why a pattern is refused, or what looks like a mistake in it, and where.")
        .def_ro("span", &DiagnosticOfAStr::span)
        .def_prop_ro("message", [](const DiagnosticOfAStr& self) { return strOf(self.diagnostic.message); });

    nb::class_<Algex::Diagnostics>(module, "Diagnostics", "The reasons why a pattern is refused, or its warnings. print shows them in the format of a compiler.")
        .def("empty", &Algex::Diagnostics::empty)
        .def("size", &Algex::Diagnostics::size)
        .def("placeOf", [](const Algex::Diagnostics& self, const DiagnosticOfAStr& one) { return strOf(self.placeOf(one.diagnostic)); }, "diagnostic"_a,
            "Where it is, in words: \"expression of rule Lines, column 9\".")
        .def("textOf", [](const Algex::Diagnostics& self, const DiagnosticOfAStr& one) { return strOf(self.textOf(one.diagnostic)); }, "diagnostic"_a,
            "The text that it is about, in which its span counts.")
        .def("describe", [](const Algex::Diagnostics& self) { return strOf(self.describe()); }, "One diagnostic after the other, each one followed by the line it is about.")
        // print ends the line itself: print(diagnostics) shows what std::print("{}", diagnostics) shows in C++.
        .def("__str__", [](const Algex::Diagnostics& self) { return strOf(withoutTheLastLineBreak(self.describe())); })
        .def("__len__", &Algex::Diagnostics::size)
        .def("__getitem__", &diagnosticAtAnyIndex, "index"_a)
        .def("__iter__", [](const Algex::Diagnostics& self) { return nb::iter(nb::cast(everyOneOf(self))); }, nb::sig("def __iter__(self) -> collections.abc.Iterator[Diagnostic]"));
}

// ─── Pattern ─────────────────────────────────────────────────────────────────

// What compile returns is a std::expected, which is false when the pattern is refused. In Python its functions and those of
// the pattern belong to one object.
using Compilation = std::expected<Algex::Pattern, Algex::Diagnostics>;

Algex::Diagnostics errorOf(const Compilation& compilation)
{
    const auto noRules = std::make_shared<const std::vector<Algex::RuleSource>>();
    return compilation ? Algex::Diagnostics(Algex::Severity::Refusal, {}, noRules, {}) : compilation.error();
}

const Algex::Pattern& patternOf(const Compilation& compilation)
{
    if (!compilation) {
        throw nb::value_error(("Algex: this pattern was refused\n" + withoutTheLastLineBreak(compilation.error().describe())).c_str());
    }
    return *compilation;
}

// The line of Python that is running.
Algex::PlaceInAProgram placeOfTheCall()
{
    Algex::PlaceInAProgram place;
    const nb::object frame = nb::module_::import_("sys").attr("_getframe")();
    place.file = utf8Of(nb::str(frame.attr("f_code").attr("co_filename")));
    place.line = nb::cast<std::uint32_t>(frame.attr("f_lineno"));
    return place;
}

// An answer about a word may take long.
template <typename Question>
auto whileOtherThreadsGoOn(const Question& ask)
{
    const nb::gil_scoped_release release;
    return ask();
}

bool accepts(const Compilation& compilation, std::string_view utf8Word)
{
    const Algex::Pattern& pattern = patternOf(compilation);
    return whileOtherThreadsGoOn([&] { return pattern.accepts(utf8Word); });
}

nb::str explain(const Compilation& compilation, std::string_view utf8Word)
{
    const Algex::Pattern& pattern = patternOf(compilation);
    return strOf(whileOtherThreadsGoOn([&] { return pattern.explain(utf8Word); }));
}

std::vector<std::string> generate(const Compilation& compilation, std::size_t exampleCount, std::uint64_t seed)
{
    const Algex::Pattern& pattern = patternOf(compilation);
    return whileOtherThreadsGoOn([&] { return pattern.generate(exampleCount, seed); });
}

void defineThePatternIn(nb::module_& module)
{
    nb::class_<Compilation>(module, "Pattern",
        "Rules checked and ready to answer about words. A pattern that is refused is false: error() says why, and any question about words raises ValueError.")
        .def_static("compile", [](const nb::str& expression, const nb::str& condition) { return Algex::Pattern::compile(utf8Of(expression), utf8Of(condition), placeOfTheCall()); },
            "expression"_a, "condition"_a = "", "One rule without a name.")
        .def_static("compile", [](const Algex::Rule& rule) { return Algex::Pattern::compile(rule, placeOfTheCall()); }, "rule"_a, oneThreadAtATime)
        .def_static("compile", [](const Algex::Rules& rules) { return Algex::Pattern::compile(rules, placeOfTheCall()); }, "rules"_a, oneThreadAtATime)
        .def("__bool__", [](const Compilation& self) { return self.has_value(); })
        .def("has_value", [](const Compilation& self) { return self.has_value(); }, "Whether the pattern is ready, as bool(pattern) says too.")
        .def("error", &errorOf, "Why the pattern is refused. Empty when it is ready.")
        .def("warnings", [](const Compilation& self) { return patternOf(self).warnings(); }, "What compiles and still looks like a mistake.")
        .def("accepts", [](const Compilation& self, const nb::str& word) { return accepts(self, utf8Of(word)); }, "word"_a, "Whether the whole word belongs to the language of the start rule.")
        .def("accepts", [](const Compilation& self, const nb::bytes& utf8Word) { return accepts(self, {utf8Word.c_str(), utf8Word.size()}); }, "utf8Word"_a)
        .def("explain", [](const Compilation& self, const nb::str& word) { return explain(self, utf8Of(word)); }, "word"_a, "Why the pattern accepts the word or refuses it.")
        .def("explain", [](const Compilation& self, const nb::bytes& utf8Word) { return explain(self, {utf8Word.c_str(), utf8Word.size()}); }, "utf8Word"_a)
        .def("generate", &generate, "exampleCount"_a, "seed"_a = 0,
            "Words that the pattern accepts, all different: the first ones with the seed 0, others drawn at random with any other seed.")
        .def("show", [](const Compilation& self) { return patternOf(self).show(); }, "The rules as they were written, one per line.")
        .def("_show", [](const Compilation& self) { return patternOf(self)._show(); }, "For debugging: the rules once translated to the kernel.");
}

}

NB_MODULE(_algex, module)
{
    module.doc() = "Algex for Python.";
    nb::exception<Algex::TooManyReadings>(module, "TooManyReadings", PyExc_RuntimeError);
    nb::exception<Algex::SolverLimitExceeded>(module, "SolverLimitExceeded", PyExc_RuntimeError);
    nb::exception<Algex::WordsOutOfReach>(module, "WordsOutOfReach", PyExc_RuntimeError);
    defineTheRulesIn(module);
    defineTheDiagnosticsIn(module);
    defineThePatternIn(module);
    module.def("libraryVersion", &Algex::libraryVersion, "The version of the Algex library inside this module.");
}
