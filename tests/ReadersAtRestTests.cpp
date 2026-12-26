#include "Algex/ReadersAtRest.hpp"
#include "tools/PatternTesting.hpp"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace Algex;
using PatternTesting::compiled;
using PatternTesting::kernelOf;
using PatternTesting::repeated;
using PatternTesting::RepeatableRandom;
using PatternTesting::TestedRules;
using Testing::expectTrue;

namespace {

const TestedRules parentheses{{"S", R"((\(<S>\))*)"}};

constexpr std::size_t fewBytes = 1'000'000;

}

TEST_CASE(readerThatIsGivenBackIsTakenAgain)
{
    const KernelPattern kernel = kernelOf(parentheses);
    const ReadingSteps steps = readingStepsOf(kernel, kernel.startRule);
    ReadersAtRest readers(steps);
    std::unique_ptr<WordReader> first = readers.take();
    std::unique_ptr<WordReader> second = readers.take();
    const WordReader* const addresses[] = {first.get(), second.get()};
    expectTrue(first != nullptr && second != nullptr && first != second, "two readers at a time are not the same one");
    expectTrue(first->accepts("(())") && !second->accepts("(()"), "both read");
    readers.giveBack(std::move(first));
    readers.giveBack(std::move(second));
    first = readers.take();
    second = readers.take();
    expectTrue(first != second && std::ranges::contains(addresses, first.get()) && std::ranges::contains(addresses, second.get()), "the two that were at rest are taken before a new one is made");
}

TEST_CASE(moreReadersThanSeatsMayBeGivenBack)
{
    const KernelPattern kernel = kernelOf(parentheses);
    const ReadingSteps steps = readingStepsOf(kernel, kernel.startRule);
    ReadersAtRest readers(steps);
    std::vector<std::unique_ptr<WordReader>> taken;
    for (int reader = 0; reader < 100; ++reader) {
        taken.push_back(readers.take());
    }
    for (std::unique_ptr<WordReader>& reader : taken) {
        readers.giveBack(std::move(reader));
    }
    expectTrue(readers.take()->accepts("()()"), "the ones that found no seat are gone, and the others read");
}

TEST_CASE(readerThatTookMuchRoomDoesNotStay)
{
    const KernelPattern kernel = kernelOf(parentheses);
    const ReadingSteps steps = readingStepsOf(kernel, kernel.startRule);
    ReadersAtRest readers(steps);
    std::unique_ptr<WordReader> reader = readers.take();
    expectTrue(reader->accepts("(())") && reader->byteCapacity() < fewBytes, "a short word takes little room");
    constexpr std::size_t manyParentheses = 100'000;
    expectTrue(reader->accepts(std::string(manyParentheses, '(') + std::string(manyParentheses, ')')) && reader->byteCapacity() > fewBytes, "a hundred thousand calls that are open at once take much");
    readers.giveBack(std::move(reader));
    expectTrue(readers.take()->byteCapacity() < fewBytes, "the next reader is a new one");
}

TEST_CASE(readerThatLearnedManySetsOfPlacesDoesNotStay)
{
    const KernelPattern kernel = kernelOf("[ab]*a[ab]{20}");
    const ReadingSteps steps = readingStepsOf(kernel, kernel.startRule);
    WordReader reader(steps);
    expectTrue(reader.accepts(repeated("ab", 5'000) + "a") && reader.byteCapacity() < fewBytes, "the same letters again and again lead to the same places");
    RepeatableRandom random(26122026);
    std::string word;
    while (word.size() < 10'000) {
        word.push_back(random.oneTimeIn(2) ? 'a' : 'b');
    }
    static_cast<void>(reader.accepts(word));
    expectTrue(reader.byteCapacity() > fewBytes, "letters at random lead to other places each time");
}

TEST_CASE(threadsMayAskOnePatternAtOnce)
{
    const Pattern pattern = compiled({{"Text", "(<S>|<Even>;|<Same>!)*"}, {"S", R"(\(<S>*\))"}, {"Even", "[a-z]{n}", "n % 2 == 0"}, {"Same", "x{n}y{n}"}});
    const std::vector<std::string> words{"(()())", "(()", "ab;abcd;", "ab;abc;", "xxyy!()", "xxy!", "", "((((((()))))))ab;xy!"};
    const std::vector<bool> expected{true, false, true, false, true, false, true, true};
    std::atomic<int> wrongAnswers = 0;
    std::vector<std::thread> threads;
    for (std::size_t first = 0; first < 6; ++first) {
        threads.emplace_back([&, first] {
            for (std::size_t question = 0; question < 3000; ++question) {
                const std::size_t word = (first + question) % words.size();
                wrongAnswers += pattern.accepts(words[word]) != expected[word] ? 1 : 0;
            }
        });
    }
    std::ranges::for_each(threads, &std::thread::join);
    expectTrue(wrongAnswers == 0, "every thread gets the right answers");
}
