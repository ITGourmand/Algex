#pragma once

#include "Algex/HeldRule.hpp"
#include "Algex/RuleSource.hpp"

#include <concepts>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Algex {

// One rule as it is written: a name, an expression and a condition (docs/syntax.md).
// A Rules that is given it calls it by <name>; its own expression calls no rule but itself. The condition bears on the
// variables of the expression and on nothing else.
//
// A copy is another rule, which says the same. Assigning to a rule changes it, as its setters do. Moved to another
// object, a rule stays the same rule for the Rules that were given it.
class Rule {
public:
    Rule(std::string name, std::string expression, std::string condition = {})
        : held(std::move(name), std::move(expression), std::move(condition))
    {
    }

    [[nodiscard]] const std::string& name() const;
    [[nodiscard]] const std::string& expression() const;
    [[nodiscard]] const std::string& condition() const;

    // Renaming a rule does not rewrite the calls <name> written in the expressions of the Rules that are given it.
    void setName(std::string name);
    void setExpression(std::string expression);
    void setCondition(std::string condition);

    // What Pattern::compile reads: this rule alone, which calls nothing but itself.
    [[nodiscard]] std::vector<RuleSource> sourcesOfTheTree() const;

private:
    friend class Rules;

    HeldRule held;
};

class Rules;

template <class Candidate>
concept RuleOrRules = std::same_as<Candidate, Rule> || std::same_as<Candidate, Rules>;

// A rule and the rules its expression calls. Between < and >, a name is the name of a rule that this Rules was given,
// or its own name; a rule given to another Rules is not seen from here, and two rules of one name may live in two
// different Rules.
//
// The rules it is given are referred to, not copied: a change made to one of them later is seen at the next
// compilation. They live as long as this object needs them, whatever becomes of the objects that held them: a function
// may build its rules and return the Rules that calls them. Its own rule belongs to it: given as a Rule, it is copied.
class Rules {
public:
    template <RuleOrRules... Others>
    explicit Rules(Rule start, const Others&... others)
        : ownRule(std::move(start))
    {
        letItsOwnRuleBeGivenRules();
        add(others...);
    }

    template <RuleOrRules... Others>
    Rules(std::string name, std::string expression, const Others&... others)
        : Rules(Rule(std::move(name), std::move(expression)), others...)
    {
    }

    [[nodiscard]] const std::string& name() const { return ownRule.name(); }
    [[nodiscard]] const std::string& expression() const { return ownRule.expression(); }
    [[nodiscard]] const std::string& condition() const { return ownRule.condition(); }

    void setName(std::string name) { ownRule.setName(std::move(name)); }
    void setExpression(std::string expression) { ownRule.setExpression(std::move(expression)); }
    void setCondition(std::string condition) { ownRule.setCondition(std::move(condition)); }

    // Refers to these rules too; one it already refers to is not added twice.
    template <RuleOrRules... Others>
    void add(const Others&... others)
    {
        (referTo(ruleHeldBy(others)), ...);
    }

    // Stops referring to these rules, and answers how many of them it referred to.
    template <RuleOrRules... Others>
    std::size_t remove(const Others&... others)
    {
        return (stopReferringTo(ruleHeldBy(others)) + ... + std::size_t{0});
    }

    // The same for the rules it was given that bear this name now.
    std::size_t remove(std::string_view name);

    // What Pattern::compile reads: its own rule, then the rules it was given, each one followed by its own, and each
    // rule once however many Rules refer to it.
    [[nodiscard]] std::vector<RuleSource> sourcesOfTheTree() const { return ownRule.sourcesOfTheTree(); }

private:
    [[nodiscard]] static const HeldRule& ruleHeldBy(const Rule& rule) { return rule.held; }
    [[nodiscard]] static const HeldRule& ruleHeldBy(const Rules& rules) { return rules.ownRule.held; }

    void letItsOwnRuleBeGivenRules();
    void referTo(const HeldRule& other);
    std::size_t stopReferringTo(const HeldRule& other);

    Rule ownRule;
};

}
