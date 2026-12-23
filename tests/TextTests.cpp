#include "Algex/Algex.hpp"
#include "Algex/CharacterOrder.hpp"
#include "Algex/InvisibleCharacter.hpp"
#include "tools/PatternTesting.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <initializer_list>
#include <memory>
#include <source_location>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Algex;
using PatternTesting::prefixOf;
using Testing::expectEqual;
using Testing::expectTrue;
using namespace std::string_view_literals;

// ─── UTF-8 ───────────────────────────────────────────────────────────────────

TEST_CASE(utf8RoundTripKeepsEveryLength)
{
    const std::u32string characters = U"a\u00E9\u20AC\U0001F600";
    const std::string encoded = encodeUtf8(characters);
    expectEqual(encoded.size(), std::size_t{1 + 2 + 3 + 4});
    expectTrue(decodeUtf8(encoded) == characters, "decoding gives the characters back");
}

TEST_CASE(utf8DecodingOfTheEmptyTextIsTheEmptyWord)
{
    expectTrue(decodeUtf8("") == std::u32string{}, "the empty text is the empty word");
}

TEST_CASE(utf8DecodingRefusesIllFormedBytes)
{
    expectTrue(!decodeUtf8("\x80"sv), "a lone continuation byte");
    expectTrue(!decodeUtf8("\xC3"sv), "a truncated two-byte character");
    expectTrue(!decodeUtf8("\xE2\x82"sv), "a truncated three-byte character");
    expectTrue(!decodeUtf8("\xC0\xAF"sv), "an overlong encoding of /");
    expectTrue(!decodeUtf8("\xE0\x80\xAF"sv), "an overlong three-byte encoding");
    expectTrue(!decodeUtf8("\xED\xA0\x80"sv), "the surrogate U+D800");
    expectTrue(!decodeUtf8("\xF4\x90\x80\x80"sv), "a number above U+10FFFF");
    expectTrue(!decodeUtf8("\xFF"sv), "a byte that never occurs in UTF-8");
    expectTrue(!decodeUtf8("a\xC3(b"sv), "a lead byte followed by an ASCII character");
}

TEST_CASE(utf8DecodingAcceptsTheLimitsOfEachLength)
{
    expectTrue(decodeUtf8("\x7F"sv) == std::u32string{U'\u007F'}, "U+007F");
    expectTrue(decodeUtf8("\xC2\x80"sv) == std::u32string{U'\u0080'}, "U+0080");
    expectTrue(decodeUtf8("\xDF\xBF"sv) == std::u32string{U'\u07FF'}, "U+07FF");
    expectTrue(decodeUtf8("\xE0\xA0\x80"sv) == std::u32string{U'\u0800'}, "U+0800");
    expectTrue(decodeUtf8("\xED\x9F\xBF"sv) == std::u32string{U'\uD7FF'}, "U+D7FF");
    expectTrue(decodeUtf8("\xEE\x80\x80"sv) == std::u32string{U'\uE000'}, "U+E000");
    expectTrue(decodeUtf8("\xF0\x90\x80\x80"sv) == std::u32string{U'\U00010000'}, "U+10000");
    expectTrue(decodeUtf8("\xF4\x8F\xBF\xBF"sv) == std::u32string{U'\U0010FFFF'}, "U+10FFFF");
}

TEST_CASE(utf8DecodingOfOneCharacterStopsAtTheEndOfTheText)
{
    const std::string_view text = "a\u00E9\xF0\x9F\x98";
    expectTrue(decodeUtf8CharacterAt(text, 0)->byteCount == 1 && decodeUtf8CharacterAt(text, 1)->character == U'\u00E9', "the characters that are whole");
    expectTrue(!decodeUtf8CharacterAt(text, 2) && !decodeUtf8CharacterAt(text, 3) && !decodeUtf8CharacterAt(text, 4), "a character cut short, read from its first byte or from a later one");
    expectTrue(!decodeUtf8CharacterAt(text, text.size()) && !decodeUtf8CharacterAt(text, text.size() + 1000) && !decodeUtf8CharacterAt("", 0), "nothing at the end and beyond");
}

// ─── Characters that cannot be seen ──────────────────────────────────────────

TEST_CASE(charactersThatAreNotShownAsThemselvesAreWrittenAsAnExpressionWritesThem)
{
    std::string text;
    for (const char32_t control : {U'\n', U'\r', U'\t', U'\0', char32_t{0x1B}, char32_t{0x7F}, char32_t{0x9F}}) {
        expectTrue(isControlCharacter(control) && !isInvisibleCharacter(control) && !isShownAsItself(control) && appendEscapeUnlessShownAsItself(text, control), "a control character");
    }
    for (const char32_t invisible : {char32_t{0xA0}, char32_t{0x200B}, char32_t{0xFEFF}}) {
        expectTrue(!isControlCharacter(invisible) && isInvisibleCharacter(invisible) && !isShownAsItself(invisible) && appendEscapeUnlessShownAsItself(text, invisible), "an invisible character");
    }
    const std::string_view escapes = "\\n\\r\\t\\u{0}\\u{1B}\\u{7F}\\u{9F}\\u{A0}\\u{200B}\\u{FEFF}";
    expectEqual(text, escapes);
    for (const char32_t shown : {U' ', U'~', char32_t{0xA1}, char32_t{0xFFFD}, char32_t{0x10FFFF}}) {
        expectTrue(isShownAsItself(shown) && !appendEscapeUnlessShownAsItself(text, shown), "another character");
    }
    expectEqual(text, escapes);
}

TEST_CASE(invisibleCharactersAreKnownByTheirNames)
{
    for (const auto& [character, description] : std::initializer_list<std::pair<char32_t, std::string_view>>{{0xA0, "a no-break space (U+00A0)"}, {0xAD, "a soft hyphen (U+00AD)"},
             {0x2000, "a space of another width (U+2000)"}, {0x200A, "a space of another width (U+200A)"}, {0x200B, "a zero-width space (U+200B)"},
             {0x200E, "a mark of text direction (U+200E)"}, {0x2028, "a line separator (U+2028)"}, {0x202E, "a mark of text direction (U+202E)"},
             {0x202F, "a narrow no-break space (U+202F)"}, {0x2060, "a word joiner (U+2060)"}, {0x3000, "an ideographic space (U+3000)"}, {0xFEFF, "a byte order mark (U+FEFF)"}}) {
        expectTrue(isInvisibleCharacter(character), description);
        expectEqual(describeInvisibleCharacter(character), description);
    }
    for (const char32_t visible : {U'\0', U' ', U'a', char32_t{0x9F}, char32_t{0xA1}, char32_t{0xAC}, char32_t{0xAE}, char32_t{0x1FFF}, char32_t{0x2010}, char32_t{0x2030}, char32_t{0x3001},
             char32_t{0xFEFE}, char32_t{0xFF00}, char32_t{0x10FFFF}}) {
        expectTrue(!isInvisibleCharacter(visible), "a character beside the invisible ones");
    }
    for (const char32_t partOfAnother : {char32_t{0x200C}, char32_t{0x200D}, char32_t{0xFE0F}, char32_t{0xE0100}}) {
        expectTrue(!isInvisibleCharacter(partOfAnother) && isShownAsItself(partOfAnother), "the joiners and the variation selectors belong to the character they change");
    }
}

// ─── Character sets ──────────────────────────────────────────────────────────

namespace {

CharacterSet setOfRanges(std::initializer_list<CharacterRange> ranges)
{
    return CharacterSet::ofRanges({ranges.begin(), ranges.size()});
}

}

TEST_CASE(characterSetMergesRangesThatOverlapOrTouch)
{
    const CharacterSet set = setOfRanges({{U'a', U'c'}, {U'd', U'f'}, {U'x', U'z'}, {U'b', U'e'}});
    expectTrue(set.ranges().size() == 2 && set.ranges()[0] == CharacterRange{U'a', U'f'} && set.ranges()[1] == CharacterRange{U'x', U'z'}, "a-f and x-z");
    expectTrue(setOfRanges({{U'a', U'c'}, {U'd', U'f'}, {U'x', U'z'}, {U'b', U'e'}, {U'g', U'w'}}) == CharacterSet::ofRange(U'a', U'z'), "one range once the gap is filled");
    expectTrue(setOfRanges({{U'a', U'z'}, {U'c', U'd'}, {U'a', U'a'}, {U'z', U'z'}}) == CharacterSet::ofRange(U'a', U'z'), "ranges inside another one add nothing");
}

TEST_CASE(characterSetDoesNotDependOnTheOrderOfItsRanges)
{
    std::vector<CharacterRange> ascending;
    for (char32_t character = U'a'; character <= U'z'; character += 2) {
        ascending.push_back({character, character});
    }
    const std::vector<CharacterRange> descending(ascending.rbegin(), ascending.rend());
    expectTrue(CharacterSet::ofRanges(ascending) == CharacterSet::ofRanges(descending), "the same set in both orders");
    expectEqual(CharacterSet::ofRanges(ascending).ranges().size(), std::size_t{13});
}

TEST_CASE(characterSetOfAnyRangesHoldsTheirCharactersAndNoOther)
{
    PatternTesting::RepeatableRandom random(20261221);
    for (int trial = 0; trial < 300; ++trial) {
        std::vector<CharacterRange> ranges;
        for (int count = random.between(0, 12); count > 0; --count) {
            const char32_t first = random.oneTimeIn(6) ? 0xD7F0 + random.below(0x820) : random.below(60);
            const char32_t last = random.oneTimeIn(8) ? first - std::min<char32_t>(first, random.below(4)) : first + random.below(random.oneTimeIn(5) ? 0x900 : 6);
            ranges.push_back({first, last});
        }
        const CharacterSet set = CharacterSet::ofRanges(ranges);
        const auto isInSomeRange = [&](char32_t character) {
            return isUnicodeScalarValue(character) && std::ranges::any_of(ranges, [&](const CharacterRange& range) { return range.first <= character && character <= range.last; });
        };
        for (char32_t character = 0; character < 70; ++character) {
            expectTrue(set.contains(character) == isInSomeRange(character), "a character belongs to the set exactly when one of the ranges holds it");
        }
        for (char32_t character = 0xD7E0; character < 0xE920; character += 1 + random.below(3)) {
            expectTrue(set.contains(character) == isInSomeRange(character), "the same around the surrogates, which belong to no set");
        }
        for (std::size_t index = 0; index + 1 < set.ranges().size(); ++index) {
            expectTrue(set.ranges()[index].last + 1 < set.ranges()[index + 1].first, "the ranges of a set are sorted and do not touch");
        }
        std::ranges::reverse(ranges);
        expectTrue(CharacterSet::ofRanges(ranges) == set, "the same set whatever the order of the ranges");
    }
}

TEST_CASE(characterSetTakesNothingFromARangeWithoutCharacter)
{
    expectTrue(CharacterSet::ofRange(U'z', U'a').isEmpty() && CharacterSet::ofRange(0xD800, 0xDFFF).isEmpty() && CharacterSet::ofRange(0x110000, 0xFFFFFFFF).isEmpty(),
        "a range written backwards, one of surrogates, and one beyond the last character");
    expectTrue(CharacterSet::ofCharacter(0xD800).isEmpty() && CharacterSet::ofCharacter(0xFFFFFFFF).isEmpty() && CharacterSet::ofRanges({}).isEmpty(), "what is not a character is in no set");
    expectTrue(CharacterSet::ofRange(0x10FFF0, 0xFFFFFFFF) == CharacterSet::ofRange(0x10FFF0, 0x10FFFF) && CharacterSet::ofRange(0, 0xFFFFFFFF) == CharacterSet::everyCharacter(),
        "a range that goes beyond the last character stops there");
    expectTrue(setOfRanges({{U'a', U'c'}, {U'z', U'y'}, {0xD900, 0xDA00}}) == CharacterSet::ofRange(U'a', U'c'), "beside other ranges, it adds nothing");
}

TEST_CASE(characterSetContainsExactlyItsRanges)
{
    const CharacterSet set = setOfRanges({{U'0', U'9'}, {U'_', U'_'}});
    expectTrue(set.contains(U'0') && set.contains(U'5') && set.contains(U'9') && set.contains(U'_'), "the members");
    expectTrue(!set.contains(U'/') && !set.contains(U':') && !set.contains(U'a') && !set.contains(U'\0'), "the others");
    expectTrue(!CharacterSet::none().contains(U'a') && CharacterSet::none().isEmpty(), "the empty set");
}

TEST_CASE(characterSetOfEveryCharacterLeavesTheSurrogatesOut)
{
    const CharacterSet everything = CharacterSet::everyCharacter();
    expectTrue(everything.contains(0) && everything.contains(0xD7FF) && everything.contains(0xE000) && everything.contains(0x10FFFF), "the scalar values");
    expectTrue(!everything.contains(0xD800) && !everything.contains(0xDFFF) && !everything.contains(0x110000), "the surrogates and beyond");
    expectTrue(CharacterSet::ofRange(0xD000, 0xE100) == setOfRanges({{0xD000, 0xD7FF}, {0xE000, 0xE100}}), "a range across the surrogates loses them");
    expectTrue(CharacterSet::ofRange(0xD800, 0xDFFF).isEmpty(), "a range of surrogates is empty");
}

TEST_CASE(characterSetComplementIsTakenInsideTheAlphabet)
{
    expectTrue(CharacterSet::none().complement() == CharacterSet::everyCharacter(), "the complement of nothing");
    expectTrue(CharacterSet::everyCharacter().complement().isEmpty(), "the complement of everything");
    const CharacterSet letters = CharacterSet::ofRange(U'a', U'z');
    const CharacterSet others = letters.complement();
    expectTrue(!others.contains(U'a') && !others.contains(U'z') && others.contains(U'`') && others.contains(U'{') && others.contains(0) && others.contains(0x10FFFF),
        "everything but the letters");
    expectTrue(!others.contains(0xD800), "still no surrogate");
    expectTrue(others.complement() == letters, "complementing twice gives the set back");
    expectTrue(CharacterSet::ofRange(0, 0xD7FF).complement() == CharacterSet::ofRange(0xE000, 0x10FFFF), "one half of the alphabet and the other");
}

TEST_CASE(characterSetIsDescribedAsAnExpressionWritesIt)
{
    expectEqual(CharacterSet::ofCharacter(U'a').describe(), "a");
    expectEqual(CharacterSet::ofCharacter(U' ').describe(), " ");
    expectEqual(CharacterSet::ofCharacter(U'\'').describe(), "'");
    expectEqual(CharacterSet::ofCharacter(U'\n').describe(), "\\n");
    expectEqual(CharacterSet::ofCharacter(U'\u0001').describe(), "\\u{1}");
    expectEqual(CharacterSet::ofCharacter(U'\u00E9').describe(), "\u00E9");
    expectEqual(CharacterSet::ofRange(0x9F, 0xA1).describe(), "[\\u{9F}-\u00A1]");
    expectEqual(CharacterSet::ofCharacter(0xA0).describe(), "\\u{A0}");
    for (const char32_t characterWithAMeaning : std::u32string_view(U"\\.[](){}<>|*+?^$")) {
        expectEqual(CharacterSet::ofCharacter(characterWithAMeaning).describe(), "\\" + encodeUtf8(std::u32string(1, characterWithAMeaning)));
    }
    expectEqual(CharacterSet::ofRange(U'a', U'z').describe(), "[a-z]");
    expectEqual(CharacterSet::ofRange(U'a', U'b').describe(), "[ab]");
    expectEqual(CharacterSet::ofRange(U'a', U'z').complement().describe(), "[^a-z]");
    expectEqual(CharacterSet::everyCharacter().describe(), ".");
    expectEqual(CharacterSet::ofRange(U'0', U'9').describe(), "\\d");
    expectEqual(CharacterSet::ofRange(U'0', U'8').describe(), "[0-8]");
    expectEqual(CharacterSet::ofRange(U'0', U'9').complement().describe(), "\\D");
    expectEqual(CharacterSet::asciiWordCharacters().describe() + CharacterSet::asciiWordCharacters().complement().describe(), "\\w\\W");
    expectEqual(CharacterSet::asciiSpaces().describe() + CharacterSet::asciiSpaces().complement().describe(), "\\s\\S");
    expectEqual(CharacterSet::none().describe(), "[]");
    expectEqual(setOfRanges({{U']', U']'}, {U'-', U'-'}, {U'^', U'^'}, {U'.', U'.'}}).describe(), "[\\-.\\]\\^]");
}

// ─── The order of the characters in examples ─────────────────────────────────

TEST_CASE(characterOrderHoldsEveryCharacterOnce)
{
    constexpr char32_t characterCount = 0x110000 - 0x800;
    std::vector<bool> isFound(0x110000, false);
    for (char32_t place = 0; place < characterCount; ++place) {
        const char32_t character = characterAtPlace(place);
        expectTrue(isUnicodeScalarValue(character) && !isFound[character], std::format("place {} holds a character that no other place holds", static_cast<std::uint32_t>(place)));
        isFound[character] = true;
    }
    bool thereIsNoPlaceMore = false;
    try {
        static_cast<void>(characterAtPlace(characterCount));
    } catch (const std::out_of_range&) {
        thereIsNoPlaceMore = true;
    }
    expectTrue(thereIsNoPlaceMore, "the alphabet ends there");
    const std::u32string everyPlace = firstPlacesOf(CharacterSet::everyCharacter(), characterCount + 1);
    expectTrue(everyPlace.size() == characterCount && std::ranges::is_sorted(everyPlace, std::ranges::less_equal()) && everyPlace.back() == characterCount - 1, "each place once, in order");
}

TEST_CASE(characterOrderBeginsWithTheCharactersThatAreEasyToRead)
{
    const auto firstCharactersOf = [](const CharacterSet& characters, std::size_t most) {
        std::u32string first;
        for (const char32_t place : firstPlacesOf(characters, most)) {
            first.push_back(characterAtPlace(place));
        }
        return first;
    };
    expectEqual(encodeUtf8(firstCharactersOf(CharacterSet::everyCharacter(), visibleAsciiCharacterCount)),
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~ ");
    expectTrue(firstCharactersOf(setOfRanges({{0, 0x20}, {U'y', 0xA2}, {0xFFFF, 0xFFFF}}), 40) == std::u32string(U"yz{|}~ \u00A1\u00A2\uFFFF") + std::u32string({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29}),
        "what cannot be seen comes last");
    expectTrue(firstCharactersOf(CharacterSet::none(), 5).empty() && firstCharactersOf(CharacterSet::everyCharacter(), 0).empty(), "nothing in, or nothing asked");
}

// ─── Diagnostics ─────────────────────────────────────────────────────────────

namespace {

Diagnostics diagnosticsAbout(std::vector<RuleSource> rules, Severity severity, std::vector<Diagnostic> entries, PlaceInAProgram placeOfTheCall)
{
    return Diagnostics(severity, std::move(entries), std::make_shared<const std::vector<RuleSource>>(std::move(rules)), std::move(placeOfTheCall));
}

}

TEST_CASE(lineAndColumnCountCharactersNotBytes)
{
    const std::string_view text = "\u00E9\u00E9a<B>\nb{n}\n";
    expectTrue(lineAndColumnOf(text, 0) == LineAndColumn{1, 1}, "the first character");
    expectTrue(lineAndColumnOf(text, text.find('<')) == LineAndColumn{1, 4}, "after two two-byte characters and a letter");
    expectTrue(lineAndColumnOf(text, text.find('\n')) == LineAndColumn{1, 7}, "a line break belongs to the line that it ends");
    expectTrue(lineAndColumnOf(text, text.find("b{")) == LineAndColumn{2, 1}, "the start of the second line");
    expectTrue(lineAndColumnOf(text, text.size()) == LineAndColumn{3, 1}, "the end of the text");
    expectTrue(lineAndColumnOf(text, text.size() + 100) == LineAndColumn{3, 1}, "an offset beyond the end");
}

TEST_CASE(diagnosticIsWrittenLikeACompilerMessageWithItsLineUnderlined)
{
    const std::source_location here = std::source_location::current();
    const Diagnostics refusals = diagnosticsAbout({{"S", "a<T>", ""}, {"T2", "b", ""}}, Severity::Refusal, {{{1, 4, 0, RulePart::Expression}, "rule T is not defined"}}, here);
    expectEqual(refusals.describe(), prefixOf(here, "error") + "expression of rule S, column 2: rule T is not defined\n    a<T>\n     ^^^\n");
    expectEqual(std::format("{}", refusals), refusals.describe());
    expectTrue(!refusals.empty() && refusals.size() == 1 && refusals[0].message == "rule T is not defined", "the messages can be read one by one");
}

// As a binding gives it, which may know the line and no column, or nothing.
TEST_CASE(diagnosticLeavesOutWhatIsNotKnownOfThePlaceInTheProgram)
{
    const auto describedAt = [](std::string file, std::uint32_t line, std::uint32_t column) {
        PlaceInAProgram place;
        place.file = std::move(file);
        place.line = line;
        place.column = column;
        return diagnosticsAbout({{"S", "a", ""}}, Severity::Warning, {{{0, 1, 0, RulePart::Name}, "about the rule"}}, std::move(place)).describe();
    };
    expectEqual(describedAt("report.py", 12, 5), "report.py:12:5: warning: about the rule\n");
    expectEqual(describedAt("report.py", 12, 0), "report.py:12: warning: about the rule\n");
    expectEqual(describedAt("report.py", 0, 0), "report.py: warning: about the rule\n");
    expectEqual(describedAt("", 12, 5), "warning: about the rule\n");
}

TEST_CASE(diagnosticGivesTheTextThatItIsAbout)
{
    const Diagnostics warnings = diagnosticsAbout({{"A", "a", ""}, {"Line", "a{n}", "n > 1"}}, Severity::Warning,
        {{{0, 1, 1, RulePart::Name}, "in the name"}, {{1, 4, 1, RulePart::Expression}, "in the expression"}, {{4, 5, 1, RulePart::Condition}, "in the condition"}}, std::source_location::current());
    expectEqual(warnings.textOf(warnings[0]), "Line");
    expectEqual(warnings.textOf(warnings[1]).substr(1, 3), "{n}");
    expectEqual(warnings.textOf(warnings[2]).substr(4, 1), "1");
}

TEST_CASE(diagnosticSaysWhichTextOfWhichRuleItIsAbout)
{
    const std::source_location here = std::source_location::current();
    const Diagnostics warnings = diagnosticsAbout({{"", "a{n}", "n > q"}, {"Line", "a\nb{n}c", ""}, {"Word", "x", "", {}, "Line.Key.Word"}}, Severity::Warning,
        {{{4, 5, 0, RulePart::Condition}, "in a condition"}, {{2, 6, 1, RulePart::Expression}, "on the second line"}, {{0, 4, 1, RulePart::Name}, "about the rule"}}, here);
    expectEqual(warnings.placeOf(warnings[0]), "condition, column 5");
    expectEqual(warnings.placeOf(warnings[1]), "expression of rule Line, line 2, column 1");
    expectEqual(warnings.placeOf(warnings[2]), "");
    expectEqual(warnings.placeOf({{0, 1, 2, RulePart::Expression}, "in a rule that shares its name"}), "expression of rule Line.Key.Word, column 1");
    expectEqual(warnings.describe(),
        prefixOf(here, "warning") + "condition, column 5: in a condition\n    n > q\n        ^\n" + prefixOf(here, "warning")
            + "expression of rule Line, line 2, column 1: on the second line\n    b{n}c\n    ^^^^\n" + prefixOf(here, "warning") + "about the rule\n");
}

TEST_CASE(diagnosticUnderlineStopsAtTheEndOfTheLine)
{
    const std::source_location here = std::source_location::current();
    const Diagnostics refusals = diagnosticsAbout({{"A", "(ab\ncd", ""}}, Severity::Refusal,
        {{{0, 6, 0, RulePart::Expression}, "across two lines"}, {{6, 6, 0, RulePart::Expression}, "at the end"}}, here);
    expectEqual(refusals.describe(),
        prefixOf(here, "error") + "expression of rule A, line 1, column 1: across two lines\n    (ab\n    ^^^\n" + prefixOf(here, "error")
            + "expression of rule A, line 2, column 3: at the end\n    cd\n      ^\n");
}

TEST_CASE(diagnosticUnderlineFollowsMultibyteCharacters)
{
    const std::source_location here = std::source_location::current();
    const std::string expression = "\u00E9t\u00E9<X>";
    const std::size_t call = expression.find('<');
    const Diagnostics refusals = diagnosticsAbout({{"A", expression, ""}}, Severity::Refusal, {{{call, call + 3, 0, RulePart::Expression}, "rule X is not defined"}}, here);
    expectEqual(refusals.describe(), prefixOf(here, "error") + "expression of rule A, column 4: rule X is not defined\n    \u00E9t\u00E9<X>\n       ^^^\n");
}

TEST_CASE(diagnosticCutsALongLineAroundItsPlace)
{
    const std::source_location here = std::source_location::current();
    const std::string before(200, 'a');
    const std::string after(200, 'b');
    const std::string expression = before + "<Missing>" + after + "\nsecond line";
    const std::size_t call = before.size();
    const Diagnostics refusals = diagnosticsAbout({{"A", expression, ""}, {"B", "<Missing>" + after, ""}, {"C", before + "<Missing>", ""}, {"D", std::string(120, 'd'), ""},
                                                      {"E", std::string(121, 'e'), ""}},
        Severity::Refusal,
        {{{call, call + 9, 0, RulePart::Expression}, "in the middle"},
            {{0, 9, 1, RulePart::Expression}, "at the start"},
            {{call, call + 9, 2, RulePart::Expression}, "at the end"},
            {{call + 9, expression.size(), 0, RulePart::Expression}, "longer than what is shown"},
            {{119, 120, 3, RulePart::Expression}, "a line of 120 characters"},
            {{120, 121, 4, RulePart::Expression}, "a line of 121 characters"}},
        here);
    const std::string cut = "\u2026";
    expectEqual(refusals.describe(),
        prefixOf(here, "error") + "expression of rule A, line 1, column 201: in the middle\n    " + cut + std::string(40, 'a') + "<Missing>" + std::string(71, 'b') + cut + "\n"
            + std::string(4 + 1 + 40, ' ') + "^^^^^^^^^\n"
            + prefixOf(here, "error") + "expression of rule B, column 1: at the start\n    <Missing>" + std::string(111, 'b') + cut + "\n    ^^^^^^^^^\n"
            + prefixOf(here, "error") + "expression of rule C, column 201: at the end\n    " + cut + std::string(40, 'a') + "<Missing>\n" + std::string(4 + 1 + 40, ' ') + "^^^^^^^^^\n"
            + prefixOf(here, "error") + "expression of rule A, line 1, column 210: longer than what is shown\n    " + cut + std::string(31, 'a') + "<Missing>" + std::string(80, 'b') + cut + "\n"
            + std::string(4 + 1 + 40, ' ') + std::string(80, '^') + "\n"
            + prefixOf(here, "error") + "expression of rule D, column 120: a line of 120 characters\n    " + std::string(120, 'd') + "\n" + std::string(4 + 119, ' ') + "^\n"
            + prefixOf(here, "error") + "expression of rule E, column 121: a line of 121 characters\n    " + cut + std::string(41, 'e') + "\n" + std::string(4 + 1 + 40, ' ') + "^\n");
}

TEST_CASE(diagnosticShowsBytesThatAreNotUtf8AsTheReplacementCharacter)
{
    const std::source_location here = std::source_location::current();
    const Diagnostics refusals = diagnosticsAbout({{"A", "ab\xFF\x80" "c\xC3", ""}}, Severity::Refusal, {{{2, 3, 0, RulePart::Expression}, "the text is not valid UTF-8 here"}}, here);
    expectEqual(refusals.describe(), prefixOf(here, "error") + "expression of rule A, column 3: the text is not valid UTF-8 here\n    ab\uFFFD\uFFFD" "c\uFFFD\n      ^\n");
}

TEST_CASE(diagnosticAboutARuleThatWasNotCompiledIsNotDescribed)
{
    const Diagnostics refusals = diagnosticsAbout({{"A", "a", ""}}, Severity::Refusal, {{{0, 1, 5, RulePart::Expression}, "about a sixth rule"}}, std::source_location::current());
    bool isRefused = false;
    try {
        (void)refusals.describe();
    } catch (const std::out_of_range&) {
        isRefused = true;
    }
    expectTrue(isRefused, "a place in a rule that does not exist is an error of the caller, not something to read beside the rules");
}

TEST_CASE(messageQuotesAnyTextSoThatItCanBePrinted)
{
    expectEqual(quotedInAMessage("plain \u00E9\U0001F600"), "plain \u00E9\U0001F600");
    expectEqual(quotedInAMessage("a\nb\tc\rd"), "a\\nb\\tc\\rd");
    expectEqual(quotedInAMessage("\x1B[31m\x7F\xC2\x9B"sv), "\\u{1B}[31m\\u{7F}\\u{9B}");
    expectEqual(quotedInAMessage("a\0b"sv), "a\\u{0}b");
    expectEqual(quotedInAMessage("a\u00A0b\uFEFF"), "a\\u{A0}b\\u{FEFF}");
    expectEqual(quotedInAMessage("a\xFF\x80\xC3"sv), "a\uFFFD\uFFFD\uFFFD");
    expectEqual(quotedInAMessage("\xED\xA0\x80"sv), "\uFFFD\uFFFD\uFFFD");
    expectEqual(quotedInAMessage(""), "");
    expectEqual(quotedInAMessage("abcdef", 3), "abc\u2026");
    expectEqual(quotedInAMessage("abc", 3), "abc");
    expectEqual(quotedInAMessage("\u00E9\u00E9\u00E9\u00E9", 2), "\u00E9\u00E9\u2026");
    expectEqual(quotedInAMessage(std::string(1000, 'x')).size(), std::size_t{60 + 3});
}

TEST_CASE(diagnosticShowsWhatCannotBeSeenAsSpaces)
{
    const std::source_location here = std::source_location::current();
    const Diagnostics refusals = diagnosticsAbout({{"A", "a\tb\r<X>\r\nc", ""}}, Severity::Refusal, {{{4, 7, 0, RulePart::Expression}, "rule X is not defined"}}, here);
    expectEqual(refusals.describe(), prefixOf(here, "error") + "expression of rule A, line 1, column 5: rule X is not defined\n    a b <X> \n        ^^^\n");
    const Diagnostics warnings = diagnosticsAbout({{"A", "a\uFEFF\u202E\u3000<X>", ""}}, Severity::Warning, {{{10, 13, 0, RulePart::Expression}, "the call"}}, here);
    expectEqual(warnings.describe(), prefixOf(here, "warning") + "expression of rule A, column 5: the call\n    a   <X>\n        ^^^\n");
}
