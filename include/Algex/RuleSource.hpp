#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Algex {

// The name of a rule or of a variable is at most this many characters long: a message that names one stays short.
inline constexpr std::size_t maximumLengthOfAName = 256;

// A rule that shares its name is told apart by its full name, which holds one name for each rule above it. This is
// the largest number of rules it may lie under; deeper, it must be given a name of its own.
inline constexpr std::size_t maximumRulesAboveASharedName = 256;

// One rule as the compiler receives it: its three texts, and the rules its expression may call.
struct RuleSource {
    std::string name;
    std::string expression;
    std::string condition;
    // Their numbers among the rules compiled together. The expression writes the name of each one between < and >.
    std::vector<std::uint32_t> callableRules = {};
    // How messages and the kernel name the rule when another rule compiled with it bears the same name: the names of
    // the rules from the one that is compiled down to it, Line.Key.Word. Empty when the name is enough.
    std::string fullName = {};
    // Whether it is the rule of a Rules, which calls the rules it is given; otherwise it calls nothing but itself.
    bool canBeGivenRules = false;
    // Whether it shares its name and lies under too many rules to be given a full name.
    bool sharesItsNameTooDeep = false;
};

[[nodiscard]] inline const std::string& nameAmongAllRules(const RuleSource& rule)
{
    return rule.fullName.empty() ? rule.name : rule.fullName;
}

// How a rule is shown on one line:  name = expression where condition
// A name that is empty and a condition that holds nothing but spaces are left out. This is a way to show a rule and
// nothing else: no text of this form is ever read, and the word between an expression and its condition is written
// here only.
[[nodiscard]] inline std::string shownOnOneLine(std::string_view name, std::string_view expression, std::string_view condition)
{
    constexpr std::string_view afterTheName = " = ";
    constexpr std::string_view beforeTheCondition = " where ";
    std::string line;
    if (!name.empty()) {
        line.append(name).append(afterTheName);
    }
    line.append(expression);
    if (condition.find_first_not_of(" \t\r\n") != std::string_view::npos) {
        line.append(beforeTheCondition).append(condition);
    }
    return line;
}

}
