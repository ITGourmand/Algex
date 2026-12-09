#include "Algex/Algex.hpp"

#include <charconv>
#include <cstdint>
#include <exception>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#define ALGEX_WEB_EXPORT extern "C" EMSCRIPTEN_KEEPALIVE
#else
#define ALGEX_WEB_EXPORT extern "C" __attribute__((used, visibility("default")))
#endif

namespace {

constexpr Algex::Integer largestExactJavaScriptInteger = (Algex::Integer{1} << 53) - 1;

enum PatternFlag : unsigned {
    IgnoreCaseFlag = 1,
    MultilineFlag = 2,
    DotAllFlag = 4,
    ExtendedFlag = 8,
    UnicodeFlag = 16,
};

class JsonWriter {
public:
    JsonWriter& beginObject() { return open('{'); }
    JsonWriter& endObject() { return close('}'); }
    JsonWriter& beginArray() { return open('['); }
    JsonWriter& endArray() { return close(']'); }

    JsonWriter& key(std::string_view name)
    {
        separate();
        appendQuoted(name);
        output += ':';
        valueExpected = true;
        return *this;
    }

    JsonWriter& text(std::string_view value)
    {
        separate();
        appendQuoted(value);
        return *this;
    }

    JsonWriter& number(std::size_t value)
    {
        separate();
        appendDecimal(value);
        return *this;
    }

    JsonWriter& integer(const Algex::BigInteger& value)
    {
        separate();
        if (!value.fitsInteger() || value.integer() > largestExactJavaScriptInteger || value.integer() < -largestExactJavaScriptInteger) {
            output += "{\"bigint\":\"";
            value.appendDecimal(output);
            output += "\"}";
        } else {
            value.appendDecimal(output);
        }
        return *this;
    }

    JsonWriter& boolean(bool value)
    {
        separate();
        output += value ? "true" : "false";
        return *this;
    }

    JsonWriter& null()
    {
        separate();
        output += "null";
        return *this;
    }

    [[nodiscard]] std::string finish() { return std::move(output); }

private:
    JsonWriter& open(char bracket)
    {
        separate();
        output += bracket;
        valueExpected = true;
        return *this;
    }

    JsonWriter& close(char bracket)
    {
        output += bracket;
        valueExpected = false;
        return *this;
    }

    void separate()
    {
        if (!valueExpected) {
            output += ',';
        }
        valueExpected = false;
    }

    template <typename Number>
    void appendDecimal(Number value)
    {
        char digits[24];
        const auto [end, error] = std::to_chars(digits, digits + sizeof(digits), value);
        output.append(digits, end);
    }

    void appendQuoted(std::string_view value)
    {
        static constexpr char hexDigits[] = "0123456789abcdef";
        output += '"';
        for (const char character : value) {
            const auto byte = static_cast<unsigned char>(character);
            if (byte == '"' || byte == '\\') {
                output += '\\';
                output += character;
            } else if (byte == '\n') {
                output += "\\n";
            } else if (byte == '\t') {
                output += "\\t";
            } else if (byte == '\r') {
                output += "\\r";
            } else if (byte < 0x20) {
                output += "\\u00";
                output += hexDigits[byte >> 4];
                output += hexDigits[byte & 0xF];
            } else {
                output += character;
            }
        }
        output += '"';
    }

    std::string output;
    bool valueExpected = true;
};

std::string& responseBuffer()
{
    static std::string buffer;
    return buffer;
}

const char* respond(std::string json)
{
    responseBuffer() = std::move(json);
    return responseBuffer().c_str();
}

const char* respondWithError(std::string_view kind, std::string_view message)
{
    JsonWriter json;
    json.beginObject().key("ok").boolean(false).key("error").beginObject().key("kind").text(kind).key("message").text(message).endObject().endObject();
    return respond(json.finish());
}

template <typename Work>
const char* respondSafely(Work&& work)
{
    try {
        return respond(work());
    } catch (const Algex::MatchBudgetExceeded& budget) {
        return respondWithError("budget", budget.what());
    } catch (const std::exception& failure) {
        return respondWithError("internal", failure.what());
    } catch (...) {
        return respondWithError("internal", "unknown failure");
    }
}

const Algex::Pattern& patternAt(std::uintptr_t handle)
{
    return *reinterpret_cast<const Algex::Pattern*>(handle);
}

std::uint64_t naturalFrom(double value)
{
    if (!(value > 0)) {
        return 0;
    }
    return value >= 18446744073709551615.0 ? UINT64_MAX : static_cast<std::uint64_t>(value);
}

Algex::MatchLimits limitsOf(double maximumBacktracks)
{
    return Algex::MatchLimits{.maximumBacktracks = naturalFrom(maximumBacktracks)};
}

std::string_view textOf(const char* bytes, std::size_t size)
{
    return size == 0 ? std::string_view() : std::string_view(bytes, size);
}

const char* sourceNameOf(Algex::ErrorSource source)
{
    return source == Algex::ErrorSource::Pattern ? "pattern" : "condition";
}

std::size_t utf16PositionIn(std::string_view text, std::size_t byteOffset)
{
    return Algex::TextOffsets(text, Algex::TextUnit::Utf16CodeUnit).unitsBefore(byteOffset);
}

void writeVariables(JsonWriter& json, const std::vector<Algex::VariableValue>& variables)
{
    json.beginObject();
    for (const Algex::VariableValue& variable : variables) {
        json.key(variable.name);
        if (variable.holdsInteger()) {
            json.integer(variable.integer());
        } else if (variable.holdsText()) {
            json.text(variable.text());
        } else if (variable.holdsIntegerList()) {
            json.beginArray();
            for (const Algex::BigInteger& value : variable.integerList()) {
                json.integer(value);
            }
            json.endArray();
        } else {
            json.beginArray();
            for (const std::string& value : variable.textList()) {
                json.text(value);
            }
            json.endArray();
        }
    }
    json.endObject();
}

void writeMatch(JsonWriter& json, const Algex::Match& match, const Algex::TextOffsets& offsets)
{
    json.beginObject().key("groups").beginArray();
    for (std::size_t group = 0; group <= match.groupCount(); ++group) {
        const auto span = match.groupSpan(group);
        if (span) {
            json.beginArray().number(offsets.unitsBefore(span->first)).number(offsets.unitsBefore(span->second)).endArray();
        } else {
            json.null();
        }
    }
    json.endArray().key("variables");
    writeVariables(json, match.variables());
    json.endObject();
}

void writeOptionalMatch(JsonWriter& json, const std::optional<Algex::Match>& match, const Algex::TextOffsets& offsets)
{
    if (match) {
        writeMatch(json, *match, offsets);
    } else {
        json.null();
    }
}

void writeDiagnostics(JsonWriter& json, const Algex::Pattern& pattern)
{
    json.beginArray();
    for (const Algex::Diagnostic& diagnostic : pattern.diagnostics()) {
        const std::string_view source = diagnostic.source == Algex::ErrorSource::Pattern ? pattern.patternText() : pattern.conditionText();
        json.beginObject()
            .key("severity")
            .text(diagnostic.severity == Algex::DiagnosticSeverity::Warning ? "warning" : "note")
            .key("source")
            .text(sourceNameOf(diagnostic.source))
            .key("position")
            .number(utf16PositionIn(source, diagnostic.position))
            .key("message")
            .text(diagnostic.message)
            .key("description")
            .text(diagnostic.describe(pattern.patternText(), pattern.conditionText()))
            .endObject();
    }
    json.endArray();
}

}

ALGEX_WEB_EXPORT const char* algex_version()
{
    return respondSafely([] {
        JsonWriter json;
        json.beginObject().key("ok").boolean(true).key("version").text(Algex::libraryVersion()).endObject();
        return json.finish();
    });
}

ALGEX_WEB_EXPORT const char* algex_compile(const char* patternBytes, std::size_t patternSize, const char* conditionBytes, std::size_t conditionSize, unsigned flags)
{
    return respondSafely([&] {
        const std::string_view patternText = textOf(patternBytes, patternSize);
        const std::string_view conditionText = textOf(conditionBytes, conditionSize);
        const Algex::PatternOptions options{
            .caseInsensitive = (flags & IgnoreCaseFlag) != 0,
            .multiline = (flags & MultilineFlag) != 0,
            .dotMatchesNewline = (flags & DotAllFlag) != 0,
            .extendedSyntax = (flags & ExtendedFlag) != 0,
            .unicode = (flags & UnicodeFlag) != 0,
        };
        auto compiled = Algex::Pattern::compile(patternText, conditionText, options);
        JsonWriter json;
        if (!compiled) {
            const Algex::CompileError& error = compiled.error();
            const std::string_view source = error.source() == Algex::ErrorSource::Pattern ? patternText : conditionText;
            json.beginObject()
                .key("ok")
                .boolean(false)
                .key("error")
                .beginObject()
                .key("kind")
                .text("compile")
                .key("message")
                .text(error.message())
                .key("source")
                .text(sourceNameOf(error.source()))
                .key("position")
                .number(utf16PositionIn(source, error.position()))
                .key("description")
                .text(error.describe(patternText, conditionText))
                .endObject()
                .endObject();
            return json.finish();
        }
        const auto* pattern = new Algex::Pattern(std::move(*compiled));
        json.beginObject().key("ok").boolean(true).key("handle").number(reinterpret_cast<std::uintptr_t>(pattern)).key("groupNames").beginArray();
        for (const std::string& name : pattern->captureGroupNames()) {
            json.text(name);
        }
        json.endArray().key("variables").beginArray();
        for (const std::string& name : pattern->variableNames()) {
            json.text(name);
        }
        json.endArray().key("diagnostics");
        writeDiagnostics(json, *pattern);
        json.endObject();
        return json.finish();
    });
}

ALGEX_WEB_EXPORT void algex_release(std::uintptr_t handle)
{
    delete reinterpret_cast<const Algex::Pattern*>(handle);
}

ALGEX_WEB_EXPORT const char* algex_test(std::uintptr_t handle, const char* bytes, std::size_t size, int wholeText, double maximumBacktracks)
{
    return respondSafely([&] {
        const Algex::Pattern& pattern = patternAt(handle);
        const std::string_view text = textOf(bytes, size);
        const bool matched = wholeText != 0 ? pattern.matchesWhole(text, limitsOf(maximumBacktracks)) : pattern.containsMatch(text, limitsOf(maximumBacktracks));
        JsonWriter json;
        json.beginObject().key("ok").boolean(true).key("value").boolean(matched).endObject();
        return json.finish();
    });
}

ALGEX_WEB_EXPORT const char* algex_match_whole(std::uintptr_t handle, const char* bytes, std::size_t size, int textIsAscii, double maximumBacktracks)
{
    return respondSafely([&] {
        const std::string_view text = textOf(bytes, size);
        const auto match = patternAt(handle).matchWhole(text, limitsOf(maximumBacktracks));
        JsonWriter json;
        json.beginObject().key("ok").boolean(true).key("match");
        writeOptionalMatch(json, match, Algex::TextOffsets(text, Algex::TextUnit::Utf16CodeUnit, textIsAscii != 0));
        json.endObject();
        return json.finish();
    });
}

ALGEX_WEB_EXPORT const char* algex_search(std::uintptr_t handle, const char* bytes, std::size_t size, int textIsAscii, std::size_t fromUtf16, double maximumBacktracks)
{
    return respondSafely([&] {
        const std::string_view text = textOf(bytes, size);
        const Algex::TextOffsets offsets(text, Algex::TextUnit::Utf16CodeUnit, textIsAscii != 0);
        const auto match = patternAt(handle).findFirst(text, offsets.byteOffsetOf(fromUtf16), limitsOf(maximumBacktracks));
        JsonWriter json;
        json.beginObject().key("ok").boolean(true).key("match");
        writeOptionalMatch(json, match, offsets);
        json.endObject();
        return json.finish();
    });
}

ALGEX_WEB_EXPORT const char* algex_find_all(std::uintptr_t handle, const char* bytes, std::size_t size, int textIsAscii, double maximumBacktracks)
{
    return respondSafely([&] {
        const std::string_view text = textOf(bytes, size);
        const auto matches = patternAt(handle).findAll(text, limitsOf(maximumBacktracks));
        const Algex::TextOffsets offsets(text, Algex::TextUnit::Utf16CodeUnit, textIsAscii != 0);
        JsonWriter json;
        json.beginObject().key("ok").boolean(true).key("matches").beginArray();
        for (const Algex::Match& match : matches) {
            writeMatch(json, match, offsets);
        }
        json.endArray().endObject();
        return json.finish();
    });
}

ALGEX_WEB_EXPORT const char* algex_explain(std::uintptr_t handle, const char* bytes, std::size_t size, int textIsAscii, double maximumBacktracks)
{
    return respondSafely([&] {
        const std::string_view text = textOf(bytes, size);
        const Algex::Explanation explanation = patternAt(handle).explain(text, limitsOf(maximumBacktracks));
        const Algex::TextOffsets offsets(text, Algex::TextUnit::Utf16CodeUnit, textIsAscii != 0);
        JsonWriter json;
        json.beginObject()
            .key("ok")
            .boolean(true)
            .key("explanation")
            .beginObject()
            .key("matched")
            .boolean(explanation.matched())
            .key("summary")
            .text(explanation.summary())
            .key("text")
            .text(explanation.toText())
            .key("blockedAt")
            .number(offsets.unitsBefore(explanation.blockedPosition()))
            .key("details")
            .beginArray();
        for (const Algex::ExplanationDetail& detail : explanation.details()) {
            json.beginObject().key("reason").text(detail.reason).key("variables").beginArray();
            for (const std::string& line : detail.variableLines) {
                json.text(line);
            }
            json.endArray().endObject();
        }
        json.endArray().key("match");
        writeOptionalMatch(json, explanation.matchFound(), offsets);
        json.endObject().endObject();
        return json.finish();
    });
}

ALGEX_WEB_EXPORT const char* algex_generate(std::uintptr_t handle, std::size_t count, std::size_t maximumLength, double seed, int counterExamples)
{
    return respondSafely([&] {
        const Algex::Pattern& pattern = patternAt(handle);
        const Algex::GenerationOptions options{.count = count, .maximumLength = maximumLength, .seed = naturalFrom(seed)};
        const std::vector<std::string> texts = counterExamples != 0 ? pattern.generateCounterExamples(options) : pattern.generateExamples(options);
        JsonWriter json;
        json.beginObject().key("ok").boolean(true).key("texts").beginArray();
        for (const std::string& text : texts) {
            json.text(text);
        }
        json.endArray().endObject();
        return json.finish();
    });
}

ALGEX_WEB_EXPORT const char* algex_disassemble(std::uintptr_t handle)
{
    return respondSafely([&] {
        JsonWriter json;
        json.beginObject().key("ok").boolean(true).key("text").text(patternAt(handle).disassemble()).endObject();
        return json.finish();
    });
}
