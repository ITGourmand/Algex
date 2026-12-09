#include "Algex/Pattern.hpp"
#include "Algex/Unicode.hpp"
#include "tools/TestFramework.hpp"

#include <string>

using namespace Algex;
using TestFramework::expectEqual;
using TestFramework::expectTrue;

namespace {

constexpr PatternOptions unicodeMode{.unicode = true};
constexpr PatternOptions bytesMode{.unicode = false};

Pattern compileOrFail(std::string_view pattern, std::string_view condition = {}, PatternOptions options = unicodeMode)
{
    auto compiled = Pattern::compile(pattern, condition, options);
    if (!compiled) {
        TestFramework::reportFailure(std::format("`{}` does not compile: {}", pattern, compiled.error().message()), std::source_location::current());
        return *Pattern::compile("(?!)");
    }
    return std::move(*compiled);
}

bool wholeMatch(std::string_view pattern, std::string_view text, PatternOptions options = unicodeMode)
{
    return compileOrFail(pattern, {}, options).matchesWhole(text);
}

bool sequencesAccept(const std::vector<std::vector<ByteSet>>& sequences, std::string_view encoded)
{
    for (const std::vector<ByteSet>& sequence : sequences) {
        if (sequence.size() != encoded.size()) {
            continue;
        }
        bool accepted = true;
        for (std::size_t index = 0; index < sequence.size() && accepted; ++index) {
            accepted = sequence[index].contains(static_cast<unsigned char>(encoded[index]));
        }
        if (accepted) {
            return true;
        }
    }
    return false;
}

}

ALGEX_TEST(Unicode, Utf8DecodingRejectsMalformedSequences)
{
    for (const char32_t codePoint : {char32_t{0}, char32_t{0x7F}, char32_t{0x80}, char32_t{0x7FF}, char32_t{0x800}, char32_t{0xD7FF}, char32_t{0xE000}, char32_t{0xFFFF}, char32_t{0x10000}, maximumCodePoint}) {
        const std::string encoded = encodeUtf8(codePoint);
        std::size_t position = 0;
        const auto decoded = decodeUtf8CodePoint(encoded, position);
        expectTrue(decoded == codePoint && position == encoded.size(), std::format("U+{:04X} round-trips", static_cast<unsigned>(codePoint)));
    }
    for (const std::string_view malformed : {"\xC0\x80", "\xE0\x80\xAF", "\xED\xA0\x80", "\xF4\x90\x80\x80", "\xC3", "\xE2\x82", "\x80", "\xFF", "\xC3\x28"}) {
        std::size_t position = 0;
        expectTrue(!decodeUtf8CodePoint(malformed, position) && position == 0, std::format("{} rejected", quoteForDisplay(malformed)));
    }
}

ALGEX_TEST(Unicode, Utf8SequencesAcceptExactlyTheSet)
{
    std::vector<CodePointSet> sets{
        CodePointSet::everyCodePoint(),
        CodePointSet::of('\n').complemented(),
        CodePointSet::range(0xE0, 0xFC),
        CodePointSet::range(0x7E, 0x801),
        CodePointSet::range(0xFFFE, 0x10002),
        CodePointSet::range(0x1F600, 0x1F64F),
        CodePointSet::of('a').complemented(),
        CodePointSet::range(0xD000, 0xE100),
        CodePointSet::of(0x3A3).withEveryCase(),
    };
    CodePointSet scattered;
    for (char32_t codePoint = 0x41; codePoint < 0x30000; codePoint = codePoint * 3 + 7) {
        scattered.addRange(codePoint, codePoint + codePoint % 97);
    }
    sets.push_back(scattered);
    sets.push_back(scattered.complemented());
    for (const CodePointSet& set : sets) {
        const auto sequences = set.utf8Sequences();
        std::size_t disagreements = 0;
        for (char32_t codePoint = 0; codePoint <= maximumCodePoint; ++codePoint) {
            if (!isScalarValue(codePoint)) {
                continue;
            }
            disagreements += sequencesAccept(sequences, encodeUtf8(codePoint)) != set.contains(codePoint) ? 1 : 0;
        }
        expectEqual(disagreements, std::size_t{0}, std::format("a set of {} ranges", set.ranges().size()));
        expectTrue(!set.contains(0xD800) && !set.contains(0xDFFF), "surrogates are never in a set");
    }
}

ALGEX_TEST(Unicode, CaseOrbitsFollowSimpleCaseFolding)
{
    const CodePointSet sigma = CodePointSet::of(0x3C3).withEveryCase();
    expectTrue(sigma.contains(0x3A3) && sigma.contains(0x3C2) && sigma.contains(0x3C3), "Σ σ ς");
    const CodePointSet k = CodePointSet::of('k').withEveryCase();
    expectTrue(k.contains('K') && k.contains(0x212A), "k K and the Kelvin sign");
    expectTrue(!CodePointSet::of('i').withEveryCase().contains(0x131), "the dotless i is not folded to i");
    expectEqual(static_cast<unsigned>(simpleUppercase(0xE9)), 0xC9u, "é → É");
    expectEqual(static_cast<unsigned>(simpleLowercase(0x1E9E)), 0xDFu, "ẞ → ß");
    expectEqual(static_cast<unsigned>(simpleUppercase(0xDF)), 0xDFu, "ß has no single-character uppercase");
}

ALGEX_TEST(Unicode, DotClassesAndCountsWorkOnCharacters)
{
    expectTrue(Pattern::compile(".")->options().unicode && Pattern::compile(".{3}")->matchesWhole("été"), "the Unicode mode is the default");
    expectTrue(wholeMatch(".{3}", "été"), ".{3} matches été");
    expectTrue(!wholeMatch(".{3}", "été", bytesMode), "in bytes mode, .{3} counts bytes");
    expectTrue(wholeMatch("é{2}t", "éét"), "a quantifier repeats the whole character");
    expectTrue(wholeMatch("[à-ü]+", "éèüà"), "a range of characters");
    expectTrue(wholeMatch("[^a]{2}", "é€"), "a negated class takes whole characters");
    expectTrue(wholeMatch("\\W\\D\\S", "€é😀"), "negated shorthands take whole characters");
    expectTrue(wholeMatch("\\w+", "déjà_vu2") && !wholeMatch("\\w", "€"), "\\w is Unicode: letters, marks, decimal digits and connectors");
    expectTrue(wholeMatch("\\d", "7") && !wholeMatch("\\d", "\u0663"), "\\d stays [0-9] so that captured numbers always convert");
    expectTrue(wholeMatch("[\\u{1F600}-\\u{1F64F}]{2}", "😀😃"), "astral ranges");
    expectTrue(wholeMatch("\\u00e9\\u{20AC}\\x{1F600}\\xE9", "é€😀é"), "code point escapes; \\xE9 is U+00E9");
    expectTrue(wholeMatch("\\u{e9}", "é", bytesMode), "\\u{…} also works in bytes mode, as its UTF-8 bytes");
    expectTrue(!wholeMatch(".", "\xFF"), ". never matches invalid UTF-8");
    expectTrue(wholeMatch("(?s).", "\n") && !wholeMatch(".", "\n"), "dot-all");
    expectTrue(wholeMatch("(?u).{2}", "éé", bytesMode) && wholeMatch("a(?u:.)(?-u:..)", "aéé", bytesMode), "inline and scoped flag");
    const auto match = compileOrFail("(?<n>\\d+):(?<data>.{n}),").findFirst("x 3:été,");
    expectTrue(match.has_value(), "a netstring counted in characters");
    if (match) {
        expectEqual(std::string(match->group("data").value_or("")), std::string("été"));
        expectEqual(match->start(), std::size_t{2}, "positions stay byte offsets");
    }
}

ALGEX_TEST(Unicode, IgnoringCaseFoldsEveryLetter)
{
    constexpr PatternOptions unicodeIgnoringCase{.caseInsensitive = true, .unicode = true};
    expectTrue(wholeMatch("ÉTÉ", "été", unicodeIgnoringCase), "accented letters");
    expectTrue(wholeMatch("σ+", "ΣσςΣ", unicodeIgnoringCase), "Greek sigma, final sigma included");
    expectTrue(wholeMatch("k", "K", unicodeIgnoringCase), "the Kelvin sign is a k");
    expectTrue(wholeMatch("[a-z]", "ſ", unicodeIgnoringCase), "ſ (long s) is in [a-z]");
    expectTrue(!wholeMatch("ÉTÉ", "été", PatternOptions{.caseInsensitive = true, .unicode = false}), "without the Unicode mode, only ASCII letters fold");
}

ALGEX_TEST(Unicode, ConditionsMeasureTextInCharacters)
{
    expectTrue(compileOrFail("(?<w>\\S+) (?<n>\\d+)", "n == len(w)").matchesWhole("déjà 4"), "len counts characters");
    expectTrue(!compileOrFail("(?<w>\\S+) (?<n>\\d+)", "n == len(w)", bytesMode).matchesWhole("déjà 4"), "in bytes mode, len counts bytes");
    expectTrue(compileOrFail("(?<w>\\S+)-\\k{reverse(w)}").matchesWhole("été€-€été"), "reverse keeps characters whole");
    expectTrue(compileOrFail("(?<w>\\S+)", "upper(w) == \"ÉTÉ\" and lower(\"ÉTÉ\") == w").matchesWhole("été"), "upper and lower beyond ASCII");
    expectTrue(compileOrFail("(?<w>\\S+)", "substr(w, 1, 2) == \"té\"").matchesWhole("été!"), "substr in characters");
    expectTrue(compileOrFail("(?u)(?<w>\\S+)", "len(w) == 3", bytesMode).matchesWhole("été"), "a leading (?u) also counts characters");
}

ALGEX_TEST(Unicode, ErrorsExplanationsAndExamples)
{
    const auto invalid = Pattern::compile("a\xFF", {}, unicodeMode);
    expectTrue(!invalid && invalid.error().message().contains("invalid UTF-8"), "invalid UTF-8 in the pattern is reported");
    const auto classWithoutFlag = Pattern::compile("[\\u{e9}]", {}, bytesMode);
    expectTrue(!classWithoutFlag && classWithoutFlag.error().message().contains("Unicode mode"), "a class beyond ASCII asks for the flag");
    const auto lookBehind = Pattern::compile("(?<=.+)x", {}, unicodeMode);
    expectTrue(!lookBehind && lookBehind.error().message().contains("bounded length"), "the lookbehind limit is explained");
    const std::string report = compileOrFail("a.{n}", "n == 3").explain("aéé").toText();
    expectTrue(report.contains("\"aéé\"") && report.contains("needs 3 repetitions") && report.contains("only 2 available") && report.contains("n = 3 (deduced from `n == 3`)"), report);
    expectTrue(!report.contains("\\xC3"), "valid UTF-8 is shown as characters");
    const Pattern accented = compileOrFail("[à-ü]{2}.");
    for (const std::string& example : accented.generateExamples(GenerationOptions{.count = 8})) {
        expectTrue(accented.matchesWhole(example), std::format("example {} matches", quoteForDisplay(example)));
    }
}

ALGEX_TEST(Unicode, PropertiesAndUnicodeWordBoundaries)
{
    expectTrue(wholeMatch("\\p{L}+", "déjàΣπЖ漢") && !wholeMatch("\\p{L}", "1"), "\\p{L} takes letters of every script");
    expectTrue(wholeMatch("\\p{Lu}\\p{Ll}+", "Été") && !wholeMatch("\\p{Lu}", "é"), "\\p{Lu} and \\p{Ll}");
    expectTrue(wholeMatch("\\pL\\PL\\p{^L}", "a1-"), "one-letter names, \\P and \\p{^…} negate");
    expectTrue(wholeMatch("\\p{Uppercase Letter}\\p{decimal_number}\\p{Sc}", "É٣€"), "long names match loosely; \\p{Nd} has every decimal digit");
    expectTrue(wholeMatch("[\\p{L}\\d_]+", "naïve_2") && !wholeMatch("[^\\p{L}]", "é"), "properties inside classes");
    expectTrue(wholeMatch("\\p{Any}\\p{ASCII}\\p{White_Space}", "😀a　"), "Any, ASCII and White_Space");
    expectTrue(wholeMatch("(?i)\\p{Lu}", "é"), "ignoring case folds a property too");
    const auto unknown = Pattern::compile("\\p{Klingon}", {}, unicodeMode);
    expectTrue(!unknown && unknown.error().message().contains("unknown Unicode property"), "unknown properties are reported");
    const auto bytes = Pattern::compile("(?-u)\\p{L}", {}, unicodeMode);
    expectTrue(!bytes && bytes.error().message().contains("Unicode mode"), "\\p needs the Unicode mode");
    expectTrue(wholeMatch("\\s\\S", " x") && !wholeMatch("\\s", "x"), "\\s takes Unicode spaces");
    const Pattern word = compileOrFail("\\bdéjà\\b");
    expectTrue(word.containsMatch("c'est déjà vu") && !word.containsMatch("déjàvu"), "\\b sees accented letters as word characters");
    expectTrue(compileOrFail("\\Bé").containsMatch("café") && !compileOrFail("\\bé").containsMatch("café"), "no boundary inside a word");
    expectTrue(compileOrFail("(?-u)\\bé").containsMatch("café"), "without the Unicode mode, \\b only knows ASCII words");
}

ALGEX_TEST(Unicode, CharacterRepetitionsBacktrackByCharacter)
{
    const auto group = [](std::string_view pattern, std::string_view text, std::size_t index = 1) {
        const auto match = compileOrFail(pattern).findFirst(text);
        return match ? std::string(match->group(index).value_or("<unset>")) : std::string("<no match>");
    };
    expectEqual(group("(\\S+)é", "abcéé"), std::string("abcé"), "a greedy run gives back one character");
    expectEqual(group("(\\S+?)é", "abcéé"), std::string("abc"), "a lazy run takes one character at a time");
    expectEqual(group("(\\S{2,3})€", "aé€€"), std::string("aé€"), "a bounded run in characters");
    expectTrue(!compileOrFail("\\S++é").containsMatch("abéé"), "a possessive run keeps every character");
    expectEqual(group("(?<n>\\d)(?<text>.{n})", "x3αβγδ", 2), std::string("αβγ"), "a run counted by a variable");
    expectEqual(group("([^ ]+) ([^ ]+)", "garçon été"), std::string("garçon"), "negated classes take whole characters");
    const auto matches = compileOrFail("\\w+").findAll("la forêt, l'année");
    expectTrue(matches.size() == 4 && matches[1].text() == "forêt" && matches[3].text() == "année", "findAll splits on whole words");
    expectTrue(!compileOrFail(".+").matchesWhole("ab\xC3"), "a truncated character ends the run");
}

ALGEX_TEST(Unicode, LookBehindsHaveABoundedLength)
{
    const auto starts = [](std::string_view pattern, std::string_view text) {
        std::vector<std::size_t> found;
        for (const Match& match : compileOrFail(pattern).findAll(text)) {
            found.push_back(match.start());
        }
        return found;
    };
    expectTrue(starts("(?<=.)x", "xéxx") == std::vector<std::size_t>({3, 4}), "(?<=.) steps back one whole character");
    expectTrue(starts("(?<=é|ab)x", "éxabxbx") == std::vector<std::size_t>({2, 5}), "alternatives of different lengths");
    expectTrue(starts("(?<!\\p{L})\\d", "a1 2é3") == std::vector<std::size_t>({3}), "a negative lookbehind on a property");
    const auto captured = compileOrFail("(?<=(\\w{1,3}))x").findFirst("abcdx");
    expectTrue(captured && captured->group(1) == "bcd", "the farthest start is tried first");
    expectTrue(starts("(?<=^a?)b", "b ab") == std::vector<std::size_t>({0}), "an optional part and an anchor");
}

ALGEX_TEST(Unicode, CodePointSetsStaySortedAndCompact)
{
    CodePointSet set;
    set.addRange(0x100, 0x200);
    set.add(0x50);
    set.addRange(0x51, 0x60);
    set.addRange(0xD000, 0xE100);
    expectTrue(set.ranges() == std::vector<CodePointRange>({{0x50, 0x60}, {0x100, 0x200}, {0xD000, 0xD7FF}, {0xE000, 0xE100}}), "merged, sorted, surrogates removed");
    expectTrue(set.complemented().complemented() == set, "the complement of the complement");
    CodePointSet other = CodePointSet::range(0x55, 0x150);
    other.addAll(set);
    expectTrue(other.ranges().front() == CodePointRange{0x50, 0x200}, "a union merges overlapping ranges");
    expectTrue(nextInCaseOrbit('K') == 'k' && nextInCaseOrbit('k') == 0x212A && nextInCaseOrbit(0x212A) == 'K', "the orbit K → k → Kelvin sign");
    expectTrue(generalCategoryOf(0x20AC) == GeneralCategory::Sc && generalCategoryOf(0x10FFFF) == GeneralCategory::Cn, "general categories");
    expectEqual(CodePointSet::range(0xE0, 0xFC).describe(), std::string("[à-ü]"));
    expectEqual(unicodeWordCodePoints().complemented().describe(), std::string("a character other than a word character (\\W)"));
}
