#include "Algex/Algex.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <print>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#endif

namespace {

constexpr std::string_view usageText = R"(Usage: algex [options] PATTERN [FILE...]
Prints the lines that contain a match of PATTERN (like grep).
Without FILE, reads the standard input.

Matching
  -W, --where CONDITION       global condition, e.g. --where 'p == n + m'
  -x, --line-regexp           the whole line must match
  -i, --ignore-case           ignore case (every letter; only ASCII letters with -b)
  -b, --bytes                 read the text as raw bytes: ., classes and counts work on bytes
                              (the default reads UTF-8: they work on characters)
  -v, --invert-match          print the lines that do not match
      --budget N              maximum backtracking per line (default 10000000, 0 = unlimited)

Output
  -o, --only-matching         print only the matching parts
  -n, --line-number           prefix each line with its number
  -c, --count                 print only the number of matching lines
  -V, --show-variables        print the variables measured or read by each match
      --color                 highlight the matches

Tools
  -e, --explain TEXT          explain why TEXT matches (or not) as a whole
  -g, --generate N            generate N matching examples
  -G, --counter-examples N    generate N counter-examples (right shape, condition violated)
      --max-length L          maximum length of the examples (default 24)
      --seed S                generation seed (default 1)
      --disassemble           print the compiled program
      --check                 only analyze the pattern: contradictory conditions, variables measured too late
      --no-warnings           do not print the warnings of the analysis on stderr
      --version               print the version
  -h, --help                  print this help

Examples
  algex 'a{n}b{m}a{p}' --where 'p == n + m' -x words.txt
  algex '^(\w+,){c}\w+$' -V data.csv
  algex 'a{n}b{n}c{n}' --explain aaabbcc
  algex 'x{n}y{2*n}' -g 5

A FILE named - reads the standard input.
Exit status: 0 = at least one match, 1 = none, 2 = error (unreadable file, budget exceeded).
)";

constexpr std::string_view highlightStart = "\x1b[1;31m";
constexpr std::string_view highlightEnd = "\x1b[0m";

struct CommandLine {
    std::string patternText;
    std::string conditionText;
    std::vector<std::string> files;
    Algex::PatternOptions options;
    Algex::MatchLimits limits{.maximumBacktracks = 10'000'000};
    Algex::GenerationOptions generation;
    bool wholeLine = false;
    bool invertMatch = false;
    bool onlyMatching = false;
    bool lineNumbers = false;
    bool countOnly = false;
    bool showVariables = false;
    bool color = false;
    bool disassembleProgram = false;
    bool checkOnly = false;
    bool printWarnings = true;
    bool helpRequested = false;
    bool versionRequested = false;
    std::optional<std::string> explainText;
    std::optional<std::size_t> exampleCount;
    std::optional<std::size_t> counterExampleCount;
};

class OutputBuffer {
public:
    ~OutputBuffer() { flush(); }

    void append(std::string_view text)
    {
        buffer.append(text);
        if (buffer.size() >= flushThreshold) {
            flush();
        }
    }

    void flush()
    {
        std::fwrite(buffer.data(), 1, buffer.size(), stdout);
        buffer.clear();
    }

private:
    static constexpr std::size_t flushThreshold = 1 << 16;
    std::string buffer;
};

std::expected<std::uint64_t, std::string> parseNumber(std::string_view option, std::string_view text)
{
    std::uint64_t value = 0;
    if (text.empty()) {
        return std::unexpected(std::format("{} expects a number", option));
    }
    for (char digit : text) {
        if (digit < '0' || digit > '9' || __builtin_mul_overflow(value, std::uint64_t{10}, &value) || __builtin_add_overflow(value, static_cast<std::uint64_t>(digit - '0'), &value)) {
            return std::unexpected(std::format("{} expects a number, not `{}`", option, text));
        }
    }
    return value;
}

struct OptionSpecification {
    char shortName;
    std::string_view longName;
    bool takesValue;
};

constexpr std::array optionSpecifications{
    OptionSpecification{'W', "where", true},
    OptionSpecification{'x', "line-regexp", false},
    OptionSpecification{'i', "ignore-case", false},
    OptionSpecification{'b', "bytes", false},
    OptionSpecification{'u', "unicode", false},
    OptionSpecification{'v', "invert-match", false},
    OptionSpecification{'\0', "budget", true},
    OptionSpecification{'o', "only-matching", false},
    OptionSpecification{'n', "line-number", false},
    OptionSpecification{'c', "count", false},
    OptionSpecification{'V', "show-variables", false},
    OptionSpecification{'\0', "color", false},
    OptionSpecification{'e', "explain", true},
    OptionSpecification{'g', "generate", true},
    OptionSpecification{'G', "counter-examples", true},
    OptionSpecification{'\0', "max-length", true},
    OptionSpecification{'\0', "seed", true},
    OptionSpecification{'\0', "disassemble", false},
    OptionSpecification{'\0', "check", false},
    OptionSpecification{'\0', "no-warnings", false},
    OptionSpecification{'\0', "version", false},
    OptionSpecification{'h', "help", false},
};

std::expected<void, std::string> applyOption(CommandLine& commandLine, std::string_view option, std::string_view value)
{
    if (option == "where") {
        commandLine.conditionText = std::string(value);
    } else if (option == "explain") {
        commandLine.explainText = std::string(value);
    } else if (option == "line-regexp") {
        commandLine.wholeLine = true;
    } else if (option == "ignore-case") {
        commandLine.options.caseInsensitive = true;
    } else if (option == "bytes") {
        commandLine.options.unicode = false;
    } else if (option == "unicode") {
        commandLine.options.unicode = true;
    } else if (option == "invert-match") {
        commandLine.invertMatch = true;
    } else if (option == "only-matching") {
        commandLine.onlyMatching = true;
    } else if (option == "line-number") {
        commandLine.lineNumbers = true;
    } else if (option == "count") {
        commandLine.countOnly = true;
    } else if (option == "show-variables") {
        commandLine.showVariables = true;
    } else if (option == "color") {
        commandLine.color = true;
    } else if (option == "disassemble") {
        commandLine.disassembleProgram = true;
    } else if (option == "check") {
        commandLine.checkOnly = true;
    } else if (option == "no-warnings") {
        commandLine.printWarnings = false;
    } else if (option == "help") {
        commandLine.helpRequested = true;
    } else if (option == "version") {
        commandLine.versionRequested = true;
    } else {
        const auto number = parseNumber(std::format("--{}", option), value);
        if (!number) {
            return std::unexpected(number.error());
        }
        if (option == "generate") {
            commandLine.exampleCount = static_cast<std::size_t>(*number);
        } else if (option == "counter-examples") {
            commandLine.counterExampleCount = static_cast<std::size_t>(*number);
        } else if (option == "max-length") {
            commandLine.generation.maximumLength = static_cast<std::size_t>(*number);
        } else if (option == "seed") {
            commandLine.generation.seed = *number;
        } else {
            commandLine.limits.maximumBacktracks = *number;
        }
    }
    return {};
}

std::expected<CommandLine, std::string> parseCommandLine(int argumentCount, char** arguments)
{
    CommandLine commandLine;
    std::vector<std::string_view> positional;
    bool optionsEnded = false;
    for (int index = 1; index < argumentCount; ++index) {
        const std::string_view argument = arguments[index];
        if (optionsEnded || argument.size() < 2 || argument[0] != '-') {
            positional.push_back(argument);
            continue;
        }
        if (argument == "--") {
            optionsEnded = true;
            continue;
        }
        const auto nextArgument = [&](std::string_view option) -> std::expected<std::string_view, std::string> {
            if (index + 1 >= argumentCount) {
                return std::unexpected(std::format("the option {} expects a value", option));
            }
            return std::string_view(arguments[++index]);
        };
        if (argument.starts_with("--")) {
            const std::size_t equals = argument.find('=');
            const std::string_view longName = argument.substr(2, equals == std::string_view::npos ? std::string_view::npos : equals - 2);
            const auto specification = std::ranges::find(optionSpecifications, longName, &OptionSpecification::longName);
            if (specification == optionSpecifications.end()) {
                return std::unexpected(std::format("unknown option {}", argument));
            }
            std::string_view value;
            if (specification->takesValue) {
                const auto fetched = equals != std::string_view::npos ? std::expected<std::string_view, std::string>(argument.substr(equals + 1)) : nextArgument(argument);
                if (!fetched) {
                    return std::unexpected(fetched.error());
                }
                value = *fetched;
            }
            if (const auto applied = applyOption(commandLine, specification->longName, value); !applied) {
                return std::unexpected(applied.error());
            }
            continue;
        }
        for (std::size_t letter = 1; letter < argument.size(); ++letter) {
            const char shortName = argument[letter];
            const auto specification = std::ranges::find(optionSpecifications, shortName, &OptionSpecification::shortName);
            if (shortName == '\0' || specification == optionSpecifications.end()) {
                return std::unexpected(std::format("unknown option -{}", shortName));
            }
            std::string_view value;
            if (specification->takesValue) {
                const std::string_view attached = argument.substr(letter + 1);
                const auto fetched = !attached.empty() ? std::expected<std::string_view, std::string>(attached) : nextArgument(std::format("-{}", shortName));
                if (!fetched) {
                    return std::unexpected(fetched.error());
                }
                value = *fetched;
            }
            if (const auto applied = applyOption(commandLine, specification->longName, value); !applied) {
                return std::unexpected(applied.error());
            }
            if (specification->takesValue) {
                break;
            }
        }
    }
    if (commandLine.helpRequested || commandLine.versionRequested) {
        return commandLine;
    }
    if (positional.empty()) {
        return std::unexpected("missing pattern (see algex --help)");
    }
    commandLine.patternText = std::string(positional.front());
    for (std::size_t file = 1; file < positional.size(); ++file) {
        commandLine.files.emplace_back(positional[file]);
    }
    return commandLine;
}

std::expected<std::string, std::string> readStandardInput()
{
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
#endif
    std::string content;
    std::array<char, 1 << 16> chunk{};
    for (std::size_t read = 0; (read = std::fread(chunk.data(), 1, chunk.size(), stdin)) > 0;) {
        content.append(chunk.data(), read);
    }
    if (std::ferror(stdin) != 0) {
        return std::unexpected(std::strerror(errno));
    }
    return content;
}

std::expected<std::string, std::string> readWholeFile(const std::string& path)
{
    std::error_code error;
    if (std::filesystem::is_directory(path, error)) {
        return std::unexpected("is a directory");
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return std::unexpected(std::strerror(errno));
    }
    try {
        return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    } catch (const std::exception& failure) {
        return std::unexpected(failure.what());
    }
}

int checkPattern(const Algex::Pattern& pattern, const CommandLine& commandLine)
{
    const std::vector<Algex::Diagnostic>& diagnostics = pattern.diagnostics();
    for (const Algex::Diagnostic& diagnostic : diagnostics) {
        std::println("{}", diagnostic.describe(commandLine.patternText, commandLine.conditionText));
    }
    const bool hasWarning = std::ranges::any_of(diagnostics, [](const Algex::Diagnostic& diagnostic) { return diagnostic.severity == Algex::DiagnosticSeverity::Warning; });
    if (diagnostics.empty()) {
        std::println("no problem found");
    }
    return hasWarning ? 1 : 0;
}

std::string describeVariables(const Algex::Match& match)
{
    std::string description;
    for (const Algex::VariableValue& variable : match.variables()) {
        description += std::format("{}{}={}", description.empty() ? "" : " ", variable.name, variable.describeValue());
    }
    return std::format("{{{}}}", description);
}

std::string highlight(std::string_view line, const std::vector<Algex::Match>& matches)
{
    std::string rendered;
    std::size_t cursor = 0;
    for (const Algex::Match& match : matches) {
        if (match.length() == 0) {
            continue;
        }
        rendered += line.substr(cursor, match.start() - cursor);
        rendered += highlightStart;
        rendered += match.text();
        rendered += highlightEnd;
        cursor = match.end();
    }
    rendered += line.substr(cursor);
    return rendered;
}

class LineScanner {
public:
    LineScanner(const Algex::Pattern& pattern, const CommandLine& commandLine, OutputBuffer& output)
        : pattern(pattern)
        , commandLine(commandLine)
        , output(output)
    {
    }

    [[nodiscard]] bool exceededBudget() const { return budgetExceeded; }

    std::size_t scan(std::string_view text, std::string_view label)
    {
        std::size_t matchingLines = 0;
        std::size_t lineNumber = 0;
        std::size_t lineStart = 0;
        while (lineStart < text.size()) {
            const std::size_t newline = text.find('\n', lineStart);
            const std::size_t lineEnd = newline == std::string_view::npos ? text.size() : newline;
            std::string_view line = text.substr(lineStart, lineEnd - lineStart);
            if (line.ends_with('\r')) {
                line.remove_suffix(1);
            }
            ++lineNumber;
            lineStart = lineEnd + 1;
            if (scanLine(line, label, lineNumber)) {
                ++matchingLines;
            }
        }
        if (commandLine.countOnly) {
            output.append(label.empty() ? std::format("{}\n", matchingLines) : std::format("{}:{}\n", label, matchingLines));
        }
        return matchingLines;
    }

private:
    bool scanLine(std::string_view line, std::string_view label, std::size_t lineNumber)
    {
        std::vector<Algex::Match> matches;
        bool matched = false;
        try {
            if (commandLine.wholeLine) {
                if (auto whole = pattern.matchWhole(line, commandLine.limits)) {
                    matches.push_back(std::move(*whole));
                }
                matched = !matches.empty();
            } else if (commandLine.onlyMatching || commandLine.color || commandLine.showVariables) {
                matches = pattern.findAll(line, commandLine.limits);
                matched = !matches.empty();
            } else {
                matched = pattern.containsMatch(line, commandLine.limits);
            }
        } catch (const Algex::MatchBudgetExceeded&) {
            std::println(stderr, "algex: {}line {}: backtracking budget exceeded, line skipped (see --budget)", label.empty() ? "" : std::format("{}: ", label), lineNumber);
            budgetExceeded = true;
            return false;
        }
        if (matched == commandLine.invertMatch) {
            return false;
        }
        if (commandLine.countOnly) {
            return true;
        }
        std::string prefix;
        if (!label.empty()) {
            prefix += std::format("{}:", label);
        }
        if (commandLine.lineNumbers) {
            prefix += std::format("{}:", lineNumber);
        }
        if (commandLine.onlyMatching && !commandLine.invertMatch) {
            for (const Algex::Match& match : matches) {
                if (match.length() == 0) {
                    continue;
                }
                const std::string text = commandLine.color ? std::format("{}{}{}", highlightStart, match.text(), highlightEnd) : std::string(match.text());
                output.append(std::format("{}{}{}\n", prefix, text, commandLine.showVariables ? "\t" + describeVariables(match) : ""));
            }
            return true;
        }
        std::string rendered = commandLine.color ? highlight(line, matches) : std::string(line);
        if (commandLine.showVariables) {
            for (const Algex::Match& match : matches) {
                rendered += "\t" + describeVariables(match);
            }
        }
        output.append(std::format("{}{}\n", prefix, rendered));
        return true;
    }

    const Algex::Pattern& pattern;
    const CommandLine& commandLine;
    OutputBuffer& output;
    bool budgetExceeded = false;
};

int runTools(const Algex::Pattern& pattern, const CommandLine& commandLine)
{
    int exitCode = 0;
    if (commandLine.disassembleProgram) {
        std::print("{}", pattern.disassemble());
    }
    if (commandLine.explainText) {
        const Algex::Explanation explanation = pattern.explain(*commandLine.explainText, commandLine.limits);
        std::print("{}", explanation.toText());
        exitCode = explanation.matched() ? 0 : 1;
    }
    if (commandLine.exampleCount) {
        Algex::GenerationOptions options = commandLine.generation;
        options.count = *commandLine.exampleCount;
        const std::vector<std::string> examples = pattern.generateExamples(options);
        for (const std::string& example : examples) {
            std::println("{}", example);
        }
        exitCode = examples.empty() ? 1 : exitCode;
    }
    if (commandLine.counterExampleCount) {
        Algex::GenerationOptions options = commandLine.generation;
        options.count = *commandLine.counterExampleCount;
        const std::vector<std::string> counterExamples = pattern.generateCounterExamples(options);
        for (const std::string& counterExample : counterExamples) {
            std::println("{}\t# {}", counterExample, pattern.explain(counterExample, commandLine.limits).summary());
        }
        exitCode = counterExamples.empty() ? 1 : exitCode;
    }
    return exitCode;
}

}

int main(int argumentCount, char** arguments)
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    const auto commandLine = parseCommandLine(argumentCount, arguments);
    if (!commandLine) {
        std::println(stderr, "algex: {}", commandLine.error());
        return 2;
    }
    if (commandLine->helpRequested) {
        std::print("{}", usageText);
        return 0;
    }
    if (commandLine->versionRequested) {
        std::println("algex {}", Algex::libraryVersion());
        return 0;
    }
    const auto pattern = Algex::Pattern::compile(commandLine->patternText, commandLine->conditionText, commandLine->options);
    if (!pattern) {
        std::println(stderr, "{}", pattern.error().describe(commandLine->patternText, commandLine->conditionText));
        return 2;
    }
    if (commandLine->checkOnly) {
        return checkPattern(*pattern, *commandLine);
    }
    if (commandLine->printWarnings) {
        for (const Algex::Diagnostic& diagnostic : pattern->diagnostics()) {
            if (diagnostic.severity == Algex::DiagnosticSeverity::Warning) {
                std::println(stderr, "{}", diagnostic.describe(commandLine->patternText, commandLine->conditionText));
            }
        }
    }
    const bool toolsOnly = commandLine->disassembleProgram || commandLine->explainText || commandLine->exampleCount || commandLine->counterExampleCount;
    if (toolsOnly) {
        try {
            return runTools(*pattern, *commandLine);
        } catch (const Algex::MatchBudgetExceeded&) {
            std::fflush(stdout);
            std::println(stderr, "algex: backtracking budget exceeded (see --budget)");
            return 2;
        }
    }
    OutputBuffer output;
    LineScanner scanner(*pattern, *commandLine, output);
    std::size_t matchingLines = 0;
    bool hadError = false;
    const std::vector<std::string> files = commandLine->files.empty() ? std::vector<std::string>{"-"} : commandLine->files;
    const bool labelLines = files.size() > 1;
    for (const std::string& file : files) {
        const bool standardInput = file == "-";
        const auto content = standardInput ? readStandardInput() : readWholeFile(file);
        if (!content) {
            output.flush();
            std::println(stderr, "algex: {}: {}", standardInput ? "(standard input)" : file, content.error());
            hadError = true;
            continue;
        }
        matchingLines += scanner.scan(*content, labelLines ? std::string_view(standardInput ? "(standard input)" : file) : std::string_view());
    }
    output.flush();
    if (hadError || scanner.exceededBudget()) {
        return 2;
    }
    return matchingLines > 0 ? 0 : 1;
}
