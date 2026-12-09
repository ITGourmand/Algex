#include "Algex/PatternSyntax.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>

namespace Algex {

namespace {

bool isAsciiDigit(char character)
{
    return character >= '0' && character <= '9';
}

bool isAsciiLetter(char character)
{
    return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z');
}

bool isAsciiAlphanumeric(char character)
{
    return isAsciiLetter(character) || isAsciiDigit(character);
}

int hexadecimalValue(char character)
{
    if (isAsciiDigit(character)) {
        return character - '0';
    }
    if (character >= 'a' && character <= 'f') {
        return character - 'a' + 10;
    }
    if (character >= 'A' && character <= 'F') {
        return character - 'A' + 10;
    }
    return -1;
}

bool isRepeatable(PatternNodeKind kind)
{
    switch (kind) {
    case PatternNodeKind::Literal:
    case PatternNodeKind::ByteClass:
    case PatternNodeKind::CodePointClass:
    case PatternNodeKind::Group:
    case PatternNodeKind::BackReference:
    case PatternNodeKind::ExpressionReference:
    case PatternNodeKind::SubroutineCall:
    case PatternNodeKind::AtomicGroup:
    case PatternNodeKind::ListPop:
        return true;
    default:
        return false;
    }
}

bool startsQuantifier(char character)
{
    return character == '*' || character == '+' || character == '?' || character == '{';
}

struct PosixClass {
    std::string_view name;
    ByteSet (*build)();
};

ByteSet posixAlpha()
{
    ByteSet set = ByteSet::range('a', 'z');
    set.addRange('A', 'Z');
    return set;
}

ByteSet posixAlphanumeric()
{
    ByteSet set = posixAlpha();
    set.addAll(ByteSet::digits());
    return set;
}

ByteSet posixPunctuation()
{
    ByteSet set = ByteSet::range('!', '/');
    set.addRange(':', '@');
    set.addRange('[', '`');
    set.addRange('{', '~');
    return set;
}

ByteSet posixHexadecimal()
{
    ByteSet set = ByteSet::digits();
    set.addRange('a', 'f');
    set.addRange('A', 'F');
    return set;
}

ByteSet posixBlank()
{
    ByteSet set = ByteSet::of(' ');
    set.add('\t');
    return set;
}

ByteSet posixControl()
{
    ByteSet set = ByteSet::range(0x00, 0x1F);
    set.add(0x7F);
    return set;
}

constexpr std::array posixClasses{
    PosixClass{"alpha", posixAlpha},
    PosixClass{"digit", ByteSet::digits},
    PosixClass{"alnum", posixAlphanumeric},
    PosixClass{"upper", [] { return ByteSet::range('A', 'Z'); }},
    PosixClass{"lower", [] { return ByteSet::range('a', 'z'); }},
    PosixClass{"space", ByteSet::whitespace},
    PosixClass{"blank", posixBlank},
    PosixClass{"punct", posixPunctuation},
    PosixClass{"xdigit", posixHexadecimal},
    PosixClass{"word", ByteSet::wordCharacters},
    PosixClass{"cntrl", posixControl},
    PosixClass{"print", [] { return ByteSet::range(0x20, 0x7E); }},
    PosixClass{"graph", [] { return ByteSet::range(0x21, 0x7E); }},
};

std::optional<ByteSet> shorthandClass(char letter)
{
    switch (letter) {
    case 'd':
        return ByteSet::digits();
    case 'D':
        return ByteSet::digits().complemented();
    case 'w':
        return ByteSet::wordCharacters();
    case 'W':
        return ByteSet::wordCharacters().complemented();
    case 's':
        return ByteSet::whitespace();
    case 'S':
        return ByteSet::whitespace().complemented();
    default:
        return std::nullopt;
    }
}

std::optional<unsigned char> controlEscape(char letter)
{
    switch (letter) {
    case 'n':
        return '\n';
    case 'r':
        return '\r';
    case 't':
        return '\t';
    case 'f':
        return '\f';
    case 'v':
        return '\v';
    case 'a':
        return 0x07;
    case 'e':
        return 0x1B;
    case '0':
        return '\0';
    default:
        return std::nullopt;
    }
}

}

NodeIndex PatternSyntax::addNode(PatternNode node)
{
    nodes.push_back(std::move(node));
    return static_cast<NodeIndex>(nodes.size() - 1);
}

std::uint32_t PatternSyntax::addExpression(ExpressionTree tree, ExpressionRole role)
{
    expressions.push_back(EmbeddedExpression{std::move(tree), role});
    return static_cast<std::uint32_t>(expressions.size() - 1);
}

PatternParser::PatternParser(std::string_view patternText, PatternOptions options)
    : pattern(patternText)
    , flags{options.caseInsensitive, options.multiline, options.dotMatchesNewline, options.extendedSyntax, options.unicode}
{
}

std::expected<PatternSyntax, CompileError> PatternParser::parse()
{
    try {
        syntax.root = parseAlternation();
        syntax.patternRoot = syntax.root;
        if (!atEnd()) {
            fail(position, "`)` without a matching `(`");
        }
        resolveBackReferences();
        resolveSubroutineCalls();
        syntax.textInCodePoints = flags.unicode;
        return std::move(syntax);
    } catch (const ParseFailure& failure) {
        return std::unexpected(failure.error);
    }
}

std::expected<void, CompileError> PatternParser::attachExternalCondition(PatternSyntax& syntax, std::string_view conditionText)
{
    ExpressionParser expressionParser(conditionText, 0, ErrorSource::Condition);
    auto condition = expressionParser.parse();
    if (!condition) {
        return std::unexpected(condition.error());
    }
    if (expressionParser.endPosition() != conditionText.size()) {
        return std::unexpected(CompileError(ErrorSource::Condition, expressionParser.endPosition(), "unexpected character after the condition"));
    }
    PatternNode conditionNode;
    conditionNode.kind = PatternNodeKind::Condition;
    conditionNode.expressionIndex = syntax.addExpression(std::move(*condition), ExpressionRole::Condition);
    const NodeIndex conditionIndex = syntax.addNode(std::move(conditionNode));
    PatternNode sequence;
    sequence.kind = PatternNodeKind::Sequence;
    sequence.children = {syntax.root, conditionIndex};
    sequence.sourceStart = syntax.node(syntax.root).sourceStart;
    sequence.sourceEnd = syntax.node(syntax.root).sourceEnd;
    syntax.root = syntax.addNode(std::move(sequence));
    return {};
}

NodeIndex PatternParser::parseAlternation()
{
    if (++groupNesting > maximumGroupNesting + 1) {
        failNestedTooDeeply();
    }
    const std::size_t start = position;
    std::vector<NodeIndex> branches{parseSequence()};
    while (isAt('|')) {
        ++position;
        branches.push_back(parseSequence());
    }
    --groupNesting;
    if (branches.size() == 1) {
        return branches.front();
    }
    return addCompositeNode(PatternNodeKind::Alternation, std::move(branches), start);
}

void PatternParser::failNestedTooDeeply() const
{
    fail(position, std::format("groups nested too deeply ({} levels at most)", maximumGroupNesting));
}

NodeIndex PatternParser::addCompositeNode(PatternNodeKind kind, std::vector<NodeIndex> children, std::size_t start)
{
    PatternNode composite;
    composite.kind = kind;
    composite.children = std::move(children);
    composite.sourceStart = start;
    composite.sourceEnd = position;
    return addNode(std::move(composite));
}

void PatternParser::appendSequenceElement(std::vector<NodeIndex>& elements, NodeIndex element)
{
    const PatternNode& added = syntax.nodes[element];
    if (added.kind == PatternNodeKind::Empty) {
        return;
    }
    if (!elements.empty()) {
        PatternNode& previous = syntax.nodes[elements.back()];
        if (previous.kind == PatternNodeKind::Literal && added.kind == PatternNodeKind::Literal && previous.caseInsensitive == added.caseInsensitive) {
            previous.literalBytes += added.literalBytes;
            previous.sourceEnd = added.sourceEnd;
            return;
        }
    }
    elements.push_back(element);
}

NodeIndex PatternParser::parseSequence()
{
    const std::size_t start = position;
    std::vector<NodeIndex> elements;
    for (;;) {
        skipIgnorableWhitespace();
        const auto atom = parseAtom();
        if (!atom) {
            break;
        }
        appendSequenceElement(elements, applyQuantifiers(*atom));
    }
    if (elements.size() == 1) {
        return elements.front();
    }
    const PatternNodeKind kind = elements.empty() ? PatternNodeKind::Empty : PatternNodeKind::Sequence;
    return addCompositeNode(kind, std::move(elements), start);
}

std::optional<NodeIndex> PatternParser::parseAtom()
{
    if (atEnd() || pattern[position] == '|' || pattern[position] == ')') {
        return std::nullopt;
    }
    if (pattern[position] == '(') {
        const std::size_t start = position++;
        return parseParenthesizedConstruct(start);
    }
    return parseSimpleAtom();
}

NodeIndex PatternParser::parseSimpleAtom()
{
    const std::size_t start = position;
    const char current = pattern[position];
    switch (current) {
    case '[':
        ++position;
        return parseBracketClass(start);
    case '.':
        ++position;
        if (flags.unicode) {
            return makeCodePointClass(flags.dotMatchesNewline ? CodePointSet::everyCodePoint() : CodePointSet::of('\n').complemented(), start);
        }
        return makeByteClass(flags.dotMatchesNewline ? ByteSet::everyByte() : ByteSet::everyByteExceptNewline(), start);
    case '^':
        ++position;
        return makeAnchor(flags.multiline ? AnchorKind::StartOfLine : AnchorKind::StartOfText, start);
    case '$':
        ++position;
        return makeAnchor(flags.multiline ? AnchorKind::EndOfLine : AnchorKind::EndOfText, start);
    case '\\':
        ++position;
        return parseEscapeAtom(start);
    case '*':
    case '+':
    case '?':
        fail(start, "quantifier with nothing to repeat");
    case '{':
        fail(start, "unexpected `{`: put it after an element to repeat, or write \\{ for a literal brace");
    default:
        if (flags.unicode && static_cast<unsigned char>(current) >= 0x80) {
            return makeCodePointLiteral(decodePatternCodePoint(start), start);
        }
        ++position;
        return makeLiteral(static_cast<unsigned char>(current), start);
    }
}

NodeIndex PatternParser::parseParenthesizedConstruct(std::size_t start)
{
    GroupOpening opening;
    const GroupOpeningOutcome outcome = readGroupOpening(start, opening);
    if (outcome == GroupOpeningOutcome::OtherConstruct) {
        return parseUnscopedParenthesizedConstruct(start);
    }
    if (outcome == GroupOpeningOutcome::FlagChange) {
        return addCompositeNode(PatternNodeKind::Empty, {}, start);
    }
    const ActiveFlags enclosingFlags = flags;
    flags = opening.flags;
    const NodeIndex inner = parseAlternation();
    if (!consume(")")) {
        failUnclosedGroup(start);
    }
    flags = enclosingFlags;
    return addGroupNode(opening, inner, start);
}

void PatternParser::failUnclosedGroup(std::size_t start) const
{
    fail(start, "missing `)` to close this group");
}

PatternParser::GroupOpeningOutcome PatternParser::readGroupOpening(std::size_t start, GroupOpening& opening)
{
    opening.flags = flags;
    if (!consume("?")) {
        opening.captureGroup = ++syntax.captureGroupCount;
        syntax.captureGroupNames.emplace_back();
        return GroupOpeningOutcome::ScopedGroup;
    }
    if (consume(":")) {
        return GroupOpeningOutcome::ScopedGroup;
    }
    if (consume("<=") || consume("<!")) {
        opening.kind = PatternNodeKind::LookAround;
        opening.lookAround = pattern[position - 1] == '=' ? LookAroundKind::PositiveLookBehind : LookAroundKind::NegativeLookBehind;
        return GroupOpeningOutcome::ScopedGroup;
    }
    if (consume("<-")) {
        opening.kind = PatternNodeKind::ListPop;
        const std::size_t nameStart = position;
        opening.referencedGroupName = readGroupName();
        if (!consume(">")) {
            fail(position, "`>` expected after the name of the list to pop");
        }
        if (isAsciiDigit(opening.referencedGroupName.front())) {
            fail(nameStart, "a list name must start with a letter or `_`");
        }
        return GroupOpeningOutcome::ScopedGroup;
    }
    if (consume("<") || consume("P<")) {
        const std::size_t nameStart = position;
        std::string name = parseCaptureGroupName();
        opening.capturesIntoList = consume("[]");
        opening.declaredConversion = parseCaptureConversion();
        if (isAsciiDigit(name.front())) {
            fail(nameStart, "a group name must start with a letter or `_`");
        }
        if (std::ranges::find(syntax.captureGroupNames, name) != syntax.captureGroupNames.end()) {
            fail(nameStart, std::format("the group `{}` is already defined", name));
        }
        opening.captureGroup = ++syntax.captureGroupCount;
        syntax.captureGroupNames.push_back(std::move(name));
        return GroupOpeningOutcome::ScopedGroup;
    }
    if (consume("=") || consume("!")) {
        opening.kind = PatternNodeKind::LookAround;
        opening.lookAround = pattern[position - 1] == '=' ? LookAroundKind::PositiveLookAhead : LookAroundKind::NegativeLookAhead;
        return GroupOpeningOutcome::ScopedGroup;
    }
    if (consume(">")) {
        opening.kind = PatternNodeKind::AtomicGroup;
        return GroupOpeningOutcome::ScopedGroup;
    }
    if (isAt('{') || isAt('#') || isAt('R') || isAt('&') || isAsciiDigit(peek()) || pattern.substr(position).starts_with("P>") || pattern.substr(position).starts_with("P=")) {
        return GroupOpeningOutcome::OtherConstruct;
    }
    return readFlagConstruct(start, opening);
}

NodeIndex PatternParser::parseUnscopedParenthesizedConstruct(std::size_t start)
{
    if (consume("{")) {
        return parseConditionConstruct(start);
    }
    if (consume("#")) {
        const std::size_t closing = pattern.find(')', position);
        if (closing == std::string_view::npos) {
            fail(start, "unclosed comment `(?#`");
        }
        position = closing + 1;
        PatternNode comment;
        comment.sourceStart = start;
        comment.sourceEnd = position;
        return addNode(std::move(comment));
    }
    if (consume("P=")) {
        PatternNode reference;
        reference.kind = PatternNodeKind::BackReference;
        reference.referencedGroupName = parseGroupName(')');
        reference.caseInsensitive = flags.caseInsensitive;
        reference.sourceStart = start;
        reference.sourceEnd = position;
        return addNode(std::move(reference));
    }
    return parseSubroutineCall(start);
}

NodeIndex PatternParser::addGroupNode(GroupOpening& opening, NodeIndex inner, std::size_t start)
{
    PatternNode group;
    group.kind = opening.kind;
    group.lookAround = opening.lookAround;
    group.captureGroup = opening.captureGroup;
    group.capturesIntoList = opening.capturesIntoList;
    group.declaredConversion = opening.declaredConversion;
    group.referencedGroupName = std::move(opening.referencedGroupName);
    group.children = {inner};
    group.sourceStart = start;
    group.sourceEnd = position;
    return addNode(std::move(group));
}

NodeIndex PatternParser::parseConditionConstruct(std::size_t start)
{
    ExpressionTree condition = parseEmbeddedExpression("the condition");
    if (!consume(")")) {
        fail(position, "`)` expected after `}`");
    }
    PatternNode conditionNode;
    conditionNode.kind = PatternNodeKind::Condition;
    conditionNode.expressionIndex = syntax.addExpression(std::move(condition), ExpressionRole::Condition);
    conditionNode.sourceStart = start;
    conditionNode.sourceEnd = position;
    return addNode(std::move(conditionNode));
}

NodeIndex PatternParser::parseExpressionReference(std::size_t start)
{
    ExpressionTree value = parseEmbeddedExpression("the \\k{...} expression");
    PatternNode reference;
    reference.kind = PatternNodeKind::ExpressionReference;
    reference.expressionIndex = syntax.addExpression(std::move(value), ExpressionRole::MatchedValue);
    reference.caseInsensitive = flags.caseInsensitive;
    reference.sourceStart = start;
    reference.sourceEnd = position;
    return addNode(std::move(reference));
}

NodeIndex PatternParser::parseSubroutineCall(std::size_t start)
{
    PatternNode call;
    call.kind = PatternNodeKind::SubroutineCall;
    if (consume("R")) {
        call.captureGroup = 0;
    } else if (consume("&") || consume("P>")) {
        call.referencedGroupName = readGroupName();
    } else {
        const std::size_t digitsStart = position;
        while (isAsciiDigit(peek())) {
            ++position;
        }
        if (std::from_chars(pattern.data() + digitsStart, pattern.data() + position, call.captureGroup).ec != std::errc{}) {
            fail(digitsStart, "group number too large");
        }
    }
    if (!consume(")")) {
        fail(position, "`)` expected to close the recursive call");
    }
    call.sourceStart = start;
    call.sourceEnd = position;
    return addNode(std::move(call));
}

ExpressionTree PatternParser::parseEmbeddedExpression(std::string_view closingContext)
{
    ExpressionParser expressionParser(pattern, position, ErrorSource::Pattern);
    auto expression = expressionParser.parse();
    if (!expression) {
        throw ParseFailure{expression.error()};
    }
    position = expressionParser.endPosition();
    if (!consume("}")) {
        fail(position, std::format("`}}` expected to close {}", closingContext));
    }
    return std::move(*expression);
}

PatternParser::GroupOpeningOutcome PatternParser::readFlagConstruct(std::size_t start, GroupOpening& opening)
{
    ActiveFlags modified = flags;
    bool enabling = true;
    bool sawOption = false;
    while (!atEnd() && pattern[position] != ')' && pattern[position] != ':') {
        const char option = pattern[position];
        if (option == '-' && enabling) {
            enabling = false;
            ++position;
            continue;
        }
        switch (option) {
        case 'i':
            modified.caseInsensitive = enabling;
            break;
        case 'm':
            modified.multiline = enabling;
            break;
        case 's':
            modified.dotMatchesNewline = enabling;
            break;
        case 'x':
            modified.extendedSyntax = enabling;
            break;
        case 'u':
            modified.unicode = enabling;
            break;
        default:
            fail(position, std::format("unknown construct `(?{}` (options: i, m, s, x, u)", option));
        }
        sawOption = true;
        ++position;
    }
    if (atEnd()) {
        fail(start, "unclosed construct `(?`");
    }
    if (!sawOption) {
        fail(start, "construct `(?` without any option");
    }
    if (consume(")")) {
        flags = modified;
        return GroupOpeningOutcome::FlagChange;
    }
    ++position;
    opening.flags = modified;
    return GroupOpeningOutcome::ScopedGroup;
}

NodeIndex PatternParser::parseEscapeAtom(std::size_t start)
{
    if (atEnd()) {
        fail(start, "trailing `\\` with nothing to escape");
    }
    const char escaped = pattern[position++];
    if (flags.unicode) {
        if (const auto shorthand = parseUnicodeShorthand(escaped, start)) {
            return makeUnicodeShorthandClass(*shorthand, start);
        }
    } else if (escaped == 'p' || escaped == 'P') {
        fail(start, std::format("\\{} needs the Unicode mode (remove (?-u) or the bytes option)", escaped));
    }
    if (const auto shorthand = shorthandClass(escaped)) {
        return makeByteClass(*shorthand, start);
    }
    if (const auto control = controlEscape(escaped)) {
        return makeLiteral(*control, start);
    }
    switch (escaped) {
    case 'b':
        return makeAnchor(flags.unicode ? AnchorKind::UnicodeWordBoundary : AnchorKind::WordBoundary, start);
    case 'B':
        return makeAnchor(flags.unicode ? AnchorKind::NotUnicodeWordBoundary : AnchorKind::NotWordBoundary, start);
    case 'A':
        return makeAnchor(AnchorKind::StartOfText, start);
    case 'z':
        return makeAnchor(AnchorKind::EndOfText, start);
    case 'Z':
        return makeAnchor(AnchorKind::EndOfTextOrFinalNewline, start);
    case 'x': {
        if (const auto codePoint = parseCodePointEscape(escaped, start)) {
            return makeCodePointLiteral(*codePoint, start);
        }
        const unsigned char byte = parseHexadecimalByte(start);
        return flags.unicode ? makeCodePointLiteral(byte, start) : makeLiteral(byte, start);
    }
    case 'u':
        return makeCodePointLiteral(*parseCodePointEscape(escaped, start), start);
    case 'k': {
        if (consume("{")) {
            return parseExpressionReference(start);
        }
        if (!consume("<")) {
            fail(position, "`<` or `{` expected after \\k");
        }
        PatternNode reference;
        reference.kind = PatternNodeKind::BackReference;
        reference.referencedGroupName = parseGroupName('>');
        reference.caseInsensitive = flags.caseInsensitive;
        reference.sourceStart = start;
        reference.sourceEnd = position;
        return addNode(std::move(reference));
    }
    default:
        break;
    }
    if (escaped >= '1' && escaped <= '9') {
        PatternNode reference;
        reference.kind = PatternNodeKind::BackReference;
        reference.captureGroup = static_cast<std::uint32_t>(escaped - '0');
        reference.caseInsensitive = flags.caseInsensitive;
        reference.sourceStart = start;
        reference.sourceEnd = position;
        return addNode(std::move(reference));
    }
    if (isAsciiAlphanumeric(escaped)) {
        fail(start, std::format("unknown escape `\\{}`", escaped));
    }
    if (flags.unicode && static_cast<unsigned char>(escaped) >= 0x80) {
        return makeCodePointLiteral(decodePatternCodePoint(position - 1), start);
    }
    return makeLiteral(static_cast<unsigned char>(escaped), start);
}

NodeIndex PatternParser::parseBracketClass(std::size_t start)
{
    const bool negated = consume("^");
    if (flags.unicode) {
        return parseUnicodeBracketClass(start, negated);
    }
    ByteSet set;
    bool firstElement = true;
    for (;;) {
        if (atEnd()) {
            fail(start, "missing `]` to close the class");
        }
        if (isAt(']') && !firstElement) {
            ++position;
            break;
        }
        firstElement = false;
        const std::size_t elementStart = position;
        const ClassElement lower = parseClassElement();
        if (lower.isSet) {
            set.addAll(lower.set);
            continue;
        }
        if (isAt('-') && peek(1) != ']' && position + 1 < pattern.size()) {
            ++position;
            const ClassElement upper = parseClassElement();
            if (upper.isSet) {
                fail(elementStart, "a range cannot end with a class such as \\d");
            }
            if (upper.byte < lower.byte) {
                fail(elementStart, "reversed range (the left bound must be the smaller one)");
            }
            set.addRange(lower.byte, upper.byte);
            continue;
        }
        set.add(lower.byte);
    }
    if (flags.caseInsensitive) {
        set = set.withBothLetterCases();
    }
    if (negated) {
        set = set.complemented();
    }
    PatternNode byteClass;
    byteClass.kind = PatternNodeKind::ByteClass;
    byteClass.byteSet = set;
    byteClass.sourceStart = start;
    byteClass.sourceEnd = position;
    return addNode(std::move(byteClass));
}

PatternParser::ClassElement PatternParser::parseClassElement()
{
    const std::size_t start = position;
    const char current = pattern[position];
    if (current == '[' && peek(1) == ':') {
        const std::size_t closing = pattern.find(":]", position + 2);
        if (closing != std::string_view::npos) {
            const std::string_view name = pattern.substr(position + 2, closing - position - 2);
            const auto found = std::ranges::find(posixClasses, name, &PosixClass::name);
            if (found == posixClasses.end()) {
                fail(start, std::format("unknown POSIX class `[:{}:]`", name));
            }
            position = closing + 2;
            return ClassElement{true, found->build(), 0};
        }
    }
    ++position;
    if (current != '\\') {
        return ClassElement{false, {}, static_cast<unsigned char>(current)};
    }
    if (atEnd()) {
        fail(start, "missing `]` to close the class");
    }
    const char escaped = pattern[position++];
    if (const auto shorthand = shorthandClass(escaped)) {
        return ClassElement{true, *shorthand, 0};
    }
    if (const auto control = controlEscape(escaped)) {
        return ClassElement{false, {}, *control};
    }
    if (escaped == 'b') {
        return ClassElement{false, {}, 0x08};
    }
    if (const auto codePoint = parseCodePointEscape(escaped, start)) {
        if (*codePoint >= 0x80) {
            fail(start, "a character beyond ASCII inside a class needs the Unicode mode (remove (?-u) or the bytes option)");
        }
        return ClassElement{false, {}, static_cast<unsigned char>(*codePoint)};
    }
    if (escaped == 'x') {
        return ClassElement{false, {}, parseHexadecimalByte(start)};
    }
    if (isAsciiAlphanumeric(escaped)) {
        fail(start, std::format("unknown escape `\\{}` in a class", escaped));
    }
    return ClassElement{false, {}, static_cast<unsigned char>(escaped)};
}

NodeIndex PatternParser::parseUnicodeBracketClass(std::size_t start, bool negated)
{
    CodePointSet set;
    bool firstElement = true;
    for (;;) {
        if (atEnd()) {
            fail(start, "missing `]` to close the class");
        }
        if (isAt(']') && !firstElement) {
            ++position;
            break;
        }
        firstElement = false;
        const std::size_t elementStart = position;
        const CodePointClassElement lower = parseUnicodeClassElement();
        if (lower.isSet) {
            set.addAll(lower.set);
            continue;
        }
        if (isAt('-') && peek(1) != ']' && position + 1 < pattern.size()) {
            ++position;
            const CodePointClassElement upper = parseUnicodeClassElement();
            if (upper.isSet) {
                fail(elementStart, "a range cannot end with a class such as \\d");
            }
            if (upper.codePoint < lower.codePoint) {
                fail(elementStart, "reversed range (the left bound must be the smaller one)");
            }
            set.addRange(lower.codePoint, upper.codePoint);
            continue;
        }
        set.add(lower.codePoint);
    }
    if (flags.caseInsensitive) {
        set = set.withEveryCase();
    }
    return makeCodePointClass(negated ? set.complemented() : set, start);
}

PatternParser::CodePointClassElement PatternParser::parseUnicodeClassElement()
{
    const std::size_t start = position;
    const char current = pattern[position];
    if (current == '[' && peek(1) == ':') {
        const std::size_t closing = pattern.find(":]", position + 2);
        if (closing != std::string_view::npos) {
            const std::string_view name = pattern.substr(position + 2, closing - position - 2);
            const auto found = std::ranges::find(posixClasses, name, &PosixClass::name);
            if (found == posixClasses.end()) {
                fail(start, std::format("unknown POSIX class `[:{}:]`", name));
            }
            position = closing + 2;
            return CodePointClassElement{true, CodePointSet::fromAsciiBytes(found->build()), 0};
        }
    }
    if (current != '\\') {
        if (static_cast<unsigned char>(current) >= 0x80) {
            return CodePointClassElement{false, {}, decodePatternCodePoint(start)};
        }
        ++position;
        return CodePointClassElement{false, {}, static_cast<unsigned char>(current)};
    }
    ++position;
    if (atEnd()) {
        fail(start, "missing `]` to close the class");
    }
    const char escaped = pattern[position++];
    if (const auto shorthand = parseUnicodeShorthand(escaped, start)) {
        return CodePointClassElement{true, shorthand->negated ? shorthand->positiveSet.complemented() : shorthand->positiveSet, 0};
    }
    if (const auto shorthand = shorthandClass(escaped)) {
        return CodePointClassElement{true, CodePointSet::fromAsciiBytes(*shorthand), 0};
    }
    if (const auto control = controlEscape(escaped)) {
        return CodePointClassElement{false, {}, *control};
    }
    if (escaped == 'b') {
        return CodePointClassElement{false, {}, 0x08};
    }
    if (const auto codePoint = parseCodePointEscape(escaped, start)) {
        return CodePointClassElement{false, {}, *codePoint};
    }
    if (escaped == 'x') {
        return CodePointClassElement{false, {}, parseHexadecimalByte(start)};
    }
    if (static_cast<unsigned char>(escaped) >= 0x80) {
        return CodePointClassElement{false, {}, decodePatternCodePoint(position - 1)};
    }
    if (isAsciiAlphanumeric(escaped)) {
        fail(start, std::format("unknown escape `\\{}` in a class", escaped));
    }
    return CodePointClassElement{false, {}, static_cast<unsigned char>(escaped)};
}

std::optional<PatternParser::UnicodeShorthand> PatternParser::parseUnicodeShorthand(char escaped, std::size_t escapeStart)
{
    switch (escaped) {
    case 'w':
    case 'W':
        return UnicodeShorthand{unicodeWordCodePoints(), escaped == 'W'};
    case 's':
    case 'S':
        return UnicodeShorthand{unicodeWhitespaceCodePoints(), escaped == 'S'};
    case 'D':
        return UnicodeShorthand{CodePointSet::fromAsciiBytes(ByteSet::digits()), true};
    case 'p':
    case 'P': {
        bool negated = escaped == 'P';
        CodePointSet set = parseUnicodePropertyName(escapeStart, negated);
        return UnicodeShorthand{std::move(set), negated};
    }
    default:
        return std::nullopt;
    }
}

CodePointSet PatternParser::parseUnicodePropertyName(std::size_t escapeStart, bool& negated)
{
    std::string_view name;
    if (consume("{")) {
        if (consume("^")) {
            negated = !negated;
        }
        const std::size_t closing = pattern.find('}', position);
        if (closing == std::string_view::npos) {
            fail(escapeStart, "missing `}` after the property name of \\p{…}");
        }
        name = pattern.substr(position, closing - position);
        position = closing + 1;
    } else if (!atEnd() && isAsciiLetter(pattern[position])) {
        name = pattern.substr(position++, 1);
    } else {
        fail(escapeStart, "\\p needs a property: \\p{L}, \\p{Lu}, \\p{Nd}, \\pL…");
    }
    auto set = unicodePropertyNamed(name);
    if (!set) {
        fail(escapeStart, std::format("unknown Unicode property `{}` (general categories such as L, Lu, Letter, Nd, P, Zs; or Any, ASCII, Assigned, White_Space)", name));
    }
    return std::move(*set);
}

std::optional<char32_t> PatternParser::parseCodePointEscape(char escaped, std::size_t escapeStart)
{
    if (escaped != 'u' && (escaped != 'x' || !isAt('{'))) {
        return std::nullopt;
    }
    const bool braced = consume("{");
    const std::size_t digitsStart = position;
    char32_t codePoint = 0;
    while (!atEnd() && hexadecimalValue(pattern[position]) >= 0 && (braced || position - digitsStart < 4)) {
        codePoint = codePoint * 16 + static_cast<char32_t>(hexadecimalValue(pattern[position]));
        ++position;
        if (position - digitsStart > 6) {
            fail(escapeStart, "a code point has at most 6 hexadecimal digits (at most 10FFFF)");
        }
    }
    const std::size_t digitCount = position - digitsStart;
    if (braced ? (digitCount == 0 || !consume("}")) : digitCount != 4) {
        fail(escapeStart, braced ? std::format("\\{}{{…}} needs 1 to 6 hexadecimal digits then `}}` (e.g. \\{}{{E9}})", escaped, escaped)
                                 : std::string("\\u must be followed by four hexadecimal digits (e.g. \\u00E9) or by {…}"));
    }
    if (!isScalarValue(codePoint)) {
        fail(escapeStart, "not a Unicode scalar value (surrogates and values above 10FFFF are excluded)");
    }
    return codePoint;
}

char32_t PatternParser::decodePatternCodePoint(std::size_t start)
{
    position = start;
    const auto codePoint = decodeUtf8CodePoint(pattern, position);
    if (!codePoint) {
        fail(start, "invalid UTF-8 in the pattern (the Unicode mode reads it as UTF-8)");
    }
    return *codePoint;
}

unsigned char PatternParser::parseHexadecimalByte(std::size_t escapeStart)
{
    const int high = hexadecimalValue(peek());
    const int low = hexadecimalValue(peek(1));
    if (high < 0 || low < 0 || position + 1 >= pattern.size()) {
        fail(escapeStart, "\\x must be followed by two hexadecimal digits (e.g. \\x41)");
    }
    position += 2;
    return static_cast<unsigned char>(high * 16 + low);
}

std::string PatternParser::readGroupName()
{
    const std::size_t start = position;
    while (!atEnd() && (isAsciiAlphanumeric(pattern[position]) || pattern[position] == '_')) {
        ++position;
    }
    if (position == start) {
        fail(start, "group name expected");
    }
    return std::string(pattern.substr(start, position - start));
}

std::string PatternParser::parseGroupName(char terminator)
{
    std::string name = readGroupName();
    if (!isAt(terminator)) {
        fail(position, std::format("`{}` expected after the group name", terminator));
    }
    ++position;
    return name;
}

std::string PatternParser::parseCaptureGroupName()
{
    std::string name = readGroupName();
    if (!isAt(':') && !isAt('>') && !pattern.substr(position).starts_with("[]")) {
        fail(position, "`>` expected after the group name (or `[]` for a list, `:type` for a type)");
    }
    return name;
}

std::optional<CaptureConversion> PatternParser::parseCaptureConversion()
{
    struct NamedConversion {
        std::string_view name;
        CaptureConversion conversion;
    };
    static constexpr std::array namedConversions{
        NamedConversion{"int", CaptureConversion::SignedDecimal},
        NamedConversion{"hex", CaptureConversion::Hexadecimal},
        NamedConversion{"str", CaptureConversion::Text},
    };
    if (consume(">")) {
        return std::nullopt;
    }
    if (!consume(":")) {
        fail(position, "`>` expected after the group name (or `:type>`)");
    }
    const std::size_t typeStart = position;
    while (!atEnd() && isAsciiLetter(pattern[position])) {
        ++position;
    }
    const std::string_view typeName = pattern.substr(typeStart, position - typeStart);
    const auto found = std::ranges::find(namedConversions, typeName, &NamedConversion::name);
    if (found == namedConversions.end()) {
        fail(typeStart, std::format("unknown capture type `{}` (available: int, hex, str)", typeName));
    }
    if (!consume(">")) {
        fail(position, "`>` expected after the capture type");
    }
    return found->conversion;
}

NodeIndex PatternParser::applyQuantifiers(NodeIndex atom)
{
    skipIgnorableWhitespace();
    const std::size_t quantifierStart = position;
    auto quantifier = parseQuantifier();
    if (!quantifier) {
        return atom;
    }
    if (!isRepeatable(syntax.nodes[atom].kind)) {
        fail(quantifierStart, "this element cannot be repeated (assertion, condition or option)");
    }
    PatternNode repetition;
    repetition.kind = PatternNodeKind::Repetition;
    repetition.children = {atom};
    repetition.repetition = std::move(*quantifier);
    repetition.sourceStart = syntax.nodes[atom].sourceStart;
    repetition.sourceEnd = position;
    const NodeIndex repeated = addNode(std::move(repetition));
    skipIgnorableWhitespace();
    if (!atEnd() && startsQuantifier(pattern[position])) {
        fail(position, "double quantifier: wrap the element in a group (?:...) to repeat it again");
    }
    return repeated;
}

std::optional<RepetitionSyntax> PatternParser::parseQuantifier()
{
    if (atEnd()) {
        return std::nullopt;
    }
    RepetitionSyntax quantifier;
    switch (pattern[position]) {
    case '*':
        ++position;
        quantifier.maximum.kind = RepetitionBound::Kind::Unbounded;
        break;
    case '+':
        ++position;
        quantifier.minimum.constant = 1;
        quantifier.maximum.kind = RepetitionBound::Kind::Unbounded;
        break;
    case '?':
        ++position;
        quantifier.maximum.constant = 1;
        break;
    case '{':
        quantifier = parseBraceQuantifier();
        break;
    default:
        return std::nullopt;
    }
    if (isAt('?')) {
        ++position;
        quantifier.mode = RepetitionMode::Lazy;
    } else if (isAt('+')) {
        ++position;
        quantifier.mode = RepetitionMode::Possessive;
    }
    return quantifier;
}

RepetitionSyntax PatternParser::parseBraceQuantifier()
{
    const std::size_t start = position;
    ++position;
    RepetitionSyntax quantifier;
    skipSpaces();
    if (!isAt(',')) {
        quantifier.minimum = parseBraceBound();
        skipSpaces();
        if (isAt('}')) {
            ++position;
            quantifier.exactForm = true;
            quantifier.maximum = quantifier.minimum;
            return quantifier;
        }
    }
    if (!isAt(',')) {
        fail(position, "`,` or `}` expected in the quantifier");
    }
    ++position;
    skipSpaces();
    if (isAt('}')) {
        quantifier.maximum.kind = RepetitionBound::Kind::Unbounded;
    } else {
        quantifier.maximum = parseBraceBound();
        skipSpaces();
    }
    if (!isAt('}')) {
        fail(position, "`}` expected to close the quantifier");
    }
    ++position;
    const bool bothConstant = quantifier.minimum.kind == RepetitionBound::Kind::Constant && quantifier.maximum.kind == RepetitionBound::Kind::Constant;
    if (bothConstant && quantifier.minimum.constant > quantifier.maximum.constant) {
        fail(start, "{min,max} quantifier whose minimum is greater than its maximum");
    }
    return quantifier;
}

RepetitionBound PatternParser::parseBraceBound()
{
    skipSpaces();
    const std::size_t start = position;
    std::size_t digitsEnd = position;
    while (digitsEnd < pattern.size() && isAsciiDigit(pattern[digitsEnd])) {
        ++digitsEnd;
    }
    std::size_t afterDigits = digitsEnd;
    while (afterDigits < pattern.size() && pattern[afterDigits] == ' ') {
        ++afterDigits;
    }
    const bool isPlainNumber = digitsEnd > start && afterDigits < pattern.size() && (pattern[afterDigits] == ',' || pattern[afterDigits] == '}');
    if (isPlainNumber) {
        RepetitionBound bound;
        const auto parsed = std::from_chars(pattern.data() + start, pattern.data() + digitsEnd, bound.constant);
        if (parsed.ec != std::errc{}) {
            fail(start, "repetition count too large");
        }
        position = digitsEnd;
        return bound;
    }
    ExpressionParser expressionParser(pattern, start, ErrorSource::Pattern);
    auto expression = expressionParser.parse();
    if (!expression) {
        throw ParseFailure{expression.error()};
    }
    position = expressionParser.endPosition();
    RepetitionBound bound;
    bound.kind = RepetitionBound::Kind::Expression;
    bound.expressionIndex = syntax.addExpression(std::move(*expression), ExpressionRole::RepetitionBound);
    return bound;
}

void PatternParser::resolveBackReferences()
{
    for (PatternNode& node : syntax.nodes) {
        if (node.kind != PatternNodeKind::BackReference) {
            continue;
        }
        if (!node.referencedGroupName.empty()) {
            const std::string& name = node.referencedGroupName;
            if (std::ranges::all_of(name, isAsciiDigit)) {
                if (std::from_chars(name.data(), name.data() + name.size(), node.captureGroup).ec != std::errc{}) {
                    node.captureGroup = 0;
                }
            } else {
                const auto found = std::ranges::find(syntax.captureGroupNames, name);
                if (found == syntax.captureGroupNames.end()) {
                    fail(node.sourceStart, std::format("the group `{}` does not exist", name));
                }
                node.captureGroup = static_cast<std::uint32_t>(found - syntax.captureGroupNames.begin());
            }
        }
        if (node.captureGroup == 0 || node.captureGroup > syntax.captureGroupCount) {
            fail(node.sourceStart, std::format("backreference to group {} which does not exist", node.captureGroup));
        }
    }
}

void PatternParser::resolveSubroutineCalls()
{
    for (PatternNode& node : syntax.nodes) {
        if (node.kind != PatternNodeKind::SubroutineCall) {
            continue;
        }
        if (!node.referencedGroupName.empty()) {
            const auto found = std::ranges::find(syntax.captureGroupNames, node.referencedGroupName);
            if (found == syntax.captureGroupNames.end()) {
                fail(node.sourceStart, std::format("the group `{}` does not exist", node.referencedGroupName));
            }
            node.captureGroup = static_cast<std::uint32_t>(found - syntax.captureGroupNames.begin());
        }
        if (node.captureGroup > syntax.captureGroupCount) {
            fail(node.sourceStart, std::format("call to group {} which does not exist", node.captureGroup));
        }
    }
}

NodeIndex PatternParser::addNode(PatternNode node)
{
    return syntax.addNode(std::move(node));
}

NodeIndex PatternParser::makeLiteral(unsigned char byte, std::size_t start)
{
    if (flags.unicode && flags.caseInsensitive && isAsciiLetter(static_cast<char>(byte)) && nextInCaseOrbit(nextInCaseOrbit(byte)) != byte) {
        return makeCodePointClass(CodePointSet::of(byte).withEveryCase(), start);
    }
    PatternNode literal;
    literal.kind = PatternNodeKind::Literal;
    literal.literalBytes = std::string(1, static_cast<char>(byte));
    literal.caseInsensitive = flags.caseInsensitive && isAsciiLetter(static_cast<char>(byte));
    literal.sourceStart = start;
    literal.sourceEnd = position;
    return addNode(std::move(literal));
}

NodeIndex PatternParser::makeByteClass(ByteSet set, std::size_t start)
{
    PatternNode byteClass;
    byteClass.kind = PatternNodeKind::ByteClass;
    byteClass.byteSet = flags.caseInsensitive ? set.withBothLetterCases() : set;
    byteClass.sourceStart = start;
    byteClass.sourceEnd = position;
    return addNode(std::move(byteClass));
}

NodeIndex PatternParser::makeCodePointLiteral(char32_t codePoint, std::size_t start)
{
    if (codePoint < 0x80) {
        return makeLiteral(static_cast<unsigned char>(codePoint), start);
    }
    if (flags.unicode && flags.caseInsensitive && nextInCaseOrbit(codePoint) != codePoint) {
        return makeCodePointClass(CodePointSet::of(codePoint).withEveryCase(), start);
    }
    PatternNode literal;
    literal.kind = PatternNodeKind::Literal;
    literal.literalBytes = encodeUtf8(codePoint);
    literal.sourceStart = start;
    literal.sourceEnd = position;
    return addNode(std::move(literal));
}

NodeIndex PatternParser::makeCodePointClass(const CodePointSet& set, std::size_t start)
{
    PatternNode codePointClass;
    if (set.isAscii()) {
        codePointClass.kind = PatternNodeKind::ByteClass;
        codePointClass.byteSet = set.asciiBytes();
    } else {
        codePointClass.kind = PatternNodeKind::CodePointClass;
        codePointClass.codePoints = set;
    }
    codePointClass.sourceStart = start;
    codePointClass.sourceEnd = position;
    return addNode(std::move(codePointClass));
}

NodeIndex PatternParser::makeUnicodeShorthandClass(const UnicodeShorthand& shorthand, std::size_t start)
{
    const CodePointSet folded = flags.caseInsensitive ? shorthand.positiveSet.withEveryCase() : shorthand.positiveSet;
    return makeCodePointClass(shorthand.negated ? folded.complemented() : folded, start);
}

NodeIndex PatternParser::makeAnchor(AnchorKind anchor, std::size_t start)
{
    PatternNode anchorNode;
    anchorNode.kind = PatternNodeKind::Anchor;
    anchorNode.anchor = anchor;
    anchorNode.sourceStart = start;
    anchorNode.sourceEnd = position;
    return addNode(std::move(anchorNode));
}

void PatternParser::skipIgnorableWhitespace()
{
    if (!flags.extendedSyntax) {
        return;
    }
    while (!atEnd()) {
        const char current = pattern[position];
        if (current == ' ' || current == '\t' || current == '\n' || current == '\r') {
            ++position;
        } else if (current == '#') {
            while (!atEnd() && pattern[position] != '\n') {
                ++position;
            }
        } else {
            return;
        }
    }
}

void PatternParser::skipSpaces()
{
    while (isAt(' ')) {
        ++position;
    }
}

char PatternParser::peek(std::size_t offset) const
{
    return position + offset < pattern.size() ? pattern[position + offset] : '\0';
}

bool PatternParser::consume(std::string_view expected)
{
    if (!pattern.substr(position).starts_with(expected)) {
        return false;
    }
    position += expected.size();
    return true;
}

void PatternParser::fail(std::size_t at, std::string message) const
{
    throw ParseFailure{CompileError(ErrorSource::Pattern, at, std::move(message))};
}

}
