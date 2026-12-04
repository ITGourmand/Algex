#include "Algex/Unicode.hpp"

#include <format>
#include <utility>

namespace Algex {

namespace {

constexpr char32_t firstSurrogate = 0xD800;
constexpr char32_t lastSurrogate = 0xDFFF;
constexpr std::size_t describedRangeLimit = 12;
constexpr std::size_t pickedCandidateLimit = 64;

constexpr std::uint32_t maskOf(GeneralCategory category)
{
    return std::uint32_t{1} << static_cast<unsigned>(category);
}

constexpr std::uint32_t maskOf(std::initializer_list<GeneralCategory> categories)
{
    std::uint32_t mask = 0;
    for (const GeneralCategory category : categories) {
        mask |= maskOf(category);
    }
    return mask;
}

using enum GeneralCategory;

constexpr std::uint32_t letterMask = maskOf({Lu, Ll, Lt, Lm, Lo});
constexpr std::uint32_t markMask = maskOf({Mn, Mc, Me});
constexpr std::uint32_t numberMask = maskOf({Nd, Nl, No});
constexpr std::uint32_t punctuationMask = maskOf({Pc, Pd, Ps, Pe, Pi, Pf, Po});
constexpr std::uint32_t symbolMask = maskOf({Sm, Sc, Sk, So});
constexpr std::uint32_t separatorMask = maskOf({Zs, Zl, Zp});
constexpr std::uint32_t otherMask = maskOf({Cc, Cf, Cs, Co, Cn});
constexpr std::uint32_t everyCategoryMask = (std::uint32_t{1} << 30) - 1;
constexpr std::uint32_t wordMask = letterMask | markMask | maskOf({Nd, Pc});
constexpr std::uint32_t undisplayableMask = otherMask | maskOf({Zl, Zp});

struct PropertyAlias {
    std::string_view name;
    std::uint32_t categoryMask;
};

constexpr PropertyAlias generalCategoryAliases[] = {
    {"l", letterMask},
    {"letter", letterMask},
    {"lc", maskOf({Lu, Ll, Lt})},
    {"casedletter", maskOf({Lu, Ll, Lt})},
    {"lu", maskOf(Lu)},
    {"uppercaseletter", maskOf(Lu)},
    {"ll", maskOf(Ll)},
    {"lowercaseletter", maskOf(Ll)},
    {"lt", maskOf(Lt)},
    {"titlecaseletter", maskOf(Lt)},
    {"lm", maskOf(Lm)},
    {"modifierletter", maskOf(Lm)},
    {"lo", maskOf(Lo)},
    {"otherletter", maskOf(Lo)},
    {"m", markMask},
    {"mark", markMask},
    {"combiningmark", markMask},
    {"mn", maskOf(Mn)},
    {"nonspacingmark", maskOf(Mn)},
    {"mc", maskOf(Mc)},
    {"spacingmark", maskOf(Mc)},
    {"me", maskOf(Me)},
    {"enclosingmark", maskOf(Me)},
    {"n", numberMask},
    {"number", numberMask},
    {"nd", maskOf(Nd)},
    {"decimalnumber", maskOf(Nd)},
    {"digit", maskOf(Nd)},
    {"nl", maskOf(Nl)},
    {"letternumber", maskOf(Nl)},
    {"no", maskOf(No)},
    {"othernumber", maskOf(No)},
    {"p", punctuationMask},
    {"punctuation", punctuationMask},
    {"punct", punctuationMask},
    {"pc", maskOf(Pc)},
    {"connectorpunctuation", maskOf(Pc)},
    {"pd", maskOf(Pd)},
    {"dashpunctuation", maskOf(Pd)},
    {"ps", maskOf(Ps)},
    {"openpunctuation", maskOf(Ps)},
    {"pe", maskOf(Pe)},
    {"closepunctuation", maskOf(Pe)},
    {"pi", maskOf(Pi)},
    {"initialpunctuation", maskOf(Pi)},
    {"pf", maskOf(Pf)},
    {"finalpunctuation", maskOf(Pf)},
    {"po", maskOf(Po)},
    {"otherpunctuation", maskOf(Po)},
    {"s", symbolMask},
    {"symbol", symbolMask},
    {"sm", maskOf(Sm)},
    {"mathsymbol", maskOf(Sm)},
    {"sc", maskOf(Sc)},
    {"currencysymbol", maskOf(Sc)},
    {"sk", maskOf(Sk)},
    {"modifiersymbol", maskOf(Sk)},
    {"so", maskOf(So)},
    {"othersymbol", maskOf(So)},
    {"z", separatorMask},
    {"separator", separatorMask},
    {"zs", maskOf(Zs)},
    {"spaceseparator", maskOf(Zs)},
    {"zl", maskOf(Zl)},
    {"lineseparator", maskOf(Zl)},
    {"zp", maskOf(Zp)},
    {"paragraphseparator", maskOf(Zp)},
    {"c", otherMask},
    {"other", otherMask},
    {"cc", maskOf(Cc)},
    {"control", maskOf(Cc)},
    {"cntrl", maskOf(Cc)},
    {"cf", maskOf(Cf)},
    {"format", maskOf(Cf)},
    {"cs", maskOf(Cs)},
    {"surrogate", maskOf(Cs)},
    {"co", maskOf(Co)},
    {"privateuse", maskOf(Co)},
    {"cn", maskOf(Cn)},
    {"unassigned", maskOf(Cn)},
    {"any", everyCategoryMask},
    {"assigned", everyCategoryMask & ~maskOf(Cn)},
};

constexpr CodePointRange whiteSpaceRanges[] = {
    {0x09, 0x0D}, {0x20, 0x20}, {0x85, 0x85}, {0xA0, 0xA0}, {0x1680, 0x1680}, {0x2000, 0x200A},
    {0x2028, 0x2029}, {0x202F, 0x202F}, {0x205F, 0x205F}, {0x3000, 0x3000},
};

bool inCategoryMask(std::uint32_t mask, char32_t codePoint)
{
    return (mask & maskOf(generalCategoryOf(codePoint))) != 0;
}

char32_t mappedByRuns(std::span<const CaseMappingRun> runs, char32_t codePoint)
{
    const auto found = std::ranges::upper_bound(runs, codePoint, {}, &CaseMappingRun::first);
    if (found == runs.begin()) {
        return codePoint;
    }
    const CaseMappingRun& run = *std::prev(found);
    const char32_t offset = codePoint - run.first;
    if (offset % run.stride != 0 || offset / run.stride >= run.count) {
        return codePoint;
    }
    return static_cast<char32_t>(static_cast<std::int64_t>(codePoint) + run.delta);
}

template <typename Visitor>
void visitRunSources(std::span<const CaseMappingRun> runs, Visitor&& visit)
{
    for (const CaseMappingRun& run : runs) {
        for (unsigned index = 0; index < run.count; ++index) {
            visit(run.first + index * run.stride);
        }
    }
}

std::size_t characterLengthAt(std::string_view text, std::size_t position)
{
    char32_t ignored = 0;
    const std::size_t length = decodeWellFormedUtf8(reinterpret_cast<const unsigned char*>(text.data()) + position, text.size() - position, ignored);
    return length == 0 ? 1 : length;
}

std::optional<std::pair<CodePointRange, CodePointRange>> splitForUtf8(CodePointRange range)
{
    for (const char32_t lastOfLength : {char32_t{0x7F}, char32_t{0x7FF}, char32_t{0xFFFF}}) {
        if (range.first <= lastOfLength && lastOfLength < range.last) {
            return std::pair{CodePointRange{range.first, lastOfLength}, CodePointRange{lastOfLength + 1, range.last}};
        }
    }
    if (range.last < 0x80) {
        return std::nullopt;
    }
    for (int continuationBytes = 1; continuationBytes <= 3; ++continuationBytes) {
        const char32_t lowBits = (char32_t{1} << (6 * continuationBytes)) - 1;
        if ((range.first & ~lowBits) == (range.last & ~lowBits)) {
            continue;
        }
        if ((range.first & lowBits) != 0) {
            return std::pair{CodePointRange{range.first, range.first | lowBits}, CodePointRange{(range.first | lowBits) + 1, range.last}};
        }
        if ((range.last & lowBits) != lowBits) {
            return std::pair{CodePointRange{range.first, (range.last & ~lowBits) - 1}, CodePointRange{range.last & ~lowBits, range.last}};
        }
    }
    return std::nullopt;
}

std::string normalizedPropertyName(std::string_view name)
{
    std::string normalized;
    for (const char character : name) {
        if (character == ' ' || character == '_' || character == '-') {
            continue;
        }
        normalized.push_back(static_cast<char>(toLowerAscii(static_cast<unsigned char>(character))));
    }
    return normalized;
}

bool isDisplayable(char32_t codePoint)
{
    return codePoint < 0x80 ? codePoint >= 0x20 && codePoint < 0x7F : codePoint >= 0xA0 && !inCategoryMask(undisplayableMask, codePoint);
}

std::string describeCodePointInsideClass(char32_t codePoint)
{
    if (codePoint < 0x80) {
        switch (codePoint) {
        case ']':
        case '\\':
        case '^':
        case '-':
            return std::string{'\\', static_cast<char>(codePoint)};
        default:
            return describeByte(static_cast<unsigned char>(codePoint));
        }
    }
    return isDisplayable(codePoint) && !inCategoryMask(maskOf({Mn, Me}), codePoint) ? encodeUtf8(codePoint) : std::format("\\u{{{:X}}}", static_cast<std::uint32_t>(codePoint));
}

}

bool isScalarValue(char32_t codePoint)
{
    return codePoint <= maximumCodePoint && (codePoint < firstSurrogate || codePoint > lastSurrogate);
}

std::optional<char32_t> decodeUtf8CodePoint(std::string_view text, std::size_t& position)
{
    if (position >= text.size()) {
        return std::nullopt;
    }
    char32_t codePoint = 0;
    const std::size_t length = decodeWellFormedUtf8(reinterpret_cast<const unsigned char*>(text.data()) + position, text.size() - position, codePoint);
    if (length == 0) {
        return std::nullopt;
    }
    position += length;
    return codePoint;
}

void appendUtf8(char32_t codePoint, std::string& output)
{
    if (codePoint < 0x80) {
        output.push_back(static_cast<char>(codePoint));
    } else if (codePoint < 0x800) {
        output.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
        output.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else if (codePoint < 0x10000) {
        output.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
        output.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        output.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else {
        output.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
        output.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
        output.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        output.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    }
}

std::string encodeUtf8(char32_t codePoint)
{
    std::string encoded;
    appendUtf8(codePoint, encoded);
    return encoded;
}

std::size_t encodedLengthOf(char32_t codePoint)
{
    return codePoint < 0x80 ? 1 : codePoint < 0x800 ? 2 : codePoint < 0x10000 ? 3 : 4;
}

char32_t nextInCaseOrbit(char32_t codePoint)
{
    const std::span<const CodePointPair> exceptions = caseOrbitExceptions();
    const auto exception = std::ranges::lower_bound(exceptions, codePoint, {}, &CodePointPair::source);
    if (exception != exceptions.end() && exception->source == codePoint) {
        return exception->target;
    }
    const char32_t lower = simpleLowercase(codePoint);
    return lower != codePoint ? lower : simpleUppercase(codePoint);
}

char32_t simpleUppercase(char32_t codePoint)
{
    if (codePoint < 0x80) {
        return codePoint >= 'a' && codePoint <= 'z' ? codePoint - ('a' - 'A') : codePoint;
    }
    return mappedByRuns(simpleUppercaseRuns(), codePoint);
}

char32_t simpleLowercase(char32_t codePoint)
{
    if (codePoint < 0x80) {
        return toLowerAscii(static_cast<unsigned char>(codePoint));
    }
    return mappedByRuns(simpleLowercaseRuns(), codePoint);
}

GeneralCategory generalCategoryOf(char32_t codePoint)
{
    const std::span<const std::uint32_t> changes = generalCategoryChanges();
    const auto found = std::ranges::upper_bound(changes, (static_cast<std::uint32_t>(codePoint) << 5) | 31);
    return static_cast<GeneralCategory>(*std::prev(found) & 31);
}

bool isUnicodeWordCodePoint(char32_t codePoint)
{
    return codePoint < 0x80 ? isWordByte(static_cast<unsigned char>(codePoint)) : inCategoryMask(wordMask, codePoint);
}

void appendCodePointsReversed(std::string_view utf8Text, std::string& output)
{
    std::vector<std::pair<std::size_t, std::size_t>> characters;
    for (std::size_t position = 0; position < utf8Text.size();) {
        const std::size_t length = characterLengthAt(utf8Text, position);
        characters.emplace_back(position, length);
        position += length;
    }
    for (auto character = characters.rbegin(); character != characters.rend(); ++character) {
        output.append(utf8Text.substr(character->first, character->second));
    }
}

void appendWithSimpleCase(std::string_view utf8Text, bool toUppercase, std::string& output)
{
    for (std::size_t position = 0; position < utf8Text.size();) {
        const std::size_t start = position;
        const auto codePoint = decodeUtf8CodePoint(utf8Text, position);
        if (!codePoint) {
            output.push_back(utf8Text[start]);
            position = start + 1;
            continue;
        }
        appendUtf8(toUppercase ? simpleUppercase(*codePoint) : simpleLowercase(*codePoint), output);
    }
}

std::string_view codePointSubstring(std::string_view utf8Text, Integer first, Integer length)
{
    std::vector<std::size_t> starts;
    for (std::size_t position = 0; position < utf8Text.size(); position += characterLengthAt(utf8Text, position)) {
        starts.push_back(position);
    }
    starts.push_back(utf8Text.size());
    const auto count = static_cast<Integer>(starts.size() - 1);
    const Integer from = std::clamp(first, Integer{0}, count);
    const Integer taken = std::clamp(length, Integer{0}, count - from);
    const std::size_t begin = starts[static_cast<std::size_t>(from)];
    return utf8Text.substr(begin, starts[static_cast<std::size_t>(from + taken)] - begin);
}

CodePointSet CodePointSet::of(char32_t codePoint)
{
    return range(codePoint, codePoint);
}

CodePointSet CodePointSet::range(char32_t first, char32_t last)
{
    CodePointSet set;
    set.addRange(first, last);
    return set;
}

CodePointSet CodePointSet::everyCodePoint()
{
    return range(0, maximumCodePoint);
}

CodePointSet CodePointSet::fromAsciiBytes(const ByteSet& bytes)
{
    CodePointSet set;
    for (char32_t byte = 0; byte < 0x80; ++byte) {
        if (bytes.contains(static_cast<unsigned char>(byte))) {
            set.insertSorted(CodePointRange{byte, byte});
        }
    }
    return set;
}

CodePointSet CodePointSet::ofGeneralCategories(std::span<const GeneralCategory> categories)
{
    std::uint32_t mask = 0;
    for (const GeneralCategory category : categories) {
        mask |= maskOf(category);
    }
    CodePointSet set;
    const std::span<const std::uint32_t> changes = generalCategoryChanges();
    for (std::size_t index = 0; index < changes.size(); ++index) {
        if ((mask & (std::uint32_t{1} << (changes[index] & 31))) == 0) {
            continue;
        }
        const char32_t first = changes[index] >> 5;
        const char32_t last = index + 1 < changes.size() ? (changes[index + 1] >> 5) - 1 : maximumCodePoint;
        set.addRange(first, last);
    }
    return set;
}

void CodePointSet::add(char32_t codePoint)
{
    addRange(codePoint, codePoint);
}

void CodePointSet::addRange(char32_t first, char32_t last)
{
    last = std::min(last, maximumCodePoint);
    if (first > last) {
        return;
    }
    if (first < firstSurrogate) {
        insertSorted(CodePointRange{first, std::min<char32_t>(last, firstSurrogate - 1)});
    }
    if (last > lastSurrogate) {
        insertSorted(CodePointRange{std::max<char32_t>(first, lastSurrogate + 1), last});
    }
}

void CodePointSet::insertSorted(CodePointRange range)
{
    const auto touching = std::ranges::lower_bound(rangeList, range.first, {}, [](const CodePointRange& existing) { return existing.last + 1; });
    auto end = touching;
    while (end != rangeList.end() && end->first <= range.last + 1) {
        range.first = std::min(range.first, end->first);
        range.last = std::max(range.last, end->last);
        ++end;
    }
    if (touching == end) {
        rangeList.insert(touching, range);
        return;
    }
    *touching = range;
    rangeList.erase(touching + 1, end);
}

void CodePointSet::addAll(const CodePointSet& other)
{
    if (other.rangeList.empty()) {
        return;
    }
    std::vector<CodePointRange> merged;
    merged.reserve(rangeList.size() + other.rangeList.size());
    auto left = rangeList.begin();
    auto right = other.rangeList.begin();
    while (left != rangeList.end() || right != other.rangeList.end()) {
        const bool takeLeft = right == other.rangeList.end() || (left != rangeList.end() && left->first <= right->first);
        const CodePointRange next = takeLeft ? *left++ : *right++;
        if (!merged.empty() && next.first <= merged.back().last + 1) {
            merged.back().last = std::max(merged.back().last, next.last);
        } else {
            merged.push_back(next);
        }
    }
    rangeList = std::move(merged);
}

CodePointSet CodePointSet::complemented() const
{
    CodePointSet complement;
    char32_t next = 0;
    for (const CodePointRange& range : rangeList) {
        if (range.first > next) {
            complement.addRange(next, range.first - 1);
        }
        next = range.last + 1;
    }
    if (next <= maximumCodePoint) {
        complement.addRange(next, maximumCodePoint);
    }
    return complement;
}

CodePointSet CodePointSet::withEveryCase() const
{
    std::vector<char32_t> partners;
    const auto collectOrbit = [&](char32_t source) {
        if (!contains(source)) {
            return;
        }
        for (char32_t member = nextInCaseOrbit(source); member != source; member = nextInCaseOrbit(member)) {
            partners.push_back(member);
        }
    };
    visitRunSources(simpleUppercaseRuns(), collectOrbit);
    visitRunSources(simpleLowercaseRuns(), collectOrbit);
    for (const CodePointPair& exception : caseOrbitExceptions()) {
        collectOrbit(exception.source);
    }
    std::ranges::sort(partners);
    CodePointSet additions;
    for (const char32_t partner : partners) {
        if (!additions.rangeList.empty() && partner <= additions.rangeList.back().last + 1) {
            additions.rangeList.back().last = std::max(additions.rangeList.back().last, partner);
        } else {
            additions.rangeList.push_back(CodePointRange{partner, partner});
        }
    }
    CodePointSet expanded = *this;
    expanded.addAll(additions);
    return expanded;
}

bool CodePointSet::contains(char32_t codePoint) const
{
    const auto found = std::ranges::upper_bound(rangeList, codePoint, {}, &CodePointRange::first);
    return found != rangeList.begin() && std::prev(found)->last >= codePoint;
}

std::optional<char32_t> CodePointSet::onlyCodePoint() const
{
    if (rangeList.size() == 1 && rangeList.front().first == rangeList.front().last) {
        return rangeList.front().first;
    }
    return std::nullopt;
}

ByteSet CodePointSet::asciiBytes() const
{
    ByteSet bytes;
    for (const CodePointRange& range : rangeList) {
        if (range.first >= 0x80) {
            break;
        }
        bytes.addRange(static_cast<unsigned char>(range.first), static_cast<unsigned char>(std::min<char32_t>(range.last, 0x7F)));
    }
    return bytes;
}

ByteSet CodePointSet::leadBytes() const
{
    ByteSet bytes = asciiBytes();
    for (const CodePointRange& range : rangeList) {
        char32_t first = std::max<char32_t>(range.first, 0x80);
        while (first <= range.last) {
            const char32_t lastOfLength = first < 0x800 ? 0x7FF : first < 0x10000 ? 0xFFFF : maximumCodePoint;
            const char32_t last = std::min(range.last, lastOfLength);
            bytes.addRange(static_cast<unsigned char>(encodeUtf8(first).front()), static_cast<unsigned char>(encodeUtf8(last).front()));
            first = last + 1;
        }
    }
    return bytes;
}

ByteSet CodePointSet::encodedBytes() const
{
    ByteSet bytes = leadBytes();
    if (!isAscii()) {
        bytes.addRange(0x80, 0xBF);
    }
    return bytes;
}

std::size_t CodePointSet::shortestEncoding() const
{
    return rangeList.empty() ? 1 : encodedLengthOf(rangeList.front().first);
}

std::size_t CodePointSet::longestEncoding() const
{
    return rangeList.empty() ? 1 : encodedLengthOf(rangeList.back().last);
}

std::vector<std::vector<ByteSet>> CodePointSet::utf8Sequences() const
{
    std::vector<std::vector<ByteSet>> sequences;
    std::vector<CodePointRange> pending;
    for (const CodePointRange& range : rangeList) {
        pending.push_back(range);
        while (!pending.empty()) {
            const CodePointRange current = pending.back();
            pending.pop_back();
            if (const auto halves = splitForUtf8(current)) {
                pending.push_back(halves->second);
                pending.push_back(halves->first);
                continue;
            }
            const std::string first = encodeUtf8(current.first);
            const std::string last = encodeUtf8(current.last);
            std::vector<ByteSet> sequence;
            for (std::size_t index = 0; index < first.size(); ++index) {
                sequence.push_back(ByteSet::range(static_cast<unsigned char>(first[index]), static_cast<unsigned char>(last[index])));
            }
            sequences.push_back(std::move(sequence));
        }
    }
    return sequences;
}

char32_t CodePointSet::pickPreferringPrintable(std::uint64_t choice) const
{
    const ByteSet ascii = asciiBytes();
    if (ascii.intersects(ByteSet::range(0x20, 0x7E))) {
        return ascii.pickPreferringPrintable(choice);
    }
    std::vector<char32_t> candidates;
    for (const CodePointRange& range : rangeList) {
        for (char32_t codePoint = range.first; codePoint <= range.last && candidates.size() < pickedCandidateLimit; ++codePoint) {
            if (isDisplayable(codePoint)) {
                candidates.push_back(codePoint);
            }
        }
        if (candidates.size() >= pickedCandidateLimit) {
            break;
        }
    }
    if (candidates.empty()) {
        return rangeList.empty() ? 0 : rangeList.front().first;
    }
    return candidates[static_cast<std::size_t>(choice % candidates.size())];
}

std::string CodePointSet::describe() const
{
    if (*this == everyCodePoint()) {
        return "any character";
    }
    if (*this == of('\n').complemented()) {
        return "any character except \\n";
    }
    if (const auto single = onlyCodePoint()) {
        return std::format("'{}'", *single < 0x80 ? describeByte(static_cast<unsigned char>(*single)) : describeCodePointInsideClass(*single));
    }
    if (*this == unicodeWordCodePoints()) {
        return "a word character \\w";
    }
    if (*this == unicodeWordCodePoints().complemented()) {
        return "a character other than a word character (\\W)";
    }
    if (*this == unicodeWhitespaceCodePoints()) {
        return "a whitespace \\s";
    }
    if (*this == unicodeWhitespaceCodePoints().complemented()) {
        return "a character other than a whitespace (\\S)";
    }
    if (*this == fromAsciiBytes(ByteSet::digits()).complemented()) {
        return "a character other than a digit (\\D)";
    }
    std::size_t memberCount = 0;
    for (const CodePointRange& range : rangeList) {
        memberCount += range.last - range.first + 1;
    }
    const bool showComplement = memberCount > (maximumCodePoint + 1) / 2;
    const CodePointSet shown = showComplement ? complemented() : *this;
    std::string description = showComplement ? "[^" : "[";
    std::size_t rangeIndex = 0;
    for (const CodePointRange& range : shown.rangeList) {
        if (rangeIndex++ == describedRangeLimit) {
            description += "…";
            break;
        }
        description += describeCodePointInsideClass(range.first);
        if (range.last >= range.first + 2) {
            description += '-';
        }
        if (range.last != range.first) {
            description += describeCodePointInsideClass(range.last);
        }
    }
    description += ']';
    return description;
}

std::optional<CodePointSet> unicodePropertyNamed(std::string_view name)
{
    const std::string normalized = normalizedPropertyName(name);
    if (normalized == "ascii") {
        return CodePointSet::range(0, 0x7F);
    }
    if (normalized == "whitespace" || normalized == "space" || normalized == "wspace") {
        return unicodeWhitespaceCodePoints();
    }
    const auto alias = std::ranges::find(generalCategoryAliases, normalized, &PropertyAlias::name);
    if (alias == std::end(generalCategoryAliases)) {
        return std::nullopt;
    }
    std::vector<GeneralCategory> categories;
    for (unsigned category = 0; category < 30; ++category) {
        if ((alias->categoryMask >> category) & 1) {
            categories.push_back(static_cast<GeneralCategory>(category));
        }
    }
    return CodePointSet::ofGeneralCategories(categories);
}

const CodePointSet& unicodeWordCodePoints()
{
    static const CodePointSet word = CodePointSet::ofGeneralCategories(std::array{Lu, Ll, Lt, Lm, Lo, Mn, Mc, Me, Nd, Pc});
    return word;
}

const CodePointSet& unicodeWhitespaceCodePoints()
{
    static const CodePointSet whitespace = [] {
        CodePointSet set;
        for (const CodePointRange& range : whiteSpaceRanges) {
            set.addRange(range.first, range.last);
        }
        return set;
    }();
    return whitespace;
}

CodePointMatcher::CodePointMatcher(CodePointSet codePoints)
    : memberSet(std::move(codePoints))
    , asciiMembers(memberSet.asciiBytes())
{
    std::size_t twoByteMemberCount = 0;
    for (const CodePointRange& range : memberSet.ranges()) {
        if (range.last < 0x80) {
            continue;
        }
        const char32_t first = std::max<char32_t>(range.first, 0x80);
        for (char32_t codePoint = first; codePoint <= std::min<char32_t>(range.last, 0x7FF); ++codePoint) {
            twoByteMembers[(codePoint - 0x80) >> 6] |= std::uint64_t{1} << ((codePoint - 0x80) & 63);
            ++twoByteMemberCount;
        }
        if (range.last >= 0x800) {
            longRanges.push_back(CodePointRange{std::max<char32_t>(first, 0x800), range.last});
        }
    }
    const std::vector<CodePointRange> everyLongCodePoint{{0x800, firstSurrogate - 1}, {lastSurrogate + 1, maximumCodePoint}};
    everyWideMember = twoByteMemberCount == 0x800 - 0x80 && longRanges == everyLongCodePoint;
}

}
