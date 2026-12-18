#include "Algex/Algex.hpp"

#include <chrono>
#include <cstddef>
#include <print>
#include <string>
#include <string_view>

namespace {

// The reference recognizer is not meant to be fast: these timings only tell how long a word it can reasonably take.
void measure(std::string_view title, std::string_view patternSource, const std::string& word, bool expectedAnswer)
{
    const auto pattern = Algex::Pattern::compile(patternSource);
    if (!pattern) {
        std::println("{}: the pattern is refused", title);
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    const bool answer = pattern->accepts(word);
    const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - start;
    std::println("{:<34} {:>4} characters  {:>9.2f} ms  {}", title, word.size(), elapsed.count(), answer == expectedAnswer ? "" : "UNEXPECTED ANSWER");
}

std::string repeated(std::string_view text, std::size_t count)
{
    std::string repetition;
    for (std::size_t turn = 0; turn < count; ++turn) {
        repetition += text;
    }
    return repetition;
}

}

int main()
{
    for (const std::size_t size : {8U, 16U, 32U, 64U}) {
        measure("balanced parentheses", "S = '(' S ')' S | ''", repeated("(", size) + repeated(")", size), true);
        measure("three equal blocks", "ABC = 'a'{n} 'b'{n} 'c'{n}", repeated("a", size) + repeated("b", size) + repeated("c", size), true);
        measure("sum of two blocks", "SUM = 'a'{n} 'b'{m} 'a'{p} where p == n + m", repeated("a", size) + repeated("b", size) + repeated("a", 2 * size), true);
        measure("lines of their own length", "Lines = Line*  Line = 'a'{n} 'b'{n} ';'", repeated("aabb;ab;", size / 2), true);
        measure("a remainder", "A = [ab]{n} where n % 7 == 3", repeated("abababa", size / 4) + "aba", true);
    }
}
