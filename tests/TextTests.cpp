#include "Algex/Algex.hpp"
#include "tools/Testing.hpp"

#include <cstddef>
#include <string>
#include <string_view>

using namespace Algex;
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

// ─── Character sets ──────────────────────────────────────────────────────────

TEST_CASE(characterSetMergesRangesThatOverlapOrTouch)
{
    CharacterSet set = CharacterSet::ofRange(U'a', U'c');
    set.insert(CharacterSet::ofRange(U'd', U'f'));
    set.insert(CharacterSet::ofRange(U'x', U'z'));
    set.insert(CharacterSet::ofRange(U'b', U'e'));
    expectEqual(set.ranges().size(), std::size_t{2});
    expectTrue(set == [] {
        CharacterSet expected = CharacterSet::ofRange(U'a', U'f');
        expected.insert(CharacterSet::ofRange(U'x', U'z'));
        return expected;
    }(), "a-f and x-z");
    set.insert(CharacterSet::ofRange(U'g', U'w'));
    expectTrue(set == CharacterSet::ofRange(U'a', U'z'), "one range once the gap is filled");
}

TEST_CASE(characterSetInsertionDoesNotDependOnTheOrder)
{
    CharacterSet ascending;
    CharacterSet descending;
    for (char32_t character = U'a'; character <= U'z'; character += 2) {
        ascending.insert(CharacterSet::ofCharacter(character));
        descending.insert(CharacterSet::ofCharacter(U'a' + U'y' - character));
    }
    expectTrue(ascending == descending, "the same set in both orders");
    expectEqual(ascending.ranges().size(), std::size_t{13});
}

TEST_CASE(characterSetContainsExactlyItsRanges)
{
    CharacterSet set = CharacterSet::ofRange(U'0', U'9');
    set.insert(CharacterSet::ofCharacter(U'_'));
    expectTrue(set.contains(U'0') && set.contains(U'5') && set.contains(U'9') && set.contains(U'_'), "the members");
    expectTrue(!set.contains(U'/') && !set.contains(U':') && !set.contains(U'a') && !set.contains(U'\0'), "the others");
    expectTrue(!CharacterSet::none().contains(U'a') && CharacterSet::none().isEmpty(), "the empty set");
}

TEST_CASE(characterSetOfEveryCharacterLeavesTheSurrogatesOut)
{
    const CharacterSet everything = CharacterSet::everyCharacter();
    expectTrue(everything.contains(0) && everything.contains(0xD7FF) && everything.contains(0xE000) && everything.contains(0x10FFFF), "the scalar values");
    expectTrue(!everything.contains(0xD800) && !everything.contains(0xDFFF) && !everything.contains(0x110000), "the surrogates and beyond");
    expectTrue(CharacterSet::ofRange(0xD000, 0xE100) == [] {
        CharacterSet expected = CharacterSet::ofRange(0xD000, 0xD7FF);
        expected.insert(CharacterSet::ofRange(0xE000, 0xE100));
        return expected;
    }(), "a range across the surrogates loses them");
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

TEST_CASE(characterSetIsDescribedInThePatternSyntax)
{
    expectEqual(CharacterSet::ofCharacter(U'a').describe(), "'a'");
    expectEqual(CharacterSet::ofCharacter(U'\'').describe(), "'\\''");
    expectEqual(CharacterSet::ofCharacter(U'\n').describe(), "'\\n'");
    expectEqual(CharacterSet::ofCharacter(U'\u0001').describe(), "'\\u{1}'");
    expectEqual(CharacterSet::ofCharacter(U'\u00E9').describe(), "'\u00E9'");
    expectEqual(CharacterSet::ofRange(U'a', U'z').describe(), "[a-z]");
    expectEqual(CharacterSet::ofRange(U'a', U'b').describe(), "[ab]");
    expectEqual(CharacterSet::ofRange(U'a', U'z').complement().describe(), "[^a-z]");
    expectEqual(CharacterSet::everyCharacter().describe(), ".");
    expectEqual(CharacterSet::none().describe(), "[]");
    CharacterSet punctuation = CharacterSet::ofCharacter(U']');
    punctuation.insert(CharacterSet::ofCharacter(U'-'));
    punctuation.insert(CharacterSet::ofCharacter(U'^'));
    expectEqual(punctuation.describe(), "[\\-\\]\\^]");
}

// ─── Diagnostics ─────────────────────────────────────────────────────────────

TEST_CASE(lineAndColumnCountCharactersNotBytes)
{
    const std::string_view source = "A = '\u00E9\u00E9' B\nB = 'x'\n";
    expectTrue(lineAndColumnOf(source, 0) == LineAndColumn{1, 1}, "the first character");
    expectTrue(lineAndColumnOf(source, source.find('B')) == LineAndColumn{1, 10}, "after two two-byte characters");
    expectTrue(lineAndColumnOf(source, source.find("B =")) == LineAndColumn{2, 1}, "the start of the second line");
    expectTrue(lineAndColumnOf(source, source.size()) == LineAndColumn{3, 1}, "the end of the source");
    expectTrue(lineAndColumnOf(source, source.size() + 100) == LineAndColumn{3, 1}, "an offset beyond the end");
}

TEST_CASE(diagnosticIsDescribedWithItsLineUnderlined)
{
    const std::string_view source = "S = 'a' T\nT2 = 'b'";
    const Diagnostic diagnostic{{8, 9}, "rule T is not defined"};
    expectEqual(describeDiagnostic(diagnostic, source), "line 1, column 9: rule T is not defined\n  S = 'a' T\n          ^");
}

TEST_CASE(diagnosticUnderlineStopsAtTheEndOfTheLine)
{
    const std::string_view source = "A = 'a'\nB = 'b'";
    expectEqual(describeDiagnostic({{4, 15}, "message"}, source), "line 1, column 5: message\n  A = 'a'\n      ^^^");
    expectEqual(describeDiagnostic({{15, 15}, "at the end"}, source), "line 2, column 8: at the end\n  B = 'b'\n         ^");
}

TEST_CASE(diagnosticUnderlineFollowsMultibyteCharacters)
{
    const std::string_view source = "A = '\u00E9t\u00E9' X";
    const std::size_t undefinedRule = source.find('X');
    expectEqual(describeDiagnostic({{undefinedRule, undefinedRule + 1}, "rule X is not defined"}, source),
        "line 1, column 11: rule X is not defined\n  A = '\u00E9t\u00E9' X\n            ^");
}
