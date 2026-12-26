#include "Algex/Algex.hpp"

#include <emscripten/bind.h>
#include <emscripten/val.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

// The library as embind can give it to JavaScript. A program does not see this module: it uses the classes that
// algex.mjs makes of it, which bear the names of the C++ library (docs/guide.md, section 6).

using emscripten::val;

namespace {

// ─── Texts ───────────────────────────────────────────────────────────────────

// The library reads and writes UTF-8. algex.mjs gives every text as an array of bytes and receives strings.
val viewOf(std::string_view bytes)
{
    return val(emscripten::typed_memory_view(bytes.size(), reinterpret_cast<const unsigned char*>(bytes.data())));
}

std::string textIn(const val& bytes)
{
    const double byteCount = bytes["length"].as<double>();
    if (byteCount > static_cast<double>(std::string().max_size())) {
        throw std::bad_alloc();
    }
    std::string text(static_cast<std::size_t>(byteCount), '\0');
    viewOf(text).call<void>("set", bytes);
    return text;
}

// Where algex.mjs writes a short word, so that a pattern is asked about it with a number: to give an array takes ten times
// longer than to read such a word.
std::array<char, 65'536> roomForAWord;

val viewOfTheRoom()
{
    return viewOf({roomForAWord.data(), roomForAWord.size()});
}

// Without this option, a TextDecoder drops the character U+FEFF at the beginning of a text.
val decoderOfEveryCharacter()
{
    val options = val::object();
    options.set("ignoreBOM", true);
    return val::global("TextDecoder").new_(val("utf-8"), options);
}

val stringOf(std::string_view utf8Text)
{
    static const val decoder = decoderOfEveryCharacter();
    return decoder.call<val>("decode", viewOf(utf8Text));
}

template <typename Elements, typename ToJavaScript>
val arrayOf(const Elements& elements, const ToJavaScript& toJavaScript)
{
    val array = val::array();
    for (const auto& element : elements) {
        array.call<void>("push", toJavaScript(element));
    }
    return array;
}

// ─── Errors ──────────────────────────────────────────────────────────────────

val newError(const val& errorClass, const char* message)
{
    return errorClass.new_(stringOf(message));
}

// The answer, or the Error that algex.mjs throws in its place. It is not thrown from here: the stack of the module would
// stay where the exception left it, and thousands of them would fill it. The Error is of the class that algex.mjs gave the
// module under the name of the exception. An exception that is not named here says that the memory is full.
template <typename Question>
val answerOrError(const Question& ask)
{
    try {
        return val(ask());
    } catch (const Algex::TooManyReadings& error) {
        return newError(val::module_property("TooManyReadings"), error.what());
    } catch (const Algex::SolverLimitExceeded& error) {
        return newError(val::module_property("SolverLimitExceeded"), error.what());
    } catch (const Algex::WordsOutOfReach& error) {
        return newError(val::module_property("WordsOutOfReach"), error.what());
    } catch (const std::overflow_error& error) {
        return newError(val::global("RangeError"), error.what());
    } catch (const std::exception&) {
        return newError(val::global("RangeError"), "Algex: this takes more memory than WebAssembly can have");
    }
}

// ─── Rules ───────────────────────────────────────────────────────────────────

// What a Rule or a Rules of JavaScript holds, through a pointer: embind frees by itself nothing but what a shared_ptr holds.
using WrittenRule = std::variant<Algex::Rule, Algex::Rules>;

std::shared_ptr<WrittenRule> newRule(const val& name, const val& expression, const val& condition)
{
    return std::make_shared<WrittenRule>(Algex::Rule(textIn(name), textIn(expression), textIn(condition)));
}

std::shared_ptr<WrittenRule> newRules(const WrittenRule& start)
{
    return std::make_shared<WrittenRule>(Algex::Rules(std::get<Algex::Rule>(start)));
}

std::shared_ptr<WrittenRule> copyOf(const WrittenRule& rule)
{
    return std::make_shared<WrittenRule>(rule);
}

void add(WrittenRule& rules, const WrittenRule& other)
{
    std::visit([&](const auto& rule) { std::get<Algex::Rules>(rules).add(rule); }, other);
}

std::size_t remove(WrittenRule& rules, const WrittenRule& other)
{
    return std::visit([&](const auto& rule) { return std::get<Algex::Rules>(rules).remove(rule); }, other);
}

std::size_t removeByName(WrittenRule& rules, const val& name)
{
    return std::get<Algex::Rules>(rules).remove(textIn(name));
}

void defineTheRules()
{
    emscripten::class_<WrittenRule>("WrittenRule")
        .smart_ptr<std::shared_ptr<WrittenRule>>("WrittenRulePointer")
        .function("name", +[](const WrittenRule& self) { return std::visit([](const auto& rule) { return stringOf(rule.name()); }, self); })
        .function("expression", +[](const WrittenRule& self) { return std::visit([](const auto& rule) { return stringOf(rule.expression()); }, self); })
        .function("condition", +[](const WrittenRule& self) { return std::visit([](const auto& rule) { return stringOf(rule.condition()); }, self); })
        .function("setName", +[](WrittenRule& self, const val& name) { std::visit([&](auto& rule) { rule.setName(textIn(name)); }, self); })
        .function("setExpression", +[](WrittenRule& self, const val& expression) { std::visit([&](auto& rule) { rule.setExpression(textIn(expression)); }, self); })
        .function("setCondition", +[](WrittenRule& self, const val& condition) { std::visit([&](auto& rule) { rule.setCondition(textIn(condition)); }, self); })
        .function("copy", &copyOf)
        .function("add", &add)
        .function("remove", &remove)
        .function("removeByName", &removeByName);
    emscripten::function("newRule", &newRule);
    emscripten::function("newRules", &newRules);
}

// ─── Diagnostics ─────────────────────────────────────────────────────────────

const char* nameOf(Algex::RulePart part)
{
    switch (part) {
    case Algex::RulePart::Name: return "Name";
    case Algex::RulePart::Expression: return "Expression";
    case Algex::RulePart::Condition: return "Condition";
    }
    std::unreachable();
}

// The library counts the bytes of its texts. For JavaScript the span counts as the length of a string does.
val spanOf(const Algex::Diagnostic& diagnostic, std::string_view text)
{
    const auto lengthBefore = [&](std::size_t byteOffset) { return stringOf(text.substr(0, byteOffset))["length"]; };
    val span = val::object();
    span.set("begin", lengthBefore(diagnostic.span.begin));
    span.set("end", lengthBefore(diagnostic.span.end));
    span.set("rule", diagnostic.span.rule);
    span.set("part", std::string(nameOf(diagnostic.span.part)));
    return span;
}

val everyOneOf(const Algex::Diagnostics& diagnostics)
{
    return arrayOf(diagnostics, [&](const Algex::Diagnostic& diagnostic) {
        val one = val::object();
        one.set("span", spanOf(diagnostic, diagnostics.textOf(diagnostic)));
        one.set("message", stringOf(diagnostic.message));
        return one;
    });
}

void defineTheDiagnostics()
{
    emscripten::class_<Algex::Diagnostics>("Diagnostics")
        .smart_ptr<std::shared_ptr<Algex::Diagnostics>>("DiagnosticsPointer")
        .function("everyOne", &everyOneOf)
        .function("placeOf", +[](const Algex::Diagnostics& self, std::size_t index) { return stringOf(self.placeOf(self[index])); })
        .function("textOf", +[](const Algex::Diagnostics& self, std::size_t index) { return stringOf(self.textOf(self[index])); })
        .function("describe", +[](const Algex::Diagnostics& self) { return stringOf(self.describe()); });
}

// ─── Pattern ─────────────────────────────────────────────────────────────────

// What compile returns. In JavaScript its functions and those of the pattern belong to one object.
using Compilation = std::expected<Algex::Pattern, Algex::Diagnostics>;

val compileExpression(const val& expression, const val& condition)
{
    return answerOrError([&] { return std::make_shared<Compilation>(Algex::Pattern::compile(textIn(expression), textIn(condition), Algex::PlaceInAProgram{})); });
}

val compileRule(const WrittenRule& written)
{
    const auto compile = [](const auto& rule) { return std::make_shared<Compilation>(Algex::Pattern::compile(rule, Algex::PlaceInAProgram{})); };
    return answerOrError([&] { return std::visit(compile, written); });
}

std::shared_ptr<Algex::Diagnostics> errorOf(const Compilation& compilation)
{
    return std::make_shared<Algex::Diagnostics>(compilation ? Algex::Diagnostics(Algex::Severity::Refusal, {}, nullptr, {}) : compilation.error());
}

// A number of JavaScript that is a whole number, zero or more.
template <typename Unsigned>
Unsigned atMostTheLargest(double number)
{
    constexpr Unsigned largest = std::numeric_limits<Unsigned>::max();
    return number < static_cast<double>(largest) ? static_cast<Unsigned>(number) : largest;
}

val generate(const Compilation& pattern, double exampleCount, double seed)
{
    return answerOrError([&] { return arrayOf(pattern->generate(atMostTheLargest<std::size_t>(exampleCount), atMostTheLargest<std::uint64_t>(seed)), stringOf); });
}

// algex.mjs asks a pattern that is refused nothing but has_value and error.
void defineThePattern()
{
    emscripten::class_<Compilation>("Compilation")
        .smart_ptr<std::shared_ptr<Compilation>>("CompilationPointer")
        .function("has_value", +[](const Compilation& self) { return self.has_value(); })
        .function("error", &errorOf)
        .function("warnings", +[](const Compilation& pattern) { return std::make_shared<Algex::Diagnostics>(pattern->warnings()); })
        .function("accepts", +[](const Compilation& pattern, const val& word) { return answerOrError([&] { return pattern->accepts(textIn(word)); }); })
        .function("acceptsTheWordInTheRoom", +[](const Compilation& pattern, std::size_t byteCount) { return answerOrError([&] { return pattern->accepts(std::string_view(roomForAWord.data(), byteCount)); }); })
        .function("explain", +[](const Compilation& pattern, const val& word) { return answerOrError([&] { return stringOf(pattern->explain(textIn(word))); }); })
        .function("generate", &generate)
        .function("show", +[](const Compilation& pattern) { return stringOf(pattern->show()); })
        .function("_show", +[](const Compilation& pattern) { return stringOf(pattern->_show()); });
    emscripten::function("compileExpression", &compileExpression);
    emscripten::function("compileRule", &compileRule);
}

}

EMSCRIPTEN_BINDINGS(algex)
{
    defineTheRules();
    defineTheDiagnostics();
    defineThePattern();
    emscripten::function("viewOfTheRoom", &viewOfTheRoom);
    emscripten::function("libraryVersion", +[] { return stringOf(Algex::libraryVersion()); });
}
