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
    case PatternNodeKind::Group:
    case PatternNodeKind::BackReference:
    case PatternNodeKind::AtomicGroup:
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

PatternParser::PatternParser(std::string_view patternText, PatternOptions options)
    : pattern(patternText)
    , flags{options.caseInsensitive, options.multiline, options.dotMatchesNewline, options.extendedSyntax}
{
}

std::expected<PatternSyntax, CompileError> PatternParser::parse()
{
    try {
        syntax.root = parseAlternation();
        if (!atEnd()) {
            fail(position, "`)` without a matching `(`");
        }
        resolveBackReferences();
        return std::move(syntax);
    } catch (const ParseFailure& failure) {
        return std::unexpected(failure.error);
    }
}

std::expected<void, CompileError> PatternParser::attachExternalCondition(PatternSyntax& syntax, std::string_view conditionText)
{
    ExpressionParser expressionParser(conditionText, 0, ErrorSource::Condition);
    auto condition = expressionParser.parseCondition();
    if (!condition) {
        return std::unexpected(condition.error());
    }
    if (expressionParser.endPosition() != conditionText.size()) {
        return std::unexpected(CompileError(ErrorSource::Condition, expressionParser.endPosition(), "unexpected character after the condition"));
    }
    syntax.conditions.push_back(std::move(*condition));
    PatternNode conditionNode;
    conditionNode.kind = PatternNodeKind::Condition;
    conditionNode.conditionIndex = static_cast<std::uint32_t>(syntax.conditions.size() - 1);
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
    const std::size_t start = position;
    std::vector<NodeIndex> branches{parseSequence()};
    while (isAt('|')) {
        ++position;
        branches.push_back(parseSequence());
    }
    if (branches.size() == 1) {
        return branches.front();
    }
    PatternNode alternation;
    alternation.kind = PatternNodeKind::Alternation;
    alternation.children = std::move(branches);
    alternation.sourceStart = start;
    alternation.sourceEnd = position;
    return addNode(std::move(alternation));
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
        const NodeIndex element = applyQuantifiers(*atom);
        const PatternNode& added = syntax.nodes[element];
        if (added.kind == PatternNodeKind::Empty) {
            continue;
        }
        if (!elements.empty()) {
            PatternNode& previous = syntax.nodes[elements.back()];
            if (previous.kind == PatternNodeKind::Literal && added.kind == PatternNodeKind::Literal && previous.caseInsensitive == added.caseInsensitive) {
                previous.literalBytes += added.literalBytes;
                previous.sourceEnd = added.sourceEnd;
                continue;
            }
        }
        elements.push_back(element);
    }
    if (elements.size() == 1) {
        return elements.front();
    }
    PatternNode sequence;
    sequence.kind = elements.empty() ? PatternNodeKind::Empty : PatternNodeKind::Sequence;
    sequence.children = std::move(elements);
    sequence.sourceStart = start;
    sequence.sourceEnd = position;
    return addNode(std::move(sequence));
}

std::optional<NodeIndex> PatternParser::parseAtom()
{
    if (atEnd()) {
        return std::nullopt;
    }
    const std::size_t start = position;
    const char current = pattern[position];
    switch (current) {
    case '|':
    case ')':
        return std::nullopt;
    case '(':
        ++position;
        return parseParenthesizedConstruct(start);
    case '[':
        ++position;
        return parseBracketClass(start);
    case '.':
        ++position;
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
        ++position;
        return makeLiteral(static_cast<unsigned char>(current), start);
    }
}

NodeIndex PatternParser::parseParenthesizedConstruct(std::size_t start)
{
    PatternNode group;
    group.kind = PatternNodeKind::Group;
    if (!consume("?")) {
        group.captureGroup = ++syntax.captureGroupCount;
        syntax.captureGroupNames.emplace_back();
        return parseScopedGroup(start, std::move(group));
    }
    if (consume(":")) {
        return parseScopedGroup(start, std::move(group));
    }
    if (consume("<=") || consume("<!")) {
        group.kind = PatternNodeKind::LookAround;
        group.lookAround = pattern[position - 1] == '=' ? LookAroundKind::PositiveLookBehind : LookAroundKind::NegativeLookBehind;
        return parseScopedGroup(start, std::move(group));
    }
    if (consume("<") || consume("P<")) {
        const std::size_t nameStart = position;
        std::string name = parseGroupName('>');
        if (isAsciiDigit(name.front())) {
            fail(nameStart, "a group name must start with a letter or `_`");
        }
        if (std::ranges::find(syntax.captureGroupNames, name) != syntax.captureGroupNames.end()) {
            fail(nameStart, std::format("the group `{}` is already defined", name));
        }
        group.captureGroup = ++syntax.captureGroupCount;
        syntax.captureGroupNames.push_back(std::move(name));
        return parseScopedGroup(start, std::move(group));
    }
    if (consume("=") || consume("!")) {
        group.kind = PatternNodeKind::LookAround;
        group.lookAround = pattern[position - 1] == '=' ? LookAroundKind::PositiveLookAhead : LookAroundKind::NegativeLookAhead;
        return parseScopedGroup(start, std::move(group));
    }
    if (consume(">")) {
        group.kind = PatternNodeKind::AtomicGroup;
        return parseScopedGroup(start, std::move(group));
    }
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
    return parseFlagConstruct(start);
}

NodeIndex PatternParser::parseScopedGroup(std::size_t start, PatternNode group)
{
    const ActiveFlags enclosingFlags = flags;
    const NodeIndex inner = parseAlternation();
    if (!consume(")")) {
        fail(start, "missing `)` to close this group");
    }
    flags = enclosingFlags;
    group.children = {inner};
    group.sourceStart = start;
    group.sourceEnd = position;
    return addNode(std::move(group));
}

NodeIndex PatternParser::parseConditionConstruct(std::size_t start)
{
    ExpressionParser expressionParser(pattern, position, ErrorSource::Pattern);
    auto condition = expressionParser.parseCondition();
    if (!condition) {
        throw ParseFailure{condition.error()};
    }
    position = expressionParser.endPosition();
    if (!consume("}")) {
        fail(position, "`}` expected to close the condition");
    }
    if (!consume(")")) {
        fail(position, "`)` expected after `}`");
    }
    syntax.conditions.push_back(std::move(*condition));
    PatternNode conditionNode;
    conditionNode.kind = PatternNodeKind::Condition;
    conditionNode.conditionIndex = static_cast<std::uint32_t>(syntax.conditions.size() - 1);
    conditionNode.sourceStart = start;
    conditionNode.sourceEnd = position;
    return addNode(std::move(conditionNode));
}

NodeIndex PatternParser::parseFlagConstruct(std::size_t start)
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
        default:
            fail(position, std::format("unknown construct `(?{}` (options: i, m, s, x)", option));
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
        PatternNode empty;
        empty.sourceStart = start;
        empty.sourceEnd = position;
        return addNode(std::move(empty));
    }
    ++position;
    const ActiveFlags enclosingFlags = flags;
    flags = modified;
    PatternNode group;
    group.kind = PatternNodeKind::Group;
    const NodeIndex scoped = parseScopedGroup(start, std::move(group));
    flags = enclosingFlags;
    return scoped;
}

NodeIndex PatternParser::parseEscapeAtom(std::size_t start)
{
    if (atEnd()) {
        fail(start, "trailing `\\` with nothing to escape");
    }
    const char escaped = pattern[position++];
    if (const auto shorthand = shorthandClass(escaped)) {
        return makeByteClass(*shorthand, start);
    }
    if (const auto control = controlEscape(escaped)) {
        return makeLiteral(*control, start);
    }
    switch (escaped) {
    case 'b':
        return makeAnchor(AnchorKind::WordBoundary, start);
    case 'B':
        return makeAnchor(AnchorKind::NotWordBoundary, start);
    case 'A':
        return makeAnchor(AnchorKind::StartOfText, start);
    case 'z':
        return makeAnchor(AnchorKind::EndOfText, start);
    case 'Z':
        return makeAnchor(AnchorKind::EndOfTextOrFinalNewline, start);
    case 'x':
        return makeLiteral(parseHexadecimalByte(start), start);
    case 'k': {
        if (!consume("<")) {
            fail(position, "`<` expected after \\k");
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
    return makeLiteral(static_cast<unsigned char>(escaped), start);
}

NodeIndex PatternParser::parseBracketClass(std::size_t start)
{
    const bool negated = consume("^");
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
    if (escaped == 'x') {
        return ClassElement{false, {}, parseHexadecimalByte(start)};
    }
    if (isAsciiAlphanumeric(escaped)) {
        fail(start, std::format("unknown escape `\\{}` in a class", escaped));
    }
    return ClassElement{false, {}, static_cast<unsigned char>(escaped)};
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

std::string PatternParser::parseGroupName(char terminator)
{
    const std::size_t start = position;
    while (!atEnd() && (isAsciiAlphanumeric(pattern[position]) || pattern[position] == '_')) {
        ++position;
    }
    if (position == start) {
        fail(start, "group name expected");
    }
    if (!isAt(terminator)) {
        fail(position, std::format("`{}` expected after the group name", terminator));
    }
    std::string name(pattern.substr(start, position - start));
    ++position;
    return name;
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
    auto expression = expressionParser.parseIntegerExpression();
    if (!expression) {
        throw ParseFailure{expression.error()};
    }
    position = expressionParser.endPosition();
    RepetitionBound bound;
    bound.kind = RepetitionBound::Kind::Expression;
    bound.expression = std::move(*expression);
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

NodeIndex PatternParser::addNode(PatternNode node)
{
    return syntax.addNode(std::move(node));
}

NodeIndex PatternParser::makeLiteral(unsigned char byte, std::size_t start)
{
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
