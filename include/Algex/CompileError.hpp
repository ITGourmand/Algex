#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace Algex {

enum class ErrorSource : unsigned char {
    Pattern,
    Condition,
};

class CompileError {
public:
    CompileError(ErrorSource source, std::size_t position, std::string message);

    [[nodiscard]] ErrorSource source() const { return errorSource; }
    [[nodiscard]] std::size_t position() const { return errorPosition; }
    [[nodiscard]] const std::string& message() const { return errorMessage; }

    [[nodiscard]] std::string describe(std::string_view patternText, std::string_view conditionText) const;

private:
    ErrorSource errorSource;
    std::size_t errorPosition;
    std::string errorMessage;
};

std::string describeAtPosition(std::string_view heading, ErrorSource source, std::size_t position, std::string_view message, std::string_view patternText, std::string_view conditionText);

}
