#pragma once

#include <exception>
#include <format>
#include <print>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

namespace Testing {

struct RegisteredTest {
    std::string_view name;
    void (*run)();
};

struct FailedExpectation {
    std::string description;
    std::source_location location;
};

inline std::vector<RegisteredTest>& registeredTests()
{
    static std::vector<RegisteredTest> tests;
    return tests;
}

struct TestRegistration {
    TestRegistration(std::string_view name, void (*run)()) { registeredTests().push_back({name, run}); }
};

inline void expectTrue(bool condition, std::string_view description, std::source_location location = std::source_location::current())
{
    if (!condition) {
        throw FailedExpectation{std::string(description), location};
    }
}

template <class Actual, class Expected>
void expectEqual(const Actual& actual, const Expected& expected, std::source_location location = std::source_location::current())
{
    if (actual == expected) {
        return;
    }
    if constexpr (std::formattable<Actual, char> && std::formattable<Expected, char>) {
        throw FailedExpectation{std::format("expected {} but got {}", expected, actual), location};
    } else {
        throw FailedExpectation{"the values differ", location};
    }
}

inline int runRegisteredTests(std::string_view nameFilter)
{
    int runCount = 0;
    int failureCount = 0;
    for (const RegisteredTest& test : registeredTests()) {
        if (!test.name.contains(nameFilter)) {
            continue;
        }
        ++runCount;
        try {
            test.run();
            std::println("✓ {}", test.name);
        } catch (const FailedExpectation& failure) {
            ++failureCount;
            std::println("✗ {} ({}:{}): {}", test.name, failure.location.file_name(), failure.location.line(), failure.description);
        } catch (const std::exception& error) {
            ++failureCount;
            std::println("✗ {}: unexpected exception: {}", test.name, error.what());
        } catch (...) {
            ++failureCount;
            std::println("✗ {}: unexpected exception, which is not a std::exception", test.name);
        }
    }
    if (runCount == 0) {
        std::println("no test has a name that holds \"{}\"", nameFilter);
        return 1;
    }
    std::println("{} passed, {} failed", runCount - failureCount, failureCount);
    return failureCount == 0 ? 0 : 1;
}

}

#define TEST_CASE(testName)                                                                  \
    static void testName();                                                                  \
    static const ::Testing::TestRegistration testName##Registration{#testName, &testName}; \
    static void testName()
