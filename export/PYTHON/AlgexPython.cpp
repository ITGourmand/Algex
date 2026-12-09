#include "Algex/Algex.hpp"

#include <nanobind/nanobind.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/pair.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/tuple.h>
#include <nanobind/stl/variant.h>
#include <nanobind/stl/vector.h>

#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace nb = nanobind;
using namespace nb::literals;

namespace {

using PythonText = std::variant<nb::str, nb::bytes>;

constexpr std::size_t textSizeWorthReleasingTheGil = 4096;

nb::handle compileErrorType;
nb::handle budgetExceededType;

template <typename... Visitors>
struct Overloaded : Visitors... {
    using Visitors::operator()...;
};

nb::object stolenOrRaise(PyObject* result)
{
    if (result == nullptr) {
        throw nb::python_error();
    }
    return nb::steal(result);
}

nb::str decodeText(std::string_view utf8, const char* errorHandler = "surrogateescape")
{
    return nb::borrow<nb::str>(stolenOrRaise(PyUnicode_DecodeUTF8(utf8.data(), static_cast<Py_ssize_t>(utf8.size()), errorHandler)));
}

template <typename Work>
auto runMatching(std::size_t textSize, Work&& work)
{
    if (textSize < textSizeWorthReleasingTheGil) {
        return work();
    }
    nb::gil_scoped_release released;
    return work();
}

class Subject {
public:
    explicit Subject(const PythonText& text)
    {
        if (const auto* bytes = std::get_if<nb::bytes>(&text)) {
            owner = *bytes;
            content = std::string_view(bytes->c_str(), bytes->size());
            holdsBytes = true;
            return;
        }
        owner = std::get<nb::str>(text);
        Py_ssize_t size = 0;
        const char* data = PyUnicode_AsUTF8AndSize(owner.ptr(), &size);
        if (data == nullptr) {
            if (!PyErr_ExceptionMatches(PyExc_UnicodeEncodeError)) {
                throw nb::python_error();
            }
            PyErr_Clear();
            encodedWithSurrogates = stolenOrRaise(PyUnicode_AsEncodedString(owner.ptr(), "utf-8", "surrogatepass"));
            data = PyBytes_AsString(encodedWithSurrogates.ptr());
            size = PyBytes_Size(encodedWithSurrogates.ptr());
        }
        content = std::string_view(data, static_cast<std::size_t>(size));
        asciiOnly = size == PyUnicode_GetLength(owner.ptr());
    }

    [[nodiscard]] std::string_view bytes() const { return content; }
    [[nodiscard]] const nb::object& object() const { return owner; }

    [[nodiscard]] std::size_t toIndex(std::size_t byteOffset) const
    {
        return asciiOnly ? byteOffset : codePointOffsets().unitsBefore(byteOffset);
    }

    [[nodiscard]] std::size_t toByteOffset(Py_ssize_t index) const
    {
        if (index <= 0) {
            return 0;
        }
        const auto unsignedIndex = static_cast<std::size_t>(index);
        return asciiOnly ? std::min(unsignedIndex, content.size()) : codePointOffsets().byteOffsetOf(unsignedIndex);
    }

    [[nodiscard]] nb::object slice(std::size_t byteStart, std::size_t byteEnd) const
    {
        if (holdsBytes) {
            return stolenOrRaise(PyBytes_FromStringAndSize(content.data() + byteStart, static_cast<Py_ssize_t>(byteEnd - byteStart)));
        }
        return stolenOrRaise(PyUnicode_Substring(owner.ptr(), static_cast<Py_ssize_t>(toIndex(byteStart)), static_cast<Py_ssize_t>(toIndex(byteEnd))));
    }

    [[nodiscard]] nb::object decode(std::string_view value) const
    {
        if (holdsBytes) {
            return nb::bytes(value.data(), value.size());
        }
        return decodeText(value, encodedWithSurrogates.is_valid() ? "surrogatepass" : "surrogateescape");
    }

private:
    [[nodiscard]] const Algex::TextOffsets& codePointOffsets() const
    {
        std::call_once(offsetsComputed, [this] { offsets.emplace(content, Algex::TextUnit::CodePoint, false); });
        return *offsets;
    }

    nb::object owner;
    nb::object encodedWithSurrogates;
    std::string_view content;
    bool holdsBytes = false;
    bool asciiOnly = true;
    mutable std::once_flag offsetsComputed;
    mutable std::optional<Algex::TextOffsets> offsets;
};

using SharedSubject = std::shared_ptr<const Subject>;

nb::object pythonIntegerOf(const Algex::BigInteger& value)
{
    if (value.fitsInteger()) {
        return nb::int_(value.integer());
    }
    const std::string hexadecimal = value.toHexadecimal();
    PyObject* converted = PyLong_FromString(hexadecimal.c_str(), nullptr, 16);
    if (converted == nullptr) {
        throw nb::python_error();
    }
    return nb::steal(converted);
}

nb::dict variablesOf(const Algex::Match& match, const Subject& subject)
{
    nb::dict variables;
    for (const Algex::VariableValue& variable : match.variables()) {
        variables[variable.name.c_str()] = std::visit(Overloaded{
                                                          [](const Algex::BigInteger& value) -> nb::object { return pythonIntegerOf(value); },
                                                          [&](const std::string& value) -> nb::object { return subject.decode(value); },
                                                          [](const std::vector<Algex::BigInteger>& values) -> nb::object {
                                                              nb::list elements;
                                                              for (const Algex::BigInteger& value : values) {
                                                                  elements.append(pythonIntegerOf(value));
                                                              }
                                                              return elements;
                                                          },
                                                          [&](const std::vector<std::string>& values) -> nb::object {
                                                              nb::list elements;
                                                              for (const std::string& value : values) {
                                                                  elements.append(subject.decode(value));
                                                              }
                                                              return elements;
                                                          },
                                                      },
            variable.value);
    }
    return variables;
}

struct PythonDiagnostic {
    Algex::DiagnosticSeverity severity;
    Algex::ErrorSource source;
    std::size_t position;
    nb::str message;
    nb::str description;
};

class PythonPattern {
public:
    PythonPattern(const PythonText& patternText, const PythonText& conditionText, Algex::PatternOptions options)
        : patternSource(std::make_shared<const Subject>(patternText))
        , conditionSource(std::make_shared<const Subject>(conditionText))
        , pattern(compileOrRaise(*patternSource, *conditionSource, options))
    {
    }

    [[nodiscard]] const Subject& sourceOf(Algex::ErrorSource source) const
    {
        return source == Algex::ErrorSource::Pattern ? *patternSource : *conditionSource;
    }

    [[nodiscard]] std::size_t groupIndexOf(nb::handle key) const
    {
        if (PyLong_Check(key.ptr())) {
            const Py_ssize_t index = PyLong_AsSsize_t(key.ptr());
            if (index == -1 && PyErr_Occurred() != nullptr) {
                PyErr_Clear();
            } else if (index >= 0 && static_cast<std::size_t>(index) <= pattern.captureGroupCount()) {
                return static_cast<std::size_t>(index);
            }
        } else if (PyUnicode_Check(key.ptr())) {
            const std::string_view name = nb::borrow<nb::str>(key).c_str();
            const std::vector<std::string>& names = pattern.captureGroupNames();
            for (std::size_t index = 1; index < names.size(); ++index) {
                if (names[index] == name) {
                    return index;
                }
            }
        }
        throw nb::index_error("no such group");
    }

    std::shared_ptr<const Subject> patternSource;
    std::shared_ptr<const Subject> conditionSource;
    Algex::Pattern pattern;

private:
    static Algex::Pattern compileOrRaise(const Subject& patternSource, const Subject& conditionSource, Algex::PatternOptions options)
    {
        auto compiled = Algex::Pattern::compile(patternSource.bytes(), conditionSource.bytes(), options);
        if (compiled) {
            return std::move(*compiled);
        }
        const Algex::CompileError& error = compiled.error();
        const Subject& erroneousSource = error.source() == Algex::ErrorSource::Pattern ? patternSource : conditionSource;
        nb::object exception = compileErrorType(decodeText(error.describe(patternSource.bytes(), conditionSource.bytes())), decodeText(error.message()),
            erroneousSource.toIndex(error.position()), error.source(), patternSource.object(), conditionSource.object());
        PyErr_SetObject(compileErrorType.ptr(), exception.ptr());
        throw nb::python_error();
    }
};

const PythonPattern& patternOf(const nb::object& owner)
{
    return *nb::inst_ptr<PythonPattern>(owner);
}

class PythonMatch {
public:
    PythonMatch(SharedSubject matchedSubject, Algex::Match foundMatch, nb::object owningPattern)
        : subject(std::move(matchedSubject))
        , match(std::move(foundMatch))
        , owner(std::move(owningPattern))
    {
    }

    [[nodiscard]] std::size_t groupIndexOf(nb::handle key) const { return patternOf(owner).groupIndexOf(key); }

    [[nodiscard]] nb::object groupValue(std::size_t index, nb::handle missing) const
    {
        const auto span = match.groupSpan(index);
        return span ? subject->slice(span->first, span->second) : nb::borrow(missing);
    }

    [[nodiscard]] Py_ssize_t start(std::size_t index) const
    {
        const auto span = match.groupSpan(index);
        return span ? static_cast<Py_ssize_t>(subject->toIndex(span->first)) : -1;
    }

    [[nodiscard]] Py_ssize_t end(std::size_t index) const
    {
        const auto span = match.groupSpan(index);
        return span ? static_cast<Py_ssize_t>(subject->toIndex(span->second)) : -1;
    }

    SharedSubject subject;
    Algex::Match match;
    nb::object owner;
};

class PythonMatchIterator {
public:
    PythonMatchIterator(SharedSubject iteratedSubject, Algex::MatchCursor matchCursor, nb::object owningPattern)
        : subject(std::move(iteratedSubject))
        , cursor(std::move(matchCursor))
        , owner(std::move(owningPattern))
    {
    }

    PythonMatch next()
    {
        std::optional<Algex::Match> match = advance();
        if (!match) {
            throw nb::stop_iteration();
        }
        return PythonMatch(subject, std::move(*match), owner);
    }

private:
    static constexpr std::size_t matchesPerBatch = 128;

    struct CursorState {
        nb::ft_mutex whileHoldingInterpreter;
        std::mutex whileReleasingInterpreter;
        std::vector<Algex::Match> batch;
        std::size_t nextInBatch = 0;
        bool exhausted = false;
    };

    void refill()
    {
        state->batch.clear();
        state->nextInBatch = 0;
        while (state->batch.size() < matchesPerBatch) {
            std::optional<Algex::Match> match = cursor.next();
            if (!match) {
                state->exhausted = true;
                return;
            }
            state->batch.push_back(std::move(*match));
        }
    }

    std::optional<Algex::Match> takeFromBatch()
    {
        if (state->nextInBatch == state->batch.size() && !state->exhausted) {
            refill();
        }
        if (state->nextInBatch == state->batch.size()) {
            return std::nullopt;
        }
        return std::move(state->batch[state->nextInBatch++]);
    }

    std::optional<Algex::Match> advance()
    {
        if (subject->bytes().size() < textSizeWorthReleasingTheGil) {
            nb::ft_lock_guard guard(state->whileHoldingInterpreter);
            return takeFromBatch();
        }
        nb::gil_scoped_release released;
        const std::lock_guard guard(state->whileReleasingInterpreter);
        return takeFromBatch();
    }

    SharedSubject subject;
    Algex::MatchCursor cursor;
    nb::object owner;
    std::unique_ptr<CursorState> state = std::make_unique<CursorState>();
};

class PythonExplanation {
public:
    PythonExplanation(SharedSubject explainedSubject, Algex::Explanation result, nb::object owningPattern)
        : subject(std::move(explainedSubject))
        , explanation(std::move(result))
        , owner(std::move(owningPattern))
    {
    }

    SharedSubject subject;
    Algex::Explanation explanation;
    nb::object owner;
};

struct PythonExplanationDetail {
    nb::str reason;
    std::vector<nb::str> variables;
};

bool readsCharactersByDefault(const PythonText& pattern)
{
    return std::holds_alternative<nb::str>(pattern);
}

Algex::PatternOptions optionsOf(const PythonText& pattern, bool ignoreCase, bool multiline, bool dotAll, bool verbose, std::optional<bool> unicode)
{
    return Algex::PatternOptions{
        .caseInsensitive = ignoreCase, .multiline = multiline, .dotMatchesNewline = dotAll, .extendedSyntax = verbose, .unicode = unicode.value_or(readsCharactersByDefault(pattern))};
}

Algex::MatchLimits limitsOf(std::uint64_t maximumBacktracks)
{
    return Algex::MatchLimits{.maximumBacktracks = maximumBacktracks};
}

std::optional<PythonMatch> wrapped(std::optional<Algex::Match> match, const SharedSubject& subject, nb::handle owner)
{
    if (!match) {
        return std::nullopt;
    }
    return PythonMatch(subject, std::move(*match), nb::borrow(owner));
}

nb::list decodedTexts(const std::vector<std::string>& texts)
{
    nb::list decoded;
    for (const std::string& text : texts) {
        decoded.append(decodeText(text));
    }
    return decoded;
}

nb::str representationOf(const PythonPattern& self)
{
    nb::str representation = nb::str("algex.compile({!r}").format(self.patternSource->object());
    if (!self.conditionSource->bytes().empty()) {
        representation = nb::str("{}, where={!r}").format(representation, self.conditionSource->object());
    }
    const Algex::PatternOptions options = self.pattern.options();
    const std::pair<bool, const char*> flags[] = {
        {options.caseInsensitive, "ignore_case"},
        {options.multiline, "multiline"},
        {options.dotMatchesNewline, "dot_all"},
        {options.extendedSyntax, "verbose"},
    };
    for (const auto& [enabled, keyword] : flags) {
        if (enabled) {
            representation = nb::str("{}, {}=True").format(representation, keyword);
        }
    }
    if (options.unicode != nb::isinstance<nb::str>(self.patternSource->object())) {
        representation = nb::str("{}, unicode={}").format(representation, options.unicode ? "True" : "False");
    }
    return nb::str("{})").format(representation);
}

void bindPattern(nb::module_& module)
{
    nb::class_<PythonPattern>(module, "Pattern", nb::is_generic(), nb::sig("class Pattern(typing.Generic[typing.AnyStr])"),
        "A compiled Algex pattern: a regular expression whose counts, captures and conditions are algebraic. Pattern[str] matches str texts, Pattern[bytes] bytes texts.")
        .def(
            "__init__",
            [](PythonPattern* self, const PythonText& pattern, const PythonText& where, bool ignoreCase, bool multiline, bool dotAll, bool verbose, std::optional<bool> unicode) {
                new (self) PythonPattern(pattern, where, optionsOf(pattern, ignoreCase, multiline, dotAll, verbose, unicode));
            },
            "pattern"_a, "where"_a = "", nb::kw_only(), "ignore_case"_a = false, "multiline"_a = false, "dot_all"_a = false, "verbose"_a = false, "unicode"_a = nb::none(),
            nb::sig("def __init__(self, pattern: typing.AnyStr, where: str | bytes = '', *, ignore_case: bool = False, multiline: bool = False, dot_all: bool = False, verbose: bool = False, "
                    "unicode: bool | None = None) -> None"),
            "Compile an Algex pattern and its optional global condition; raise CompileError if either is invalid.")
        .def(
            "fullmatch",
            [](nb::pointer_and_handle<PythonPattern> self, const PythonText& text, std::uint64_t maxBacktracks) -> std::optional<PythonMatch> {
                const auto subject = std::make_shared<const Subject>(text);
                auto match = runMatching(subject->bytes().size(), [&] { return self.p->pattern.matchWhole(subject->bytes(), limitsOf(maxBacktracks)); });
                return wrapped(std::move(match), subject, self.h);
            },
            "text"_a, nb::kw_only(), "max_backtracks"_a = 0, nb::sig("def fullmatch(self, text: typing.AnyStr, *, max_backtracks: int = 0) -> Match[typing.AnyStr] | None"),
            "Match the whole text, or return None.")
        .def(
            "search",
            [](nb::pointer_and_handle<PythonPattern> self, const PythonText& text, Py_ssize_t pos, std::uint64_t maxBacktracks) -> std::optional<PythonMatch> {
                const auto subject = std::make_shared<const Subject>(text);
                const std::size_t from = subject->toByteOffset(pos);
                auto match = runMatching(subject->bytes().size(), [&] { return self.p->pattern.findFirst(subject->bytes(), from, limitsOf(maxBacktracks)); });
                return wrapped(std::move(match), subject, self.h);
            },
            "text"_a, "pos"_a = 0, nb::kw_only(), "max_backtracks"_a = 0, nb::sig("def search(self, text: typing.AnyStr, pos: int = 0, *, max_backtracks: int = 0) -> Match[typing.AnyStr] | None"),
            "Return the leftmost match starting at or after pos, or None.")
        .def(
            "match",
            [](nb::pointer_and_handle<PythonPattern> self, const PythonText& text, Py_ssize_t pos, std::uint64_t maxBacktracks) -> std::optional<PythonMatch> {
                const auto subject = std::make_shared<const Subject>(text);
                const std::size_t from = subject->toByteOffset(pos);
                auto match = runMatching(subject->bytes().size(), [&] { return self.p->pattern.matchPrefix(subject->bytes(), from, limitsOf(maxBacktracks)); });
                return wrapped(std::move(match), subject, self.h);
            },
            "text"_a, "pos"_a = 0, nb::kw_only(), "max_backtracks"_a = 0, nb::sig("def match(self, text: typing.AnyStr, pos: int = 0, *, max_backtracks: int = 0) -> Match[typing.AnyStr] | None"),
            "Match at pos (the start of the text by default), without requiring the rest of the text, or return None.")
        .def(
            "finditer",
            [](nb::pointer_and_handle<PythonPattern> self, const PythonText& text, Py_ssize_t pos, std::uint64_t maxBacktracks) {
                const auto subject = std::make_shared<const Subject>(text);
                return PythonMatchIterator(subject, self.p->pattern.findEach(subject->bytes(), subject->toByteOffset(pos), limitsOf(maxBacktracks), Algex::EmptyMatchContinuation::SamePositionNonEmpty), nb::borrow(self.h));
            },
            "text"_a, "pos"_a = 0, nb::kw_only(), "max_backtracks"_a = 0,
            nb::sig("def finditer(self, text: typing.AnyStr, pos: int = 0, *, max_backtracks: int = 0) -> collections.abc.Iterator[Match[typing.AnyStr]]"),
            "Iterate lazily over the successive non-overlapping matches starting at or after pos.")
        .def(
            "matches",
            [](const PythonPattern& self, const PythonText& text, std::uint64_t maxBacktracks) {
                const Subject subject(text);
                return runMatching(subject.bytes().size(), [&] { return self.pattern.matchesWhole(subject.bytes(), limitsOf(maxBacktracks)); });
            },
            "text"_a, nb::kw_only(), "max_backtracks"_a = 0, nb::sig("def matches(self, text: typing.AnyStr, *, max_backtracks: int = 0) -> bool"),
            "Tell whether the whole text matches (faster than fullmatch).")
        .def(
            "contains",
            [](const PythonPattern& self, const PythonText& text, std::uint64_t maxBacktracks) {
                const Subject subject(text);
                return runMatching(subject.bytes().size(), [&] { return self.pattern.containsMatch(subject.bytes(), limitsOf(maxBacktracks)); });
            },
            "text"_a, nb::kw_only(), "max_backtracks"_a = 0, nb::sig("def contains(self, text: typing.AnyStr, *, max_backtracks: int = 0) -> bool"),
            "Tell whether the text contains a match (faster than search).")
        .def(
            "explain",
            [](nb::pointer_and_handle<PythonPattern> self, const PythonText& text, std::uint64_t maxBacktracks) {
                const auto subject = std::make_shared<const Subject>(text);
                return PythonExplanation(subject, self.p->pattern.explain(subject->bytes(), limitsOf(maxBacktracks)), nb::borrow(self.h));
            },
            "text"_a, nb::kw_only(), "max_backtracks"_a = 0, nb::sig("def explain(self, text: typing.AnyStr, *, max_backtracks: int = 0) -> Explanation[typing.AnyStr]"),
            "Explain why the whole text matches, or where and why it fails.")
        .def(
            "examples",
            [](const PythonPattern& self, std::size_t count, std::size_t maxLength, std::uint64_t seed) {
                return decodedTexts(self.pattern.generateExamples(Algex::GenerationOptions{.count = count, .maximumLength = maxLength, .seed = seed}));
            },
            "count"_a = 10, nb::kw_only(), "max_length"_a = 24, "seed"_a = 1, nb::sig("def examples(self, count: int = 10, *, max_length: int = 24, seed: int = 1) -> list[str]"),
            "Generate texts that match the pattern and satisfy its conditions.")
        .def(
            "counter_examples",
            [](const PythonPattern& self, std::size_t count, std::size_t maxLength, std::uint64_t seed) {
                return decodedTexts(self.pattern.generateCounterExamples(Algex::GenerationOptions{.count = count, .maximumLength = maxLength, .seed = seed}));
            },
            "count"_a = 10, nb::kw_only(), "max_length"_a = 24, "seed"_a = 1, nb::sig("def counter_examples(self, count: int = 10, *, max_length: int = 24, seed: int = 1) -> list[str]"),
            "Generate texts that have the right shape but violate a condition.")
        .def("disassemble", [](const PythonPattern& self) { return decodeText(self.pattern.disassemble()); }, "Return the compiled program, one instruction per line.")
        .def_prop_ro("pattern", [](const PythonPattern& self) { return self.patternSource->object(); }, nb::sig("def pattern(self) -> typing.AnyStr"), "The pattern as given to compile.")
        .def_prop_ro("where", [](const PythonPattern& self) { return self.conditionSource->object(); }, nb::sig("def where(self) -> str | bytes"), "The global condition as given to compile, empty when there is none.")
        .def_prop_ro("groups", [](const PythonPattern& self) { return self.pattern.captureGroupCount(); }, "The number of capturing groups.")
        .def_prop_ro("groupindex", [](const PythonPattern& self) {
            nb::dict indices;
            const std::vector<std::string>& names = self.pattern.captureGroupNames();
            for (std::size_t index = 1; index < names.size(); ++index) {
                if (!names[index].empty()) {
                    indices[names[index].c_str()] = index;
                }
            }
            return nb::typed<nb::dict, nb::str, int>(indices);
        }, "Map each group name to its group number.")
        .def_prop_ro("variables", [](const PythonPattern& self) { return self.pattern.variableNames(); }, "The names of the algebraic variables of the pattern and its conditions.")
        .def_prop_ro("diagnostics", [](const PythonPattern& self) {
            std::vector<PythonDiagnostic> diagnostics;
            for (const Algex::Diagnostic& diagnostic : self.pattern.diagnostics()) {
                diagnostics.push_back(PythonDiagnostic{
                    .severity = diagnostic.severity,
                    .source = diagnostic.source,
                    .position = self.sourceOf(diagnostic.source).toIndex(diagnostic.position),
                    .message = decodeText(diagnostic.message),
                    .description = decodeText(diagnostic.describe(self.patternSource->bytes(), self.conditionSource->bytes())),
                });
            }
            return diagnostics;
        }, "The findings of the static analysis: conditions that can never hold, are redundant or are checked too late.")
        .def_prop_ro("ignore_case", [](const PythonPattern& self) { return self.pattern.options().caseInsensitive; }, "Letters match regardless of case (flag i).")
        .def_prop_ro("multiline", [](const PythonPattern& self) { return self.pattern.options().multiline; }, "^ and $ also match at line boundaries (flag m).")
        .def_prop_ro("dot_all", [](const PythonPattern& self) { return self.pattern.options().dotMatchesNewline; }, ". also matches a newline (flag s).")
        .def_prop_ro("verbose", [](const PythonPattern& self) { return self.pattern.options().extendedSyntax; }, "Whitespace and # comments in the pattern are ignored (flag x).")
        .def_prop_ro("unicode", [](const PythonPattern& self) { return self.pattern.options().unicode; },
            "The text is read as characters: ., classes and counts work on characters (flag u; the default for str patterns, not for bytes).")
        .def("__repr__", &representationOf)
        .def("__getstate__", [](const PythonPattern& self) {
            const Algex::PatternOptions options = self.pattern.options();
            return nb::make_tuple(self.patternSource->object(), self.conditionSource->object(), options.caseInsensitive, options.multiline, options.dotMatchesNewline, options.extendedSyntax, options.unicode);
        }, nb::sig("def __getstate__(self) -> tuple[str | bytes, str | bytes, bool, bool, bool, bool, bool]"))
        .def("__setstate__", [](PythonPattern& self, const nb::tuple& state) {
            if (state.size() != 6 && state.size() != 7) {
                throw nb::value_error("an algex.Pattern state holds the pattern, the condition and 4 or 5 flags");
            }
            const auto flag = [&](std::size_t index) { return index < state.size() && nb::cast<bool>(state[index]); };
            const auto pattern = nb::cast<PythonText>(state[0]);
            new (&self) PythonPattern(pattern, nb::cast<PythonText>(state[1]), optionsOf(pattern, flag(2), flag(3), flag(4), flag(5), flag(6)));
        }, nb::sig("def __setstate__(self, state: tuple[str | bytes, str | bytes, bool, bool, bool, bool, bool], /) -> None"));
}

void bindMatch(nb::module_& module)
{
    nb::class_<PythonMatch>(module, "Match", nb::is_generic(), nb::sig("class Match(typing.Generic[typing.AnyStr])"),
        "A successful match: its span, its groups and the values of the variables it measured.")
        .def(
            "group",
            [](const PythonMatch& self, nb::args groups) -> nb::object {
                if (groups.size() == 0) {
                    return self.groupValue(0, nb::none());
                }
                if (groups.size() == 1) {
                    return self.groupValue(self.groupIndexOf(groups[0]), nb::none());
                }
                nb::list values;
                for (nb::handle group : groups) {
                    values.append(self.groupValue(self.groupIndexOf(group), nb::none()));
                }
                return nb::tuple(values);
            },
            nb::sig("def group(self, *groups: int | str) -> typing.Any"),
            "Return one group (the whole match by default), or a tuple of groups; None for a group that did not participate.")
        .def("__getitem__", [](const PythonMatch& self, nb::handle group) { return self.groupValue(self.groupIndexOf(group), nb::none()); },
            nb::sig("def __getitem__(self, group: int | str, /) -> typing.Any"), "Return one group, by number or name: match[0] is the whole match.")
        .def(
            "groups",
            [](const PythonMatch& self, nb::handle missing) {
                nb::list values;
                for (std::size_t index = 1; index <= self.match.groupCount(); ++index) {
                    values.append(self.groupValue(index, missing));
                }
                return nb::tuple(values);
            },
            "default"_a = nb::none(), nb::sig("def groups(self, default: typing.Any = None) -> tuple[typing.Any, ...]"),
            "Return every capturing group, default for those that did not participate.")
        .def(
            "groupdict",
            [](const PythonMatch& self, nb::handle missing) {
                nb::dict values;
                const std::vector<std::string>& names = patternOf(self.owner).pattern.captureGroupNames();
                for (std::size_t index = 1; index < names.size(); ++index) {
                    if (!names[index].empty()) {
                        values[names[index].c_str()] = self.groupValue(index, missing);
                    }
                }
                return values;
            },
            "default"_a = nb::none(), nb::sig("def groupdict(self, default: typing.Any = None) -> dict[str, typing.Any]"),
            "Return the named groups by name, default for those that did not participate.")
        .def("start", [](const PythonMatch& self, nb::handle group) { return self.start(self.groupIndexOf(group)); }, "group"_a = 0,
            nb::sig("def start(self, group: int | str = 0) -> int"), "Return where the group starts, in characters for a str; -1 if it did not participate.")
        .def("end", [](const PythonMatch& self, nb::handle group) { return self.end(self.groupIndexOf(group)); }, "group"_a = 0,
            nb::sig("def end(self, group: int | str = 0) -> int"), "Return where the group ends, in characters for a str; -1 if it did not participate.")
        .def(
            "span",
            [](const PythonMatch& self, nb::handle group) {
                const std::size_t index = self.groupIndexOf(group);
                return std::pair{self.start(index), self.end(index)};
            },
            "group"_a = 0, nb::sig("def span(self, group: int | str = 0) -> tuple[int, int]"), "Return (start, end) of the group.")
        .def_prop_ro("variables", [](const PythonMatch& self) { return nb::typed<nb::dict, nb::str, nb::any>(variablesOf(self.match, *self.subject)); }, "The value of each variable, as typed by the pattern: an int, a text (str or bytes, like the searched text) or a list of either.")
        .def_prop_ro("string", [](const PythonMatch& self) { return self.subject->object(); }, nb::sig("def string(self) -> typing.AnyStr"), "The text that was searched.")
        .def_prop_ro("re", [](const PythonMatch& self) { return self.owner; }, nb::sig("def re(self) -> Pattern[typing.AnyStr]"), "The pattern that produced this match.")
        .def("__repr__", [](const PythonMatch& self) {
            nb::str representation = nb::str("<algex.Match object; span=({}, {}), match={!r}").format(self.start(0), self.end(0), self.groupValue(0, nb::none()));
            if (!self.match.variables().empty()) {
                representation = nb::str("{}, variables={!r}").format(representation, variablesOf(self.match, *self.subject));
            }
            return nb::str("{}>").format(representation);
        });
}

void bindMatchIterator(nb::module_& module)
{
    nb::class_<PythonMatchIterator>(module, "MatchIterator", nb::is_generic(), nb::sig("class MatchIterator(typing.Generic[typing.AnyStr])"),
        "The lazy iterator returned by Pattern.finditer: each step searches for the next match.")
        .def("__iter__", [](nb::handle self) { return nb::borrow(self); }, nb::sig("def __iter__(self) -> MatchIterator[typing.AnyStr]"))
        .def("__next__", &PythonMatchIterator::next, nb::sig("def __next__(self) -> Match[typing.AnyStr]"));
}

void bindExplanation(nb::module_& module)
{
    nb::class_<PythonExplanationDetail>(module, "ExplanationDetail", "One reason why the pattern stopped, with the variables known at that point.")
        .def_ro("reason", &PythonExplanationDetail::reason, "Why the pattern stopped at this point.")
        .def_ro("variables", &PythonExplanationDetail::variables, "The variables known at that point, one 'name = value' line each.")
        .def("__repr__", [](const PythonExplanationDetail& self) { return nb::str("<algex.ExplanationDetail {!r}>").format(self.reason); });

    nb::class_<PythonExplanation>(module, "Explanation", nb::is_generic(), nb::sig("class Explanation(typing.Generic[typing.AnyStr])"),
        "Why a text matches the pattern as a whole, or where and why it does not.")
        .def_prop_ro("matched", [](const PythonExplanation& self) { return self.explanation.matched(); }, "Whether the whole text matches.")
        .def_prop_ro("match", [](const PythonExplanation& self) {
            const std::optional<Algex::Match>& match = self.explanation.matchFound();
            return wrapped(match, self.subject, self.owner);
        }, nb::sig("def match(self) -> Match[typing.AnyStr] | None"), "The match when the whole text matches, otherwise None.")
        .def_prop_ro("blocked_at", [](const PythonExplanation& self) { return self.subject->toIndex(self.explanation.blockedPosition()); }, "The furthest position the pattern reached before failing.")
        .def_prop_ro("summary", [](const PythonExplanation& self) { return decodeText(self.explanation.summary()); }, "A one-line verdict.")
        .def_prop_ro("details", [](const PythonExplanation& self) {
            std::vector<PythonExplanationDetail> details;
            for (const Algex::ExplanationDetail& detail : self.explanation.details()) {
                std::vector<nb::str> variables;
                for (const std::string& line : detail.variableLines) {
                    variables.push_back(decodeText(line));
                }
                details.push_back(PythonExplanationDetail{.reason = decodeText(detail.reason), .variables = std::move(variables)});
            }
            return details;
        }, "The reasons why the pattern stopped, with the variables known at each one.")
        .def("__str__", [](const PythonExplanation& self) { return decodeText(self.explanation.toText()); })
        .def("__repr__", [](const PythonExplanation& self) {
            return nb::str("<algex.Explanation matched={} summary={!r}>").format(self.explanation.matched(), decodeText(self.explanation.summary()));
        });
}

void bindDiagnostics(nb::module_& module)
{
    nb::enum_<Algex::DiagnosticSeverity>(module, "Severity", "How serious a diagnostic of the static analysis is.")
        .value("WARNING", Algex::DiagnosticSeverity::Warning, "The pattern can never match, or a condition is checked too late.")
        .value("NOTE", Algex::DiagnosticSeverity::Note, "A condition is redundant.");

    nb::enum_<Algex::ErrorSource>(module, "Source", "The text a position refers to.")
        .value("PATTERN", Algex::ErrorSource::Pattern, "The pattern.")
        .value("CONDITION", Algex::ErrorSource::Condition, "The where condition.");

    nb::class_<PythonDiagnostic>(module, "Diagnostic", "A finding of the static analysis of the conditions.")
        .def_ro("severity", &PythonDiagnostic::severity, "WARNING or NOTE.")
        .def_ro("source", &PythonDiagnostic::source, "Whether position refers to the pattern or to the where condition.")
        .def_ro("position", &PythonDiagnostic::position, "Where the finding is, in characters.")
        .def_ro("message", &PythonDiagnostic::message, "The finding, in one sentence.")
        .def_ro("description", &PythonDiagnostic::description, "The finding with the source line and a caret under its position.")
        .def("__str__", [](const PythonDiagnostic& self) { return self.description; })
        .def("__repr__", [](const PythonDiagnostic& self) {
            const char* severity = self.severity == Algex::DiagnosticSeverity::Warning ? "warning" : "note";
            const char* source = self.source == Algex::ErrorSource::Pattern ? "pattern" : "where";
            return nb::str("<algex.Diagnostic {} at {}:{}: {}>").format(severity, source, self.position, self.message);
        });
}

}

NB_MODULE(_algex, module)
{
    module.doc() = "Regular expressions extended with algebraic variables, typed captures and conditions.";
    module.attr("__version__") = std::string(Algex::libraryVersion());

    const nb::module_ errors = nb::module_::import_("algex._errors");
    module.attr("AlgexError") = errors.attr("AlgexError");
    module.attr("CompileError") = errors.attr("CompileError");
    module.attr("BudgetExceeded") = errors.attr("BudgetExceeded");
    compileErrorType = module.attr("CompileError").ptr();
    budgetExceededType = module.attr("BudgetExceeded").ptr();
    nb::register_exception_translator([](const std::exception_ptr& exception, void*) {
        try {
            std::rethrow_exception(exception);
        } catch (const Algex::MatchBudgetExceeded& budget) {
            PyErr_SetString(budgetExceededType.ptr(), budget.what());
        }
    });

    bindDiagnostics(module);
    bindExplanation(module);
    bindMatch(module);
    bindMatchIterator(module);
    bindPattern(module);

    module.def(
        "compile",
        [](const PythonText& pattern, const PythonText& where, bool ignoreCase, bool multiline, bool dotAll, bool verbose, std::optional<bool> unicode) {
            return PythonPattern(pattern, where, optionsOf(pattern, ignoreCase, multiline, dotAll, verbose, unicode));
        },
        "pattern"_a, "where"_a = "", nb::kw_only(), "ignore_case"_a = false, "multiline"_a = false, "dot_all"_a = false, "verbose"_a = false, "unicode"_a = nb::none(),
        nb::sig("def compile(pattern: typing.AnyStr, where: str | bytes = '', *, ignore_case: bool = False, multiline: bool = False, dot_all: bool = False, verbose: bool = False, "
                "unicode: bool | None = None) -> Pattern[typing.AnyStr]"),
        "Compile an Algex pattern and its optional global condition. A str pattern reads characters (unicode=False reads bytes); a bytes pattern reads bytes "
        "(unicode=True reads UTF-8 characters).");
}
