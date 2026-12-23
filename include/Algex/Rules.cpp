#include "Algex/Rules.hpp"

#include "Algex/RuleFamily.hpp"
#include "Algex/RuleTree.hpp"
#include "Algex/SharedRule.hpp"

namespace Algex {

const std::string& Rule::name() const
{
    return held->texts.name;
}

const std::string& Rule::expression() const
{
    return held->texts.expression;
}

const std::string& Rule::condition() const
{
    return held->texts.condition;
}

void Rule::setName(std::string name)
{
    held->texts.name = std::move(name);
}

void Rule::setExpression(std::string expression)
{
    held->texts.expression = std::move(expression);
}

void Rule::setCondition(std::string condition)
{
    held->texts.condition = std::move(condition);
}

std::vector<RuleSource> Rule::sourcesOfTheTree() const
{
    return sourcesOfTheTreeOf(*held);
}

void Rules::letItsOwnRuleBeGivenRules()
{
    ownRule.held->canBeGivenRules = true;
}

void Rules::referTo(const HeldRule& other)
{
    RuleFamily::give(*ownRule.held, *other);
}

std::size_t Rules::stopReferringTo(const HeldRule& other)
{
    return RuleFamily::takeBack(*ownRule.held, *other);
}

std::size_t Rules::remove(std::string_view name)
{
    return RuleFamily::takeBackThoseNamed(*ownRule.held, name);
}

}
