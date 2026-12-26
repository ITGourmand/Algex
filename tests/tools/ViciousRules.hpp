#pragma once

#include "PatternTesting.hpp"

#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

// Rules written to mislead a reader that takes short cuts: beginnings that look alike, calls between marks that may be
// taken for one another, counts that go on while another rule is called, lists that are regular expressions in disguise.
// Some of them are refused by the compiler.
namespace ViciousRules {

using PatternTesting::RepeatableRandom;
using PatternTesting::TestedRules;

class ViciousRulesWriter {
public:
    explicit ViciousRulesWriter(RepeatableRandom& randomSource)
        : random(randomSource)
    {
    }

    TestedRules writeBranchesThatBeginAlike()
    {
        const std::string head = oneOf(heads);
        const std::string otherHead = oneOf(heads);
        const auto writeBranch = [&] { return (random.oneTimeIn(4) ? otherHead : head) + (random.oneTimeIn(3) ? otherHead : "") + oneOf(tails) + (random.oneTimeIn(3) ? oneOf(tails) : ""); };
        const auto writeChoice = [&] {
            std::string choice = writeBranch();
            for (int count = random.between(1, 3); count > 0; --count) {
                choice += "|" + (random.oneTimeIn(5) ? std::format("({}|{})", writeBranch(), writeBranch()) : random.oneTimeIn(6) ? "<R>" : random.oneTimeIn(8) ? "<T>" : writeBranch());
            }
            return choice;
        };
        const std::string outer = writeChoice();
        const std::string inner = writeChoice() + "|a";
        constexpr std::string_view withoutCall[] = {"a*b", "a|ab|b*", "a*(b|a)"};
        return {{"S", outer, writeConditionFor(outer)}, {"R", inner, writeConditionFor(inner)}, {"T", oneOf(withoutCall), writeConstantCondition()}};
    }

    TestedRules writeCallsBetweenMarks()
    {
        constexpr std::string_view marks[] = {"a", "b", "ab", "ba", "()", "a?", "[ab]", "a*", "a+", "", "", "b*", "(a|bb)", "b?a", "aa"};
        constexpr std::string_view calls[] = {"<S>", "<S>", "<S>", "<S>", "<S>?", "<S>*", "<S>+", "<S>{2}", "<S>{3}", "(<S>|b)", "(<S>|<S>a)", "<S>{1,2}"};
        constexpr std::string_view withoutCall[] = {"a", "b", "()", "a|b", "ab", "a*", "b?a", "aa|b", "[ab]", "a+"};
        std::string expression;
        for (int branch = random.between(1, 3); branch > 0; --branch) {
            expression += oneOf(marks);
            for (int count = random.between(1, 4); count > 0; --count) {
                expression += oneOf(calls) + oneOf(marks);
            }
            expression += "|";
        }
        return {{"S", expression + oneOf(withoutCall)}};
    }

    TestedRules writeCountsAroundCalls()
    {
        constexpr std::string_view outer[] = {"<R>|b", "<R>|<S><S>|a", "<R>|<T>|a", "<R>|<S>b<S>|a", "<R><S>|a", "<S><R>|b", "<R>|<S><S><S>|b", "(<R>|a)<S>?|b", "<R>|()", "<R>|<S><T><S>|b"};
        const std::string first = writeChoiceOf(partsThatCount);
        const std::string second = writeChoiceOf(partsThatCount);
        return {{"S", oneOf(outer)}, {"R", first, writeConditionFor(first)}, {"T", second, writeConditionFor(second)}};
    }

    TestedRules writeListsOfLists()
    {
        constexpr std::string_view outer[] = {"<S><R>|<S>", "(<S>a){n}<S>{n}", "<S>{n}b{n}", "(<S>)*", "a{n}<S>b{n}", "<S>?<S>", "(<S>|b){n}a{m}", "<S>{2}", "(<S>b)*<S>", "a<S>|b<S>|<S>", "(<S>|<R>)*", "<R>{n}<S>{m}"};
        constexpr std::string_view letters[] = {"a", "b", "[ab]", "a|b", "ab|a", "a?", "a+", "b*a", "()|b"};
        const std::string top = oneOf(outer);
        return {{"T", top, writeConditionFor(top)}, {"S", writeListOf("<R>", "<S>"), writeConstantCondition()}, {"R", writeListOf("<C>", "<R>"), writeConstantCondition()}, {"C", oneOf(letters)}};
    }

    // Counts that are read in every way, under conditions of every shape: bounds, comparisons and remainders, joined by and,
    // or and not.
    TestedRules writeConditionsOnEveryCount()
    {
        constexpr std::string_view outer[] = {"<R>", "<R>|<T>", "(<R>|b)*", "(<R>b)*", "<R><T>", "<R>*", "a<S>b|<R>", "<S><S>|<R>|b", "(<R>|<T>)*", "(<R>a){1,3}", "<R>|a<S>", "[ab]*<R>[ab]*", "<R><R>"};
        const std::string first = writeCountedParts();
        const std::string second = writeCountedParts();
        return {{"S", oneOf(outer)}, {"R", first, writeConditionOnEveryCountOf(first)}, {"T", second, writeConditionOnEveryCountOf(second)}};
    }

private:
    static constexpr std::string_view heads[] = {"a*", "b*", "[ab]", "a+", "a?", "(a|b)", "(ab)*", "<R>", "<S>", "a{2}", "a{1,2}", "(ba|a)", "a{n}", "(a|b){n}", "()", "(a*b)*", "(<R>|a)", "(<S>|b)", "<S>?",
        "<R>*", "(a|<R>b)+", "b{,2}", "a{0}", "(()|a)", "<T>", "(<T>a|b)", "(a|a*)*"};
    static constexpr std::string_view tails[] = {"a", "b", "()", "a*", "<S>", "<R>", "b<S>", "<S>b", "b{n}", "a{n}b", "<S>a", "[ab]", "(a|b)*", "<T>", "b<T>", "<S><S>", "ab"};
    static constexpr std::string_view partsThatCount[] = {"<S>", "<S>", "<S>", "a", "b", "a{n}", "b{n}", "a{m}", "b{m}", "(a|b){n}", "(<S>|a)", "(<S>a){n}", "a*", "()", "(b|<S>)", "(<S>|a{n}<S>)", "(b{n}|a)",
        "(a{n}|<S>)", "[ab]", "<S>?", "(<S>|b(){n})"};

    template <std::size_t count>
    std::string oneOf(const std::string_view (&choices)[count])
    {
        return std::string(choices[random.below(static_cast<std::uint32_t>(count))]);
    }

    template <std::size_t count>
    std::string writeChoiceOf(const std::string_view (&parts)[count])
    {
        std::string choice;
        for (int branch = random.between(1, 3); branch > 0; --branch) {
            choice += choice.empty() ? "" : "|";
            for (int part = random.between(2, 5); part > 0; --part) {
                choice += oneOf(parts);
            }
        }
        return choice;
    }

    std::string writeCountedParts()
    {
        constexpr std::string_view bodies[] = {"a", "a", "a", "b", "b", "[ab]", "(ab)", "(a|aa)", "(a|b)", "(a?)", "(b*a)", "(ba|b)", "(a|())", "()"};
        constexpr std::string_view between[] = {"", "", "", "", "a", "b", "a*", "b?", "[ab]*", "(a|b)", "b*"};
        std::string expression = oneOf(between);
        for (int part = random.between(1, 3); part > 0; --part) {
            expression += std::format("{}{{{}}}{}", oneOf(bodies), random.oneTimeIn(2) ? "n" : "m", oneOf(between));
        }
        return expression;
    }

    std::string writeConditionOnEveryCountOf(const std::string& expression)
    {
        std::string condition;
        for (int comparison = random.between(1, 3); comparison > 0; --comparison) {
            const std::string another = writeComparisonOfTheCountsOf(expression);
            condition = condition.empty() ? another : random.oneTimeIn(4) ? std::format("not ({}) and {}", condition, another) : random.oneTimeIn(3) ? std::format("({}) or {}", condition, another) : std::format("({}) and {}", condition, another);
        }
        return condition;
    }

    std::string writeComparisonOfTheCountsOf(const std::string& expression)
    {
        constexpr std::string_view comparators[] = {"==", "==", "==", "!=", "<", "<=", ">", ">="};
        const auto count = [&] { return expression.contains("{n}") && (!expression.contains("{m}") || random.oneTimeIn(2)) ? "n" : "m"; };
        const auto term = [&]() -> std::string {
            switch (random.below(6)) {
            case 0: return std::format("{}*{}", random.between(2, 3), count());
            case 1: return std::format("{} + {}", count(), count());
            case 2: return std::format("{} - {}", count(), count());
            case 3: return std::format("{} - {}", random.between(0, 4), count());
            default: return count();
            }
        };
        const auto remainder = [&] { return std::format("({}) % {}", term(), random.between(1, 4)); };
        switch (random.below(6)) {
        case 0:
        case 1: return std::format("{} {} {}", remainder(), oneOf(comparators), random.between(0, 3));
        case 2: return std::format("{} {} {}", remainder(), oneOf(comparators), random.oneTimeIn(2) ? remainder() : count());
        case 3: return std::format("({} + {}) % {} {} {}", remainder(), count(), random.between(2, 3), oneOf(comparators), random.between(0, 2));
        case 4: return std::format("{} {} {}", term(), oneOf(comparators), term());
        default: return std::format("{} {} {}", count(), oneOf(comparators), random.between(0, 4));
        }
    }

    std::string writeListOf(std::string_view item, std::string_view list)
    {
        constexpr std::string_view marks[] = {"a", "b", "", "", "a*", "b?", "ab", "()"};
        const std::string mark = oneOf(marks);
        switch (random.below(7)) {
        case 0: return std::format("{}{}{}|{}", item, mark, list, item);
        case 1: return std::format("{}{}{}|{}", list, mark, item, item);
        case 2: return std::format("{}{}{}|{}", list, mark, list, item);
        case 3: return std::format("{}{}{}|()", item, mark, list);
        case 4: return std::format("{}{}{}{}|{}", list, list, mark, list, item);
        case 5: return std::format("{}|{}|{}{}", list, item, list, mark);
        default: return std::format("a{}b|{}", list, item);
        }
    }

    std::string writeConditionFor(const std::string& expression)
    {
        constexpr std::string_view onBoth[] = {"n == m", "n < m", "n + m == 3", "n == 2 * m", "n % 2 == 0 or m > 1", "n > 0 and m < 2"};
        constexpr std::string_view onOne[] = {"n > 0", "n < 3", "n == 1 or n == 3", "n % 2 == 1", "n > 1", "n == 2"};
        if (expression.contains("{m}")) {
            return expression.contains("{n}") ? oneOf(onBoth) : "";
        }
        return expression.contains("{n}") && random.oneTimeIn(2) ? oneOf(onOne) : writeConstantCondition();
    }

    std::string writeConstantCondition() { return random.oneTimeIn(10) ? "1 > 2" : random.oneTimeIn(10) ? "2 > 1" : ""; }

    RepeatableRandom& random;
};

}
