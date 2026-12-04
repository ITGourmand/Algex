# C++ API

```cpp
#include "Algex/Algex.hpp"

auto pattern = Algex::Pattern::compile("a{n}b{m}a{p}", "p == n + m");
if (!pattern) {
    std::println("{}", pattern.error().describe("a{n}b{m}a{p}", "p == n + m"));
    return;
}

if (auto match = pattern->matchWhole("aaabbbaaaaaa")) {
    std::println("n = {}", *match->variable("n"));               // 3
}

auto mirrored = Algex::Pattern::compile(R"((?<w>[a-z]+)=(?<n>\d+))", "len(w) == n");
if (auto match = mirrored->matchWhole("abc=3")) {
    std::println("{}", *match->textVariable("w"));              // abc
    for (const Algex::VariableValue& variable : match->variables()) {
        std::println("{}", variable.describe());                 // w = "abc", then n = 3
    }
}

auto blocks = Algex::Pattern::compile("(?:a{c[]}b)*", "sum(c) == 5");
const std::vector<Algex::Integer>* counts = blocks->matchWhole("aabaaab")->integerListVariable("c");   // {2, 3}

for (const Algex::Match& match : pattern->findAll(text)) { /* match.text(), match.group("name"), … */ }

std::println("{}", pattern->explain("aaabbbaaaa").toText());     // readable diagnosis
auto examples = pattern->generateExamples({.count = 10, .maximumLength = 24});
auto counterExamples = pattern->generateCounterExamples({.count = 10});

pattern->matchesWhole(hostileInput, Algex::MatchLimits{.maximumBacktracks = 1'000'000});   // throws MatchBudgetExceeded

auto netstring = Algex::Pattern::compile("(?<n>\\d+):(?<data>.{n}),");
netstring->findFirst("3:été,")->group("data");                   // "été": .{n} counts characters (the Unicode mode)
auto bytes = Algex::Pattern::compile(".{n}", {}, Algex::PatternOptions{.unicode = false});   // counts bytes

Algex::MatchCursor cursor = netstring->findEach(hugeText);      // lazy: one search per call
while (std::optional<Algex::Match> match = cursor.next()) { /* … */ }
```

- `Pattern` is immutable and costs a `shared_ptr` to copy; it can be shared between threads.
- The execution machine is reused per thread: once warm, `matchesWhole` and `containsMatch` allocate nothing (only
  the returned `Match` objects do).
- A `Match` refers to the matched text (`std::string_view`): keep the text alive while you use it. Its variables
  are copies: `VariableValue::value` is a `std::variant<Integer, std::string, std::vector<Integer>,
  std::vector<std::string>>`.
- Compile errors are values (`std::expected<Pattern, CompileError>`) with a position and a message.
