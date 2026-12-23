#include "Algex/Algex.hpp"
#include "tools/PatternTesting.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <source_location>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

// A Rules keeps alive the rules it was given: whatever becomes of the objects that held them, each rule stays what the
// program last made of it. `make DEBUG=1 test` runs these tests with the sanitizers, which see a rule that is read
// after its end and one that is never freed.

using namespace Algex;
using PatternTesting::patternOf;
using PatternTesting::RepeatableRandom;
using Testing::expectEqual;
using Testing::expectTrue;

// A vector that grows moves its elements only when moving cannot fail, and copies them otherwise.
static_assert(std::is_nothrow_move_constructible_v<Rule> && std::is_nothrow_move_constructible_v<Rules>);

namespace {

bool accepts(const Rules& rules, std::string_view word, std::source_location location = std::source_location::current())
{
    return patternOf(Pattern::compile(rules), location).accepts(word);
}

Rules lineOfALocalWordAndNumber()
{
    const Rule word("Word", R"(\w+)");
    const Rule number("Number", R"(\d+)");
    return Rules("Line", "<Word>: <Number>", word, number);
}

struct ExpressionAndTerm {
    Rules expression{"Expression", R"(<Term>(\+<Term>)*)"};
    Rules term{"Term", R"(<Digits>|\(<Expression>\))"};

    ExpressionAndTerm()
    {
        const Rule digits("Digits", "[0-9]+");
        expression.add(term);
        term.add(digits, expression);
    }
};

}

// ─── What becomes of the objects that held the rules ─────────────────────────

TEST_CASE(lifetimeOfTheRulesOfAFunctionThatReturnsARules)
{
    const Rules line = lineOfALocalWordAndNumber();
    expectTrue(accepts(line, "cpu: 42") && !accepts(line, "cpu: x"), "the rules of the function are gone, and what they say is not");
    expectEqual(patternOf(Pattern::compile(line)).show(), "Line = <Word>: <Number>\n  Word = \\w+\n  Number = \\d+\n");
    const Rules lines("Lines", R"((<Line>\n)*)", line);
    expectTrue(accepts(lines, "cpu: 42\nram: 7\n"), "and it is given to another Rules like any other");
}

TEST_CASE(lifetimeOfRulesThatWereGivenEachOther)
{
    const Rules expression = ExpressionAndTerm().expression;
    expectTrue(accepts(expression, "1+(2+(3))+4") && !accepts(expression, "1+(2"), "one of the two is enough to keep both");
    const Rules term = std::move(ExpressionAndTerm().term);
    expectTrue(accepts(term, "(1+2)") && !accepts(term, "1+2"), "whichever it is");

    std::optional<Rules> first(Rules("First", "a<Second>?"));
    std::optional<Rules> second(Rules("Second", "b<First>?", *first));
    first->add(*second);
    first.reset();
    expectTrue(accepts(*second, "babab") && !accepts(*second, "aba"), "the first one goes and the second one still calls it");
}

TEST_CASE(lifetimeOfRulesHeldByAVectorThatGrows)
{
    std::vector<Rule> keywords;
    Rules anyKeyword("Keyword", "<if>|<then>|<else>|<while>|<do>");
    for (const char* keyword : {"if", "then", "else", "while", "do"}) {
        anyKeyword.add(keywords.emplace_back(keyword, keyword));
    }
    expectTrue(accepts(anyKeyword, "if") && accepts(anyKeyword, "do") && !accepts(anyKeyword, "done"), "the elements moved several times and are the same rules");
    keywords.front().setExpression("IF");
    expectTrue(accepts(anyKeyword, "IF") && !accepts(anyKeyword, "if"), "a change made through the vector is seen");
    keywords.clear();
    expectTrue(accepts(anyKeyword, "IF") && accepts(anyKeyword, "while"), "the vector is empty and nothing is lost");
}

TEST_CASE(lifetimeOfRulesThatAVectorMovesAround)
{
    const auto ruleNamed = [](std::string_view name) { return Rule(std::string(name), std::string(name)); };
    std::vector<Rule> letters;
    for (const char* name : {"d", "b", "a", "c"}) {
        letters.push_back(ruleNamed(name));
    }
    Rules word("Word", "<a><b><c><d>", letters[0], letters[1], letters[2], letters[3]);
    const auto everyLetterIsFollowed = [&] {
        for (const std::string_view upperCase : {"ABCD", "abcd"}) {
            for (Rule& letter : letters) {
                const char written = upperCase[static_cast<std::size_t>(letter.name().front() - 'a')];
                letter.setExpression(std::string(1, written));
            }
            if (!accepts(word, upperCase)) {
                return false;
            }
        }
        return true;
    };
    std::ranges::sort(letters, {}, &Rule::name);
    expectTrue(letters.front().name() == "a" && letters.back().name() == "d" && everyLetterIsFollowed(), "sorted");
    letters.insert(letters.begin() + 1, ruleNamed("b"));
    letters.erase(letters.begin() + 1);
    expectTrue(letters.size() == 4 && letters[1].name() == "b" && everyLetterIsFollowed(), "one inserted, then erased");
    std::swap(letters[0], letters[3]);
    std::ranges::rotate(letters, letters.begin() + 2);
    expectTrue(everyLetterIsFollowed(), "swapped and rotated");

    const auto letterNamed = [&](std::string_view name) { return std::ranges::find(letters, name, &Rule::name); };
    letters.erase(letterNamed("b"));
    word.setExpression("<b>*");
    expectTrue(accepts(word, "bb"), "an element that was erased is kept by the Rules it was given to");
    letterNamed("a")->setExpression("A");
    word.setExpression("<a>*");
    expectTrue(accepts(word, "AA"), "and the elements that took its place are still themselves");
}

TEST_CASE(lifetimeOfARuleWrittenInPlace)
{
    const Rules pair("Pair", "<Word>=<Number>", Rule("Word", "[a-z]+"), Rule("Number", "[0-9]+"));
    expectTrue(accepts(pair, "a=1") && !accepts(pair, "1=a"), "no object ever had a name for these rules");
    Rules pairs("Pairs", "(<Pair>;)*");
    pairs.add(Rules("Pair", "<Key>:<Key>", Rule("Key", "[a-z]")));
    expectTrue(accepts(pairs, "a:b;c:d;"), "nor for these");
}

TEST_CASE(lifetimeOfAPatternDoesNotDependOnTheRules)
{
    std::optional<Pattern> pattern;
    {
        const Rules line = lineOfALocalWordAndNumber();
        pattern = *Pattern::compile(line);
    }
    expectTrue(pattern->accepts("cpu: 42") && pattern->show().contains("Word"), "the picture stays when the rules are gone");
}

TEST_CASE(lifetimeOfRulesTakenBackAndGivenAgain)
{
    Rules line("Line", "<Word>");
    std::optional<Rule> word(Rule("Word", "[a-z]+"));
    line.add(*word);
    expectEqual(line.remove(*word), std::size_t{1});
    line.add(*word);
    word.reset();
    expectTrue(accepts(line, "abc"), "given twice, kept once more");
    expectEqual(line.remove("Word"), std::size_t{1});
    expectTrue(!Pattern::compile(line).has_value(), "a rule that nothing holds any more is taken back by its name");
    line.add(Rule("Word", "[0-9]+"));
    expectTrue(accepts(line, "123") && !accepts(line, "abc"), "and another one takes its place");
}

// ─── Copies, moves and assignments ───────────────────────────────────────────

TEST_CASE(lifetimeOfACopyIsItsOwn)
{
    Rule word("Word", "[a-z]+");
    const Rules line("Line", "<Word>", word);
    Rule copy = word;
    copy.setExpression("[0-9]+");
    expectTrue(accepts(line, "abc") && !accepts(line, "123") && word.expression() == "[a-z]+", "changing the copy changes nothing to the rule");

    Rules otherLine = line;
    otherLine.setExpression("<Word>;<Word>");
    word.setExpression("[A-Z]+");
    expectTrue(accepts(line, "ABC") && accepts(otherLine, "A;B"), "a copy of a Rules says something else, and refers to the same rules");

    Rules nested("Nested", R"(\(<Nested>?\))");
    nested.add(nested);
    Rules brackets = nested;
    brackets.setExpression(R"(\[<Nested>?\])");
    expectTrue(accepts(brackets, "[[]]") && !accepts(brackets, "[()]") && accepts(nested, "(())"), "a copy of a Rules that was given itself was given itself too");
}

TEST_CASE(lifetimeOfARuleThatIsAssignedAnotherOne)
{
    Rule word("Word", "[a-z]+");
    const Rules line("Line", "<Word>", word);
    word = Rule("Word", "[0-9]+");
    expectTrue(accepts(line, "123") && !accepts(line, "abc"), "assigning a rule changes it, as its setters do");

    Rule upperCase("Word", "[A-Z]+");
    word = upperCase;
    upperCase.setExpression("never seen");
    expectTrue(accepts(line, "ABC"), "what is assigned stays another rule");

    const Rules otherLine("OtherLine", "<Word>", upperCase);
    word = std::move(upperCase);
    word.setExpression("[!-/]+");
    expectTrue(accepts(otherLine, "!/") && accepts(line, "ABC"), "a rule that a Rules was given moves as itself, and the one it replaces stays with its own Rules");

    Rules text("Text", "<Line>", line);
    Rules number("Line", "[0-9]");
    text.add(number);
    text.remove("Line");
    text.add(number);
    number = Rules("Line", "<Digit><Digit>", Rule("Digit", "[0-9]"));
    expectTrue(accepts(text, "12") && !accepts(text, "1"), "the same holds for a Rules, with the rules it was given");
    Rules& itself = number;
    number = std::as_const(itself);
    expectTrue(accepts(text, "12"), "assigned to itself, it does not change");
    number = std::move(itself);
    expectTrue(accepts(text, "12") && number.name() == "Line", "nor when it is moved to itself");
}

TEST_CASE(lifetimeOfAnObjectWhoseRuleWasMovedAway)
{
    const auto isRefused = [](const auto& use) {
        try {
            use();
        } catch (const std::logic_error&) {
            return true;
        }
        return false;
    };
    Rule word("Word", "[a-z]+");
    Rules line("Line", "<Word>", word);
    const Rule wordFromNowOn = std::move(word);
    expectTrue(accepts(line, "abc") && wordFromNowOn.name() == "Word", "the rule is the same in its new object");
    expectTrue(isRefused([&] { (void)word.name(); }) && isRefused([&] { word.setName("A"); }) && isRefused([&] { line.add(word); }) && isRefused([&] { (void)Pattern::compile(word); })
            && isRefused([&] { const Rule copy = word; }) && isRefused([&] { Rule("A", "a") = word; }),
        "the object it left holds nothing, and says so");
    word = Rule("Digit", "[0-9]");
    line.add(word);
    line.setExpression("<Word><Digit>");
    expectTrue(accepts(line, "abc1"), "until a rule is assigned to it");

    const Rule moved = std::move(word);
    word = moved;
    word.setExpression("[A-F]");
    expectTrue(word.name() == "Digit" && accepts(line, "abc1") && !accepts(line, "abcA"), "a copy of the rule that it held is another rule");
}

// ─── Against a program that never frees anything ─────────────────────────────

namespace {

// The rules of a program as a plain table: each rule keeps its number for ever, and the objects hold numbers.
struct RecordedRule {
    std::string expression;
    std::vector<std::size_t> givenRules;
    bool wasGivenToAnotherRule = false;
};

// The same objects twice: as Rules, and as numbers in the table of all the rules there ever were.
class RecordedProgram {
public:
    explicit RecordedProgram(RepeatableRandom& randomNumbers)
        : random(randomNumbers)
    {
    }

    void doSomething()
    {
        const std::size_t object = anyObject();
        const std::size_t other = anyObject();
        if (!objects[object]) {
            random.oneTimeIn(2) || !objects[other] ? create(object) : random.oneTimeIn(2) ? createByCopy(object, other) : createByMove(object, other);
            return;
        }
        if (!objects[other]) {
            random.oneTimeIn(2) ? destroy(object) : change(object);
            return;
        }
        switch (random.below(8)) {
        case 0: assign(object, other); break;
        case 1: assignByMove(object, other); break;
        case 2: takeBack(object, other); break;
        default: give(object, other); break;
        }
    }

    // The tree of each Rules, read by the library, must be the one that the table gives.
    void expectTheSameTrees() const
    {
        for (std::size_t object = 0; object < objects.size(); ++object) {
            if (objects[object]) {
                expectEqual(treeAsText(objects[object]->sourcesOfTheTree()), treeAsText(object));
            }
        }
    }

private:
    [[nodiscard]] std::size_t anyObject() { return random.below(static_cast<std::uint32_t>(objects.size())); }
    [[nodiscard]] RecordedRule& recordOf(std::size_t object) { return records[numbers[object]]; }

    void create(std::size_t object)
    {
        const std::string expression = std::format("x{}", records.size());
        numbers[object] = records.size();
        records.push_back({expression, {}});
        objects[object].emplace("R", expression);
    }

    void change(std::size_t object)
    {
        recordOf(object).expression += "y";
        objects[object]->setExpression(recordOf(object).expression);
    }

    void createByCopy(std::size_t object, std::size_t copied)
    {
        numbers[object] = records.size();
        records.emplace_back();
        recordTheContentOf(object, copied);
        objects[object].emplace(std::as_const(*objects[copied]));
    }

    void createByMove(std::size_t object, std::size_t moved)
    {
        numbers[object] = numbers[moved];
        objects[object].emplace(std::move(*objects[moved]));
        objects[moved].reset();
    }

    void assign(std::size_t object, std::size_t assigned)
    {
        recordTheContentOf(object, assigned);
        *objects[object] = std::as_const(*objects[assigned]);
    }

    void assignByMove(std::size_t object, std::size_t moved)
    {
        if (object == moved) {
            return;
        }
        if (recordOf(moved).wasGivenToAnotherRule) {
            numbers[object] = numbers[moved];
        } else {
            recordTheContentOf(object, moved);
        }
        *objects[object] = std::move(*objects[moved]);
        objects[moved].reset();
    }

    void recordTheContentOf(std::size_t object, std::size_t copied)
    {
        const std::size_t numberOfTheCopied = numbers[copied];
        const std::vector<std::size_t> givenRules = records[numberOfTheCopied].givenRules;
        recordOf(object).expression = records[numberOfTheCopied].expression;
        recordOf(object).givenRules.clear();
        for (const std::size_t given : givenRules) {
            recordTheGiving(numbers[object], given == numberOfTheCopied ? numbers[object] : given);
        }
    }

    void recordTheGiving(std::size_t rule, std::size_t given)
    {
        if (!std::ranges::contains(records[rule].givenRules, given)) {
            records[rule].givenRules.push_back(given);
        }
        records[given].wasGivenToAnotherRule = records[given].wasGivenToAnotherRule || rule != given;
    }

    void give(std::size_t object, std::size_t given)
    {
        recordTheGiving(numbers[object], numbers[given]);
        objects[object]->add(*objects[given]);
    }

    void takeBack(std::size_t object, std::size_t given)
    {
        const std::size_t removedCount = std::erase(recordOf(object).givenRules, numbers[given]);
        expectEqual(objects[object]->remove(*objects[given]), removedCount);
    }

    void destroy(std::size_t object) { objects[object].reset(); }

    static std::string treeAsText(const std::vector<RuleSource>& sources)
    {
        std::string text;
        for (const RuleSource& source : sources) {
            text += source.expression + ":";
            for (const std::uint32_t callable : source.callableRules) {
                text += std::format(" {}", callable);
            }
            text += "\n";
        }
        return text;
    }

    [[nodiscard]] std::string treeAsText(std::size_t object) const
    {
        std::map<std::size_t, std::size_t> placeOfEachRule;
        std::vector<std::string> lines;
        const auto read = [&](const auto& readAgain, std::size_t number) -> std::size_t {
            const auto [known, isNew] = placeOfEachRule.try_emplace(number, lines.size());
            const std::size_t place = known->second;
            if (isNew) {
                lines.push_back(std::format("{}: {}", records[number].expression, place));
                for (const std::size_t given : records[number].givenRules) {
                    const std::size_t placeOfTheGiven = readAgain(readAgain, given);
                    lines[place] += given == number ? "" : std::format(" {}", placeOfTheGiven);
                }
            }
            return place;
        };
        read(read, numbers[object]);
        std::string text;
        for (const std::string& line : lines) {
            text += line + "\n";
        }
        return text;
    }

    RepeatableRandom& random;
    std::vector<RecordedRule> records;
    std::array<std::optional<Rules>, 14> objects;
    std::array<std::size_t, 14> numbers{};
};

}

TEST_CASE(lifetimeOfRulesInAnyProgramIsLongEnough)
{
    RepeatableRandom random(20261222);
    for (int program = 0; program < 60; ++program) {
        RecordedProgram recorded(random);
        for (int step = 0; step < 400; ++step) {
            recorded.doSomething();
            if (step % 5 == 0) {
                recorded.expectTheSameTrees();
            }
        }
    }
}

// ─── Several threads ─────────────────────────────────────────────────────────

TEST_CASE(lifetimeOfRulesThatSeveralThreadsUseWithoutChangingThem)
{
    const Rule word("Word", "[a-z]+");
    const Rules sum("Sum", R"(<Number>(\+<Number>)*)", Rule("Number", "[0-9]+"));
    const Pattern anySum = patternOf(Pattern::compile(sum));
    std::array<int, 4> countOfRightAnswers{};
    std::vector<std::thread> threads;
    for (int& count : countOfRightAnswers) {
        threads.emplace_back([&word, &sum, &anySum, &count] {
            for (int turn = 0; turn < 300; ++turn) {
                const Rule copyOfTheWord = word;
                const Rules copyOfTheSum = sum;
                const Rules line("Line", "<Word>=<Sum>", word, sum);
                const Rules lines("Lines", "(<Line>;)*(<Word>=<Sum>)?", line, copyOfTheWord, copyOfTheSum);
                const auto pattern = Pattern::compile(lines);
                count += pattern && pattern->accepts("a=1+2;b=3;c=4") && !pattern->accepts("a=1+;") && anySum.accepts("1+2") ? 1 : 0;
            }
        });
    }
    std::ranges::for_each(threads, &std::thread::join);
    expectTrue(std::ranges::all_of(countOfRightAnswers, [](int count) { return count == 300; }),
        "each thread copies, gives and compiles the same rules, asks the same pattern, and forgets its own rules around them");
}
