#include "Algex/Algex.hpp"

#include <chrono>
#include <functional>
#include <print>
#include <random>
#include <regex>
#include <string>

using namespace Algex;

namespace {

struct Measurement {
    double milliseconds = 0;
    std::size_t result = 0;
};

Measurement measure(const std::function<std::size_t()>& work)
{
    const auto start = std::chrono::steady_clock::now();
    const std::size_t result = work();
    const auto elapsed = std::chrono::steady_clock::now() - start;
    return Measurement{std::chrono::duration<double, std::milli>(elapsed).count(), result};
}

void report(std::string_view scenario, std::string_view engine, const Measurement& measurement, std::size_t bytes)
{
    const double megabytesPerSecond = measurement.milliseconds > 0 ? (static_cast<double>(bytes) / 1e6) / (measurement.milliseconds / 1e3) : 0;
    std::println("  {:<44} {:<10} {:>10.2f} ms {:>10.1f} MB/s   result={}", scenario, engine, measurement.milliseconds, megabytesPerSecond, measurement.result);
}

std::string randomProse(std::size_t size, std::uint64_t seed)
{
    static constexpr std::string_view words[] = {"lorem", "ipsum", "dolor", "sit", "amet", "contact@exemple.com", "2026", "zeta", "x42", "alpha"};
    std::mt19937_64 engine(seed);
    std::string text;
    text.reserve(size + 32);
    while (text.size() < size) {
        text += words[engine() % std::size(words)];
        text += (engine() % 12 == 0) ? '\n' : ' ';
    }
    return text;
}

std::size_t countWithStdRegex(const std::string& text, const std::regex& expression)
{
    return static_cast<std::size_t>(std::distance(std::sregex_iterator(text.begin(), text.end(), expression), std::sregex_iterator()));
}

void compareSearch(std::string_view scenario, std::string_view patternText, const std::string& text)
{
    const auto pattern = Pattern::compile(patternText);
    report(scenario, "Algex", measure([&] { return pattern->findAll(text).size(); }), text.size());
    const std::regex reference{std::string(patternText), std::regex::ECMAScript | std::regex::optimize};
    report(scenario, "std::regex", measure([&] { return countWithStdRegex(text, reference); }), text.size());
}

}

int main()
{
    std::println("Algex — benchmark\n");

    std::println("Classic search (2 MB of text)");
    const std::string prose = randomProse(2'000'000, 7);
    compareSearch("literal `contact`", "contact", prose);
    compareSearch("address \\w+@\\w+\\.com", R"(\w+@\w+\.com)", prose);
    compareSearch("numbers \\d+", R"(\d+)", prose);
    compareSearch("alternative (dolor|amet|zeta)", "(dolor|amet|zeta)", prose);

    std::println("\nCatastrophic backtracking: (a+)+b on aaaa…!");
    for (const std::size_t length : {16uz, 20uz, 22uz}) {
        const std::string attack = std::string(length, 'a') + "!";
        const std::regex reference("(a+)+b", std::regex::ECMAScript);
        report(std::format("n = {}", length), "std::regex", measure([&] { return static_cast<std::size_t>(std::regex_search(attack, reference)); }), attack.size());
    }
    for (const std::size_t length : {22uz, 10'000uz, 100'000uz}) {
        const std::string attack = std::string(length, 'a') + "!";
        const auto pattern = Pattern::compile("(a+)+b");
        report(std::format("n = {}", length), "Algex", measure([&] { return static_cast<std::size_t>(pattern->containsMatch(attack)); }), attack.size());
    }

    std::println("\nAlgebra: a{{n}}b{{m}}a{{p}} where p == n + m (whole text)");
    const auto additive = Pattern::compile("a{n}b{m}a{p}", "p == n + m");
    for (const std::size_t size : {1'000uz, 100'000uz, 10'000'000uz}) {
        const std::string text = std::string(size, 'a') + std::string(size, 'b') + std::string(2 * size, 'a');
        report(std::format("n = m = {}", size), "Algex", measure([&] { return static_cast<std::size_t>(additive->matchesWhole(text)); }), text.size());
    }

    std::println("\nAlgebra: aⁿbⁿcⁿ (not context-free)");
    const auto triple = Pattern::compile("a{n}b{n}c{n}");
    for (const std::size_t size : {1'000uz, 1'000'000uz, 10'000'000uz}) {
        const std::string text = std::string(size, 'a') + std::string(size, 'b') + std::string(size, 'c');
        report(std::format("n = {}", size), "Algex", measure([&] { return static_cast<std::size_t>(triple->matchesWhole(text)); }), text.size());
    }

    std::println("\nAlgebra: CSV with a constant number of columns");
    std::string csv;
    for (std::size_t row = 0; row < 200'000; ++row) {
        csv += std::format("id{},alpha,beta,{},gamma,delta,epsilon,omega\n", row, row * 7);
    }
    const auto columns = Pattern::compile(R"(((\w+,){c}\w+\n){r})");
    report("200,000 lines × 8 columns", "Algex", measure([&] { return static_cast<std::size_t>(columns->matchesWhole(csv)); }), csv.size());
    csv.insert(csv.size() / 2, "extra,");
    report("same file, one faulty line", "Algex", measure([&] { return static_cast<std::size_t>(columns->matchesWhole(csv)); }), csv.size());

    std::println("\nCaptures and lists: a stream of netstrings (?<n>\\d+):.{{n}},");
    std::string netstrings;
    for (std::size_t index = 0; index < 200'000; ++index) {
        const std::string payload(index % 40, static_cast<char>('a' + index % 26));
        netstrings += std::format("{}:{},", payload.size(), payload);
    }
    const auto netstring = Pattern::compile(R"((?<n>\d+):.{n},)");
    report("200,000 netstrings, findAll", "Algex", measure([&] { return netstring->findAll(netstrings).size(); }), netstrings.size());
    const auto netstringList = Pattern::compile(R"((?:(?<n[]>\d+):.{n},)*)");
    report("the same stream as one list, matchesWhole", "Algex", measure([&] { return static_cast<std::size_t>(netstringList->matchesWhole(netstrings)); }), netstrings.size());
    const auto mirrored = Pattern::compile(R"((?<w>[a-z]+)-\k{reverse(w)})");
    std::string words;
    for (std::size_t index = 0; index < 100'000; ++index) {
        words += index % 2 == 0 ? "stressed-desserts " : "abcdef-fedcbx ";
    }
    report("100,000 words, \\k{reverse(w)}, findAll", "Algex", measure([&] { return mirrored->findAll(words).size(); }), words.size());

    std::println("\nGeneration: 1000 examples of [a-z]{{3}}\\d{{2}}");
    const auto identifiers = Pattern::compile(R"([a-z]{3}\d{2})");
    report("1000 examples", "Algex", measure([&] { return identifiers->generateExamples({.count = 1000, .maximumLength = 5}).size(); }), 0);
    return 0;
}
