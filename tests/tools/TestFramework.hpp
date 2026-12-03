#pragma once

#include <format>
#include <optional>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

namespace TestFramework {

struct TestCase {
    std::string_view suite;
    std::string_view name;
    void (*body)();
};

std::vector<TestCase>& registeredTests();

struct Registration {
    Registration(std::string_view suite, std::string_view name, void (*body)())
    {
        registeredTests().push_back(TestCase{suite, name, body});
    }
};

void reportFailure(std::string_view message, std::source_location location);

inline void expectTrue(bool condition, std::string_view description, std::source_location location = std::source_location::current())
{
    if (!condition) {
        reportFailure(description, location);
    }
}

template <typename Actual, typename Expected>
void expectEqual(const Actual& actual, const Expected& expected, std::string_view context = {}, std::source_location location = std::source_location::current())
{
    if (!(actual == expected)) {
        reportFailure(std::format("{}{}expected `{}`, got `{}`", context, context.empty() ? "" : ": ", expected, actual), location);
    }
}

template <typename Value>
std::string describeOptional(const std::optional<Value>& value)
{
    return value ? std::format("{}", *value) : std::string("(none)");
}

}

#define ALGEX_TEST(suite, name)                                                                             \
    static void suite##_##name();                                                                           \
    static const TestFramework::Registration suite##_##name##_registration(#suite, #name, &suite##_##name); \
    static void suite##_##name()
