#include "Algex/WordExplainer.hpp"

#include "Algex/ConditionAnswers.hpp"
#include "Algex/CountingSteps.hpp"
#include "Algex/FirstNumber.hpp"
#include "Algex/Overloaded.hpp"
#include "Algex/ReadingSteps.hpp"
#include "Algex/Readings.hpp"
#include "Algex/WordReader.hpp"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <utility>
#include <variant>

namespace Algex {

namespace {

// Reads a word as WordReader does, with fewer shortcuts, and remembers where each reading comes from. A reading comes from
// an earlier one, so going back always ends. What cannot lead to the next character is left aside, until the word stops:
// then everything that was possible there is looked for.
class Explainer {
public:
    Explainer(const KernelPattern& rulesToTellOf, const ReadingSteps& stepsOfTheRules, LimitsOfAnExplanation limitsToKeep)
        : pattern(rulesToTellOf)
        , steps(stepsOfTheRules)
        , limits(limitsToKeep)
        , conditions(stepsOfTheRules.pattern)
        , conditionsAskedAtEachTurn(stepsOfTheRules.pattern, 10'000, 1'000'000)
        , conditionsAskedForValues(stepsOfTheRules.pattern, 100'000, 10'000'000)
        , lastCallOf(stepsOfTheRules.calledRules.size())
    {
    }

    // Throws TooManyReadings.
    Explanation explain(std::u32string_view word)
    {
        static_cast<void>(callHere(0));
        for (const char32_t nextCharacter : word) {
            character = nextCharacter;
            followEveryReading();
            if (readingsAfterTheCharacter.isEmpty()) {
                return whyItStopsHere();
            }
            goToTheNextPosition();
        }
        character = endOfTheWord;
        followEveryReading();
        return hasEndedHere(0) ? howItWasRead() : whyItStopsHere();
    }

private:
    using ReadingIndex = std::uint32_t;
    using EndIndex = std::uint32_t;

    static constexpr std::uint32_t none = std::numeric_limits<std::uint32_t>::max();
    static constexpr char32_t endOfTheWord = std::numeric_limits<char32_t>::max();

    // The reading before this one in the same call and, when it waited for another call, the end of that one.
    struct Origin {
        ReadingIndex before = none;
        EndIndex endOfTheCall = none;
    };

    struct ReadingThatWaits {
        ReadingIndex reading = none;
        CallIndex call = 0;
        PlaceIndex next = 0;
        PlaceIndex nextAfterTheEmptyWord = 0;
        std::uint32_t whatMayComeNext = 0;
        std::vector<AllowedValues> counts;
    };

    struct WhatMayFollow {
        CharacterSet characters;
        bool orTheEndOfTheWord = false;
    };

    struct OpenCall {
        std::uint32_t calledRule = 0;
        std::size_t begin = 0;
        EndIndex lastEnd = none;
        std::vector<ReadingThatWaits> waiting;
        // Looked for when it is asked about, and shared by calls that end one after the other.
        std::shared_ptr<const WhatMayFollow> follows;
    };

    struct EndOfACall {
        CallIndex call = 0;
        std::size_t position = 0;
        ReadingIndex lastReading = none;
        ValuationBox values;
    };

    // One turn more of a repetition, which the condition of its rule does not allow.
    struct RefusedTurn {
        CallIndex call = 0;
        ReadingIndex reading = none;
        PlaceIndex next = 0;
        std::vector<AllowedValues> counts;
        ValuationBox values;
        // The reading that takes it all the same, once the word has stopped.
        ReadingIndex readingBeyond = none;
    };

    struct CallAtAPosition {
        std::size_t position = noPosition;
        CallIndex call = 0;
    };

    // ─── Reading ─────────────────────────────────────────────────────────────

    void followEveryReading()
    {
        for (; followedCount < readingsHere.size(); ++followedCount) {
            followTheStepsOf(followedCount);
            refuseTooManyReadings();
        }
    }

    void refuseTooManyReadings() const
    {
        const std::size_t byteCount = origins.size() * sizeof(Origin) + bytesOfTheCalls + readingsHere.byteCount() + readingsAfterTheCharacter.byteCount();
        if (origins.size() > limits.mostReadings || byteCount > limits.mostBytes) {
            throw TooManyReadings("Algex: there are too many ways to read this word for an explanation");
        }
    }

    void goToTheNextPosition()
    {
        ++position;
        std::swap(readingsHere, readingsAfterTheCharacter);
        readingsAfterTheCharacter.clear();
        firstReadingHere = origins.size();
        origins.insert(origins.end(), originsAfterTheCharacter.begin(), originsAfterTheCharacter.end());
        originsAfterTheCharacter.clear();
        followedCount = 0;
    }

    void followTheStepsOf(std::size_t readingHere)
    {
        const Reading reading = readingsHere[readingHere];
        // The readings move while others are added to them.
        const std::vector<AllowedValues> counts(readingsHere.countsOf(readingHere).begin(), readingsHere.countsOf(readingHere).end());
        const ReadingIndex index = static_cast<ReadingIndex>(firstReadingHere + readingHere);
        for (const Step& step : steps.stepsFrom(reading.place)) {
            std::visit(
                Overloaded{
                    [&](const ReadCharacter& readCharacter) {
                        if (steps.characterTests[readCharacter.test].isPassedBy(character)) {
                            add(readingsAfterTheCharacter, originsAfterTheCharacter, reading.call, readCharacter.next, counts, {index, none});
                        }
                    },
                    [&](const CallRule& call) { callRule(call, reading.call, counts, index); },
                    [&](const EndCall& end) { endCall(end, reading.call, counts, index); },
                    [&](const CheckCondition& check) { checkCondition(check, reading.call, counts, index); },
                    [&](const TakeOneTurnMore& turn) { takeOneTurnMore(turn, reading.call, counts, index); },
                    // The steps of an explanation count every turn one by one.
                    [](const ReadBlock&) { std::unreachable(); },
                    [&](const auto& stepThatCounts) {
                        std::vector<AllowedValues> countsAfter = counts;
                        if (take(stepThatCounts, countsAfter)) {
                            add(readingsHere, origins, reading.call, stepThatCounts.next, countsAfter, {index, none});
                        }
                    },
                },
                step);
        }
    }

    static void add(Readings& readings, std::vector<Origin>& originsOfTheReadings, CallIndex call, PlaceIndex place, std::span<const AllowedValues> counts, Origin origin)
    {
        const std::size_t readingCountBefore = readings.size();
        readings.add(call, place, counts);
        if (readings.size() > readingCountBefore) {
            originsOfTheReadings.push_back(origin);
        }
    }

    // ─── Calls ───────────────────────────────────────────────────────────────

    [[nodiscard]] CallIndex callHere(std::uint32_t calledRule)
    {
        CallAtAPosition& lastCall = lastCallOf[calledRule];
        if (lastCall.position != position) {
            lastCall = {position, static_cast<CallIndex>(calls.size())};
            calls.push_back({calledRule, position, none, {}, nullptr});
            bytesOfTheCalls += sizeof(OpenCall) + sizeof(WhatMayFollow);
            const std::vector<AllowedValues> noCount(steps.calledRules[calledRule].countCount);
            add(readingsHere, origins, lastCall.call, steps.calledRules[calledRule].firstPlace, noCount, {});
        }
        return lastCall.call;
    }

    void callRule(const CallRule& step, CallIndex call, const std::vector<AllowedValues>& counts, ReadingIndex reading)
    {
        const WhatMayCome& beginning = steps.calledRules[step.calledRule].beginning;
        if (!everythingIsLookedFor && !beginning.mayBeTheEndOfTheCall && !beginning.characters.isPassedBy(character)) {
            return;
        }
        const CallIndex called = callHere(step.calledRule);
        const ReadingThatWaits& waiting = calls[called].waiting.emplace_back(reading, call, step.next, step.nextAfterTheEmptyWord, step.whatMayComeNext, counts);
        bytesOfTheCalls += sizeof(ReadingThatWaits) + counts.size() * sizeof(AllowedValues);
        if (hasEndedHere(called)) {
            goOn(waiting, called);
        }
    }

    void endCall(const EndCall& step, CallIndex call, const std::vector<AllowedValues>& counts, ReadingIndex reading)
    {
        if (hasEndedHere(call) || (!everythingIsLookedFor && !theCharacterMayFollow(call))) {
            return;
        }
        EndOfACall end{call, position, reading, valuationsIn(steps, step.rule, counts)};
        if (conditions.conditionHoldsSomewhereIn(end.values, step.rule)) {
            sendOnTheReadingsThatWaitFor(std::move(end));
        } else if (everythingIsLookedFor && isWritten(call)) {
            failedEnds.push_back(std::move(end));
        }
    }

    void sendOnTheReadingsThatWaitFor(EndOfACall end)
    {
        const CallIndex call = end.call;
        calls[call].lastEnd = static_cast<EndIndex>(ends.size());
        bytesOfTheCalls += sizeof(EndOfACall) + end.values.size() * sizeof(AllowedValues);
        ends.push_back(std::move(end));
        for (const ReadingThatWaits& waiting : calls[call].waiting) {
            goOn(waiting, call);
        }
    }

    // Others may still come to wait for a call that begins here.
    bool theCharacterMayFollow(CallIndex call)
    {
        if (calls[call].begin == position) {
            return true;
        }
        const WhatMayFollow& follows = *whatMayFollow(call);
        return character == endOfTheWord ? follows.orTheEndOfTheWord : follows.characters.contains(character);
    }

    // What the readings that wait for the call may read next and, when that may be nothing, what may follow their own calls.
    // A list that ends with a list thus asks its last one only.
    std::shared_ptr<const WhatMayFollow> whatMayFollow(CallIndex call)
    {
        if (calls[call].follows) {
            return calls[call].follows;
        }
        std::vector<std::shared_ptr<const WhatMayFollow>> known;
        WhatMayFollow follows;
        std::vector<CallIndex> toLookAt{call};
        for (std::size_t next = 0; next < toLookAt.size(); ++next) {
            follows.orTheEndOfTheWord = follows.orTheEndOfTheWord || toLookAt[next] == 0;
            for (const ReadingThatWaits& waiting : calls[toLookAt[next]].waiting) {
                const WhatMayCome& comes = steps.whatMayCome[waiting.whatMayComeNext];
                follows.characters = follows.characters.joinedWith(comes.characters.characterSet());
                if (comes.mayBeTheEndOfTheCall && calls[waiting.call].follows) {
                    known.push_back(calls[waiting.call].follows);
                } else if (comes.mayBeTheEndOfTheCall && !std::ranges::contains(toLookAt, waiting.call)) {
                    toLookAt.push_back(waiting.call);
                }
            }
        }
        const bool isWhatFollowsAnotherCall = known.size() == 1 && follows.characters.isEmpty() && !follows.orTheEndOfTheWord;
        for (const std::shared_ptr<const WhatMayFollow>& others : known) {
            follows.characters = follows.characters.joinedWith(others->characters);
            follows.orTheEndOfTheWord = follows.orTheEndOfTheWord || others->orTheEndOfTheWord;
        }
        calls[call].follows = isWhatFollowsAnotherCall ? known.front() : std::make_shared<const WhatMayFollow>(std::move(follows));
        return calls[call].follows;
    }

    void goOn(const ReadingThatWaits& waiting, CallIndex ended)
    {
        const PlaceIndex next = calls[ended].begin == position ? waiting.nextAfterTheEmptyWord : waiting.next;
        add(readingsHere, origins, waiting.call, next, waiting.counts, {waiting.reading, calls[ended].lastEnd});
    }

    [[nodiscard]] RuleIndex ruleOf(CallIndex call) const { return steps.calledRules[calls[call].calledRule].rule; }

    // The translation to the kernel makes the other ones, of a star for example. Nothing is told of them.
    [[nodiscard]] bool isWritten(CallIndex call) const { return !pattern.rules[ruleOf(call)].isGenerated; }

    [[nodiscard]] bool hasEndedHere(CallIndex call) const { return calls[call].lastEnd != none && ends[calls[call].lastEnd].position == position; }

    void checkCondition(const CheckCondition& step, CallIndex call, const std::vector<AllowedValues>& counts, ReadingIndex reading)
    {
        const std::span<const AllowedValues> countsOfTheRule = std::span(counts).subspan(step.firstCount, steps.countsOfRule[step.rule].countCount);
        if (!conditions.conditionHoldsSomewhereIn(valuationsIn(steps, step.rule, countsOfTheRule), step.rule)) {
            return;
        }
        std::vector<AllowedValues> countsAfter = counts;
        std::ranges::fill(std::span(countsAfter).subspan(step.firstCount, countsOfTheRule.size()), AllowedValues());
        add(readingsHere, origins, call, step.next, countsAfter, {reading, none});
    }

    // A turn is refused as soon as no value that the variable may still take satisfies the condition. That tells where the
    // word goes wrong; the end of the rule may be far, and is never reached when the turns go on to the end of the word.
    void takeOneTurnMore(const TakeOneTurnMore& step, CallIndex call, const std::vector<AllowedValues>& counts, ReadingIndex reading)
    {
        std::vector<AllowedValues> countsAfter = counts;
        if (!take(step, countsAfter)) {
            return;
        }
        const RuleIndex rule = ruleOf(call);
        countsAfter[step.count].least = std::max(countsAfter[step.count].least, counts[step.turns].least + 1);
        ValuationBox values = valuationsIn(steps, rule, countsAfter);
        if (conditionsAskedAtEachTurn.answerWithinReach(values, rule).value_or(true)) {
            add(readingsHere, origins, call, step.next, counts, {reading, none});
        } else if (everythingIsLookedFor && isWritten(call)) {
            refusedTurns.push_back({call, reading, step.next, counts, std::move(values), none});
        }
    }

    // ─── How the word was read ───────────────────────────────────────────────

    // Goes back from the end of the first call: the ends that its readings waited for are those of the rules that it called,
    // from the last one to the first one.
    Explanation howItWasRead()
    {
        struct RuleToTell {
            EndIndex end = 0;
            std::size_t depth = 0;
        };
        Explanation explanation;
        explanation.isAccepted = true;
        std::vector<RuleToTell> rulesToTell{{calls[0].lastEnd, 0}};
        while (!rulesToTell.empty()) {
            const RuleToTell told = rulesToTell.back();
            rulesToTell.pop_back();
            const EndOfACall& end = ends[told.end];
            const bool isToBeTold = isWritten(end.call);
            if (isToBeTold && explanation.ruleCountOfTheWay++ < limits.mostRules) {
                explanation.way.push_back({whatWasReadIn(end.call, end.position, withANumberForEachVariable(end.values, ruleOf(end.call))), told.depth});
            }
            for (ReadingIndex reading = end.lastReading; reading != none; reading = origins[reading].before) {
                const EndIndex called = origins[reading].endOfTheCall;
                if (called != none && calls[ends[called].call].begin < ends[called].position) {
                    rulesToTell.push_back({called, told.depth + (isToBeTold ? 1 : 0)});
                }
            }
        }
        return explanation;
    }

    // The variables that count joined blocks come last, and nobody wrote them.
    [[nodiscard]] RuleInAWord whatWasReadIn(CallIndex call, std::size_t end, ValuationBox values) const
    {
        values.resize(pattern.rules[ruleOf(call)].variableNames.size());
        return {ruleOf(call), calls[call].begin, end, std::move(values)};
    }

    // The word does not fix the number of turns that take no character, nor how joined blocks share theirs. The least numbers
    // that the condition allows will do, unless they are beyond the solver.
    ValuationBox withANumberForEachVariable(ValuationBox values, RuleIndex rule)
    {
        for (std::size_t variable = 0; variable < values.size(); ++variable) {
            const AllowedValues allowed = values[variable];
            if (allowed.isExact()) {
                continue;
            }
            const auto conditionHoldsWith = [&](AllowedValues tried) {
                values[variable] = tried;
                return conditionsAskedForValues.answerWithinReach(values, rule);
            };
            const Integer number = firstNumberWithAYes(allowed.least, [&](Integer most) { return conditionHoldsWith({allowed.least, most}).value_or(true); });
            if (conditionHoldsWith(AllowedValues::exactly(number)) != true) {
                values[variable] = allowed;
            }
        }
        return values;
    }

    // ─── Why the word stops ──────────────────────────────────────────────────

    Explanation whyItStopsHere()
    {
        everythingIsLookedFor = true;
        followedCount = 0;
        followEveryReading();
        Explanation explanation;
        explanation.stopsAt = position;
        explanation.expected = whatWasExpectedHere();
        explanation.failedConditions = conditionsThatStopTheWord();
        return explanation;
    }

    [[nodiscard]] std::vector<WhatWasExpected> whatWasExpectedHere() const
    {
        std::map<CallIndex, WhatWasExpected, std::greater<>> expected;
        const auto expectedIn = [&](CallIndex call, const ValuationBox& values) -> WhatWasExpected& {
            WhatWasExpected& inTheCall = expected.try_emplace(call, WhatWasExpected{whatWasReadIn(call, position, values), {}}).first->second;
            keepWhatIsTheSame(inTheCall.read.values, values);
            return inTheCall;
        };
        if (hasEndedHere(0)) {
            expectedIn(0, ends[calls[0].lastEnd].values).orTheEndOfTheWord = true;
        }
        for (std::size_t index = 0; index < readingsHere.size(); ++index) {
            const std::vector<CharacterSet> characters = charactersReadFrom(readingsHere[index].place);
            if (characters.empty()) {
                continue;
            }
            for (const RuleBeingRead& rule : writtenRulesAround(readingsHere[index].call, readingsHere.countsOf(index))) {
                addThoseThatAreMissing(expectedIn(rule.call, rule.values).characters, characters);
            }
        }
        return listOf(std::move(expected));
    }

    struct RuleBeingRead {
        CallIndex call = 0;
        ValuationBox values;
    };

    // Where a reading stands, in the terms of the rules that were written: in the rule of its call or, when nobody wrote
    // that one, in those that wait for it.
    [[nodiscard]] std::vector<RuleBeingRead> writtenRulesAround(CallIndex call, std::span<const AllowedValues> counts) const
    {
        std::vector<RuleBeingRead> found;
        std::vector<CallIndex> notWritten;
        const auto lookAt = [&](CallIndex around, std::span<const AllowedValues> itsCounts) {
            if (isWritten(around)) {
                found.push_back({around, valuationsIn(steps, ruleOf(around), itsCounts)});
            } else if (!std::ranges::contains(notWritten, around)) {
                notWritten.push_back(around);
            }
        };
        lookAt(call, counts);
        for (std::size_t next = 0; next < notWritten.size(); ++next) {
            for (const ReadingThatWaits& waiting : calls[notWritten[next]].waiting) {
                lookAt(waiting.call, waiting.counts);
            }
        }
        return found;
    }

    static void addThoseThatAreMissing(std::vector<CharacterSet>& known, const std::vector<CharacterSet>& others)
    {
        for (const CharacterSet& characters : others) {
            if (!std::ranges::contains(known, characters)) {
                known.push_back(characters);
            }
        }
    }

    // One set for each step that reads a character.
    [[nodiscard]] std::vector<CharacterSet> charactersReadFrom(PlaceIndex place) const
    {
        std::vector<CharacterSet> sets;
        for (const Step& step : steps.stepsFrom(place)) {
            const ReadCharacter* readCharacter = std::get_if<ReadCharacter>(&step);
            if (readCharacter != nullptr && !steps.characterTests[readCharacter->test].characterSet().isEmpty()) {
                sets.push_back(steps.characterTests[readCharacter->test].characterSet());
            }
        }
        return sets;
    }

    // What is told of each call, in the order of the map.
    template <typename ThingsOfTheCalls>
    static std::vector<typename ThingsOfTheCalls::mapped_type> listOf(ThingsOfTheCalls things)
    {
        std::vector<typename ThingsOfTheCalls::mapped_type> list;
        for (auto& [call, thing] : things) {
            list.push_back(std::move(thing));
        }
        return list;
    }

    // A variable that has two values in two readings is not known.
    static void keepWhatIsTheSame(ValuationBox& values, const ValuationBox& others)
    {
        for (std::size_t variable = 0; variable < values.size(); ++variable) {
            values[variable] = values[variable] == others[variable] ? values[variable] : AllowedValues();
        }
    }

    // The reading is taken up again as if every condition that failed here held. The ones to tell are those on the way of a
    // reading that then goes on, or that ends the word.
    std::vector<FailedCondition> conditionsThatStopTheWord()
    {
        const auto firstReadingInSpiteOfThem = static_cast<ReadingIndex>(origins.size());
        readOnInSpiteOfTheConditions();
        const std::set<ReadingIndex> readingsOnTheWay = readingsBefore(readingsThatWouldGoOn(), firstReadingInSpiteOfThem);
        FailedConditionsOfTheCalls told;
        for (const RefusedTurn& turn : refusedTurns) {
            if (readingsOnTheWay.contains(turn.readingBeyond)) {
                tell(told, turn.call, {whatWasReadIn(turn.call, position, turn.values), false});
            }
        }
        for (const EndOfACall& failed : failedEnds) {
            const EndOfACall& endOfTheCall = ends[calls[failed.call].lastEnd];
            if (endedInSpiteOfTheConditions.contains(failed.call) && readingsOnTheWay.contains(endOfTheCall.lastReading)) {
                tell(told, failed.call, {whatWasReadIn(failed.call, position, failed.values), true});
            }
        }
        return listOf(std::move(told));
    }

    // Each of the two lists may grow while the readings are followed.
    void readOnInSpiteOfTheConditions()
    {
        std::size_t turn = 0;
        std::size_t end = 0;
        while (turn < refusedTurns.size() || end < failedEnds.size()) {
            if (turn < refusedTurns.size()) {
                const RefusedTurn refused = refusedTurns[turn];
                const std::size_t readingCountBefore = origins.size();
                add(readingsHere, origins, refused.call, refused.next, refused.counts, {refused.reading, none});
                refusedTurns[turn++].readingBeyond = origins.size() > readingCountBefore ? static_cast<ReadingIndex>(readingCountBefore) : none;
            } else if (const EndOfACall failed = failedEnds[end++]; !hasEndedHere(failed.call)) {
                endedInSpiteOfTheConditions.insert(failed.call);
                sendOnTheReadingsThatWaitFor(failed);
            }
            followEveryReading();
        }
    }

    using FailedConditionsOfTheCalls = std::multimap<CallIndex, FailedCondition, std::greater<>>;

    static void tell(FailedConditionsOfTheCalls& told, CallIndex call, FailedCondition failed)
    {
        const auto [first, last] = told.equal_range(call);
        const bool isTold = std::any_of(first, last, [&](const auto& other) { return other.second.read.values == failed.read.values && other.second.isAtTheEndOfTheRule == failed.isAtTheEndOfTheRule; });
        if (!isTold) {
            told.emplace(call, std::move(failed));
        }
    }

    [[nodiscard]] std::vector<Origin> readingsThatWouldGoOn() const
    {
        if (character == endOfTheWord) {
            return hasEndedHere(0) ? std::vector<Origin>{{none, calls[0].lastEnd}} : std::vector<Origin>();
        }
        return originsAfterTheCharacter;
    }

    // The readings that these ones come from, back to those that needed no condition to be left aside. The first reading of
    // a call comes from the ones that wait for the call.
    [[nodiscard]] std::set<ReadingIndex> readingsBefore(std::vector<Origin> toFollowBack, ReadingIndex firstToFollowBack) const
    {
        std::set<ReadingIndex> found;
        const auto follow = [&](ReadingIndex reading) {
            if (reading == none || !found.insert(reading).second || reading < firstToFollowBack) {
                return;
            }
            toFollowBack.push_back(origins[reading]);
            if (origins[reading].before == none) {
                for (const ReadingThatWaits& waiting : calls[readingsHere[reading - firstReadingHere].call].waiting) {
                    toFollowBack.push_back({waiting.reading, none});
                }
            }
        };
        while (!toFollowBack.empty()) {
            const Origin origin = toFollowBack.back();
            toFollowBack.pop_back();
            follow(origin.before);
            if (origin.endOfTheCall != none) {
                follow(ends[origin.endOfTheCall].lastReading);
            }
        }
        return found;
    }

    const KernelPattern& pattern;
    const ReadingSteps& steps;
    LimitsOfAnExplanation limits;
    ConditionAnswers conditions;
    // For questions that may go without an answer: the condition is checked at the end of the rule in any case, and a value
    // that is not found is left out.
    ConditionAnswers conditionsAskedAtEachTurn;
    ConditionAnswers conditionsAskedForValues;

    std::size_t position = 0;
    // The one that stands after the position.
    char32_t character = endOfTheWord;
    Readings readingsHere;
    Readings readingsAfterTheCharacter;
    std::size_t followedCount = 0;

    // Of every reading, from the beginning of the word. Those of the readings here are the last ones.
    std::vector<Origin> origins;
    std::size_t firstReadingHere = 0;
    std::vector<Origin> originsAfterTheCharacter;

    std::vector<OpenCall> calls;
    std::vector<CallAtAPosition> lastCallOf;
    std::vector<EndOfACall> ends;
    // With the readings that wait in them, and the values that they ended with.
    std::size_t bytesOfTheCalls = 0;

    // Where the word stops only.
    bool everythingIsLookedFor = false;
    std::vector<EndOfACall> failedEnds;
    std::vector<RefusedTurn> refusedTurns;
    std::set<CallIndex> endedInSpiteOfTheConditions;
};

// What the reader knows by itself: the answer, and the place where the word stops.
Explanation explanationCutShort(std::u32string_view word, const KernelPattern& pattern, RuleIndex rule)
{
    const ReadingSteps steps = readingStepsOf(pattern, rule);
    WordReader reader(steps);
    Explanation explanation;
    explanation.isCutShort = true;
    while (explanation.stopsAt < word.size() && reader.read(word[explanation.stopsAt])) {
        ++explanation.stopsAt;
    }
    explanation.isAccepted = explanation.stopsAt == word.size() && reader.isAWord();
    return explanation;
}

}

Explanation explanationOf(std::u32string_view word, const KernelPattern& pattern, RuleIndex rule, LimitsOfAnExplanation limits)
{
    const ReadingSteps steps = readingStepsOf(pattern, rule, ReadingPurpose::Explanation);
    try {
        return Explainer(pattern, steps, limits).explain(word);
    } catch (const TooManyReadings&) {
        return explanationCutShort(word, pattern, rule);
    }
}

}
