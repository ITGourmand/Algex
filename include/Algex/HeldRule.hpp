#pragma once

#include <memory>
#include <string>

namespace Algex {

struct SharedRule;

// How an object of the program holds a rule. When the object is gone, the rule lives on as long as a Rules that the
// program still reaches was given it.
//
// - A copy is another rule, which says the same.
// - An object that is moved, as a vector moves its elements when it grows, takes the rule itself along.
// - An assignment changes the rule that is held, as a setter does: the Rules that were given it see the change. One
//   assignment moves the rule itself instead, that of a rule that a Rules was given and that is moved, so that a vector
//   that erases an element keeps the others what they were.
class HeldRule {
public:
    HeldRule(std::string name, std::string expression, std::string condition);
    HeldRule(const HeldRule& other);
    HeldRule(HeldRule&& other) noexcept = default;
    HeldRule& operator=(const HeldRule& other);
    HeldRule& operator=(HeldRule&& other);
    ~HeldRule() = default;

    // Throws std::logic_error when the rule was moved to another object and none was assigned to this one since.
    [[nodiscard]] SharedRule& operator*() const;
    [[nodiscard]] SharedRule* operator->() const { return &**this; }

private:
    struct LetGo {
        void operator()(SharedRule* heldRule) const noexcept;
    };

    void takeTheContentOf(const SharedRule& other);

    std::unique_ptr<SharedRule, LetGo> rule;
};

}
