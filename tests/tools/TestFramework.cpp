#include "tools/TestFramework.hpp"

#include <chrono>
#include <exception>
#include <print>

namespace TestFramework {

namespace {

std::size_t failuresInCurrentTest = 0;

}

std::vector<TestCase>& registeredTests()
{
    static std::vector<TestCase> tests;
    return tests;
}

void reportFailure(std::string_view message, std::source_location location)
{
    ++failuresInCurrentTest;
    std::println("    ✗ {}:{}: {}", location.file_name(), location.line(), message);
}

}

int main(int argumentCount, char** arguments)
{
    const std::string_view filter = argumentCount > 1 ? std::string_view(arguments[1]) : std::string_view();
    std::size_t executed = 0;
    std::size_t failedTests = 0;
    const auto suiteStart = std::chrono::steady_clock::now();
    for (const TestFramework::TestCase& test : TestFramework::registeredTests()) {
        const std::string fullName = std::format("{}.{}", test.suite, test.name);
        if (!filter.empty() && fullName.find(filter) == std::string::npos) {
            continue;
        }
        ++executed;
        TestFramework::failuresInCurrentTest = 0;
        const auto testStart = std::chrono::steady_clock::now();
        try {
            test.body();
        } catch (const std::exception& exception) {
            TestFramework::reportFailure(std::format("exception: {}", exception.what()), std::source_location::current());
        }
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - testStart);
        if (TestFramework::failuresInCurrentTest > 0) {
            ++failedTests;
            std::println("  ✗ {} ({} ms)", fullName, elapsed.count());
        } else {
            std::println("  ✓ {} ({} ms)", fullName, elapsed.count());
        }
    }
    const auto totalElapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - suiteStart);
    std::println("\n{} tests, {} failed ({} ms)", executed, failedTests, totalElapsed.count());
    return failedTests == 0 ? 0 : 1;
}
