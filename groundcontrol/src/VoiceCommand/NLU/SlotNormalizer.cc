#include "SlotNormalizer.h"

#include <QtCore/QChar>
#include <QtCore/QHash>
#include <cmath>
#include <limits>

namespace {

constexpr double kMetersPerKilometer = 1000.0;
constexpr double kMetersPerCentimeter = 0.01;
constexpr double kMetersPerFoot = 0.3048;
constexpr double kKmhToMpsDivisor = 3.6;
constexpr double kMinHeadingDeg = 0.0;
constexpr double kMaxHeadingDeg = 360.0;
constexpr double kHalfValue = 0.5;
constexpr double kDecimalBase = 10.0;
constexpr int kHundredMultiplier = 100;
constexpr int kThousandMultiplier = 1000;
constexpr QChar kTurkishCapitalDottedI(0x0130);
constexpr QChar kTurkishSmallDotlessI(0x0131);
constexpr QChar kCombiningDotAbove(0x0307);

struct ClauseToken
{
    int start = 0;
    int end = 0;
    QString folded;
    bool isPunctSeparator = false;
};

QString foldTurkishLower(QStringView text)
{
    QString normalized;
    normalized.reserve(text.size());

    for (const QChar ch : text) {
        if (ch == kTurkishCapitalDottedI) {
            normalized.append(QLatin1Char('i'));
        } else if (ch == kCombiningDotAbove) {
            continue;
        } else {
            const QChar lowered = ch.toLower();
            normalized.append(lowered == kTurkishSmallDotlessI ? QLatin1Char('i') : lowered);
        }
    }

    return normalized;
}

bool isDecimalComma(const QString& text, int index)
{
    return index > 0 && index + 1 < text.size() && text.at(index - 1).isDigit() && text.at(index + 1).isDigit();
}

QStringList tokenizeWords(QStringView text)
{
    QStringList tokens;
    QString current;

    for (const QChar ch : text) {
        if (ch.isLetter() || ch.isDigit() || ch == QLatin1Char('/')) {
            if (!current.isEmpty()) {
                const QChar prev = current.back();
                const bool digitLetterBoundary =
                    (prev.isDigit() && ch.isLetter()) || (prev.isLetter() && ch.isDigit());
                if (digitLetterBoundary) {
                    tokens.append(foldTurkishLower(current));
                    current.clear();
                }
            }
            current.append(ch);
        } else if (!current.isEmpty()) {
            tokens.append(foldTurkishLower(current));
            current.clear();
        }
    }

    if (!current.isEmpty()) {
        tokens.append(foldTurkishLower(current));
    }

    return tokens;
}

std::optional<int> lookupUnitOrTeenWord(const QString& word)
{
    static const QHash<QString, int> kUnits{
        {QStringLiteral("zero"), 0},      {QStringLiteral("one"), 1},       {QStringLiteral("two"), 2},
        {QStringLiteral("three"), 3},     {QStringLiteral("four"), 4},      {QStringLiteral("five"), 5},
        {QStringLiteral("six"), 6},       {QStringLiteral("seven"), 7},     {QStringLiteral("eight"), 8},
        {QStringLiteral("nine"), 9},      {QStringLiteral("ten"), 10},      {QStringLiteral("eleven"), 11},
        {QStringLiteral("twelve"), 12},   {QStringLiteral("thirteen"), 13}, {QStringLiteral("fourteen"), 14},
        {QStringLiteral("fifteen"), 15},  {QStringLiteral("sixteen"), 16},  {QStringLiteral("seventeen"), 17},
        {QStringLiteral("eighteen"), 18}, {QStringLiteral("nineteen"), 19}, {QStringLiteral("sifir"), 0},
        {QStringLiteral("bir"), 1},       {QStringLiteral("iki"), 2},       {QStringLiteral("üç"), 3},
        {QStringLiteral("dört"), 4},      {QStringLiteral("beş"), 5},       {QStringLiteral("alti"), 6},
        {QStringLiteral("yedi"), 7},      {QStringLiteral("sekiz"), 8},     {QStringLiteral("dokuz"), 9},
    };

    const auto it = kUnits.constFind(word);
    return it != kUnits.constEnd() ? std::optional<int>(it.value()) : std::nullopt;
}

std::optional<int> lookupTensWord(const QString& word)
{
    static const QHash<QString, int> kTens{
        {QStringLiteral("twenty"), 20},  {QStringLiteral("thirty"), 30}, {QStringLiteral("forty"), 40},
        {QStringLiteral("fifty"), 50},   {QStringLiteral("sixty"), 60},  {QStringLiteral("seventy"), 70},
        {QStringLiteral("eighty"), 80},  {QStringLiteral("ninety"), 90}, {QStringLiteral("on"), 10},
        {QStringLiteral("yirmi"), 20},   {QStringLiteral("otuz"), 30},   {QStringLiteral("kirk"), 40},
        {QStringLiteral("elli"), 50},    {QStringLiteral("altmiş"), 60}, {QStringLiteral("yetmiş"), 70},
        {QStringLiteral("seksen"), 80},  {QStringLiteral("doksan"), 90},
    };

    const auto it = kTens.constFind(word);
    return it != kTens.constEnd() ? std::optional<int>(it.value()) : std::nullopt;
}

bool isHundredWord(const QString& word)
{
    return word == QLatin1StringView("hundred") || word == QStringLiteral("yüz");
}

bool isThousandWord(const QString& word)
{
    return word == QLatin1StringView("thousand") || word == QLatin1StringView("bin");
}

bool isHalfWord(const QString& word)
{
    return word == QLatin1StringView("half") || word == QStringLiteral("buçuk") || word == QStringLiteral("yarim");
}

bool isDecimalPointWord(const QString& word)
{
    return word == QLatin1StringView("point") || word == QStringLiteral("virgül") || word == QLatin1StringView("nokta");
}

bool isNegativeWord(const QString& word)
{
    return word == QLatin1StringView("minus") || word == QLatin1StringView("negative") ||
           word == QLatin1StringView("eksi");
}

bool isNumberWord(const QString& word)
{
    return lookupUnitOrTeenWord(word).has_value() || lookupTensWord(word).has_value() || isHundredWord(word) ||
           isThousandWord(word) || isHalfWord(word);
}

bool hasDigitToken(const QString& token)
{
    for (const QChar ch : token) {
        if (ch.isDigit()) {
            return true;
        }
    }
    return false;
}

std::optional<double> parseNumericLiteral(QStringView text, int& outEndIndex)
{
    const int len = static_cast<int>(text.size());
    int pos = 0;

    while (pos < len && !text.at(pos).isDigit()) {
        if ((text.at(pos) == QLatin1Char('-') || text.at(pos) == QLatin1Char('+')) && pos + 1 < len &&
            text.at(pos + 1).isDigit()) {
            break;
        }
        ++pos;
    }

    if (pos >= len) {
        return std::nullopt;
    }

    QString asciiNumber;
    if (text.at(pos) == QLatin1Char('-') || text.at(pos) == QLatin1Char('+')) {
        asciiNumber.append(text.at(pos));
        ++pos;
    }

    bool seenSeparator = false;
    while (pos < len) {
        const QChar ch = text.at(pos);
        if (ch.isDigit()) {
            asciiNumber.append(QLatin1Char(static_cast<char>('0' + ch.digitValue())));
            ++pos;
        } else if ((ch == QLatin1Char('.') || ch == QLatin1Char(',')) && pos + 1 < len && text.at(pos + 1).isDigit()) {
            if (seenSeparator) {
                return std::nullopt;
            }
            seenSeparator = true;
            asciiNumber.append(QLatin1Char('.'));
            ++pos;
        } else {
            break;
        }
    }

    bool ok = false;
    const double value = asciiNumber.toDouble(&ok);
    if (!ok || !std::isfinite(value)) {
        return std::nullopt;
    }

    outEndIndex = pos;
    return value;
}

double parseFractionWords(const QStringList& tokens, int startIndex)
{
    double fraction = 0.0;
    double scale = 1.0 / kDecimalBase;
    int groupValue = 0;
    bool hasGroup = false;

    for (int i = startIndex; i < tokens.size(); ++i) {
        const QString& word = tokens.at(i);
        if (const std::optional<int> unit = lookupUnitOrTeenWord(word)) {
            if (*unit < 10 && !hasGroup) {
                fraction += static_cast<double>(*unit) * scale;
                scale /= kDecimalBase;
            } else {
                groupValue += *unit;
                hasGroup = true;
            }
        } else if (const std::optional<int> tens = lookupTensWord(word)) {
            groupValue += *tens;
            hasGroup = true;
        } else {
            break;
        }
    }

    if (hasGroup) {
        const int digitCount = static_cast<int>(QString::number(groupValue).size());
        fraction += static_cast<double>(groupValue) / std::pow(kDecimalBase, digitCount);
    }

    return fraction;
}

std::optional<double> parseNumberWords(const QStringList& tokens)
{
    double total = 0.0;
    double current = 0.0;
    double fraction = 0.0;
    double sign = 1.0;
    bool hasNumber = false;
    bool pendingNegative = false;

    for (int i = 0; i < tokens.size(); ++i) {
        const QString& word = tokens.at(i);

        if (!hasNumber && isNegativeWord(word)) {
            pendingNegative = true;
            continue;
        }

        if (const std::optional<int> unit = lookupUnitOrTeenWord(word)) {
            if (!hasNumber && pendingNegative) {
                sign = -1.0;
            }
            current += static_cast<double>(*unit);
            hasNumber = true;
        } else if (const std::optional<int> tens = lookupTensWord(word)) {
            if (!hasNumber && pendingNegative) {
                sign = -1.0;
            }
            current += static_cast<double>(*tens);
            hasNumber = true;
        } else if (isHundredWord(word)) {
            if (!hasNumber && pendingNegative) {
                sign = -1.0;
            }
            current = (current == 0.0) ? static_cast<double>(kHundredMultiplier)
                                       : current * static_cast<double>(kHundredMultiplier);
            hasNumber = true;
        } else if (isThousandWord(word)) {
            if (!hasNumber && pendingNegative) {
                sign = -1.0;
            }
            total += (current == 0.0) ? static_cast<double>(kThousandMultiplier)
                                      : current * static_cast<double>(kThousandMultiplier);
            current = 0.0;
            hasNumber = true;
        } else if (isHalfWord(word)) {
            if (!hasNumber && pendingNegative) {
                sign = -1.0;
            }
            fraction += kHalfValue;
            hasNumber = true;
            break;
        } else if (hasNumber && isDecimalPointWord(word)) {
            fraction += parseFractionWords(tokens, i + 1);
            break;
        } else if (hasNumber && word == QLatin1StringView("and")) {
            const bool nextIsNum = i + 1 < tokens.size() && isNumberWord(tokens.at(i + 1));
            const bool nextIsAHalf = i + 2 < tokens.size() && tokens.at(i + 1) == QLatin1StringView("a") &&
                                     isHalfWord(tokens.at(i + 2));
            if (nextIsNum) {
                continue;
            }
            if (nextIsAHalf) {
                ++i;
                continue;
            }
            break;
        } else if (hasNumber) {
            break;
        } else {
            pendingNegative = false;
        }
    }

    if (!hasNumber) {
        return std::nullopt;
    }

    const double result = sign * (total + current + fraction);
    return std::isfinite(result) ? std::optional<double>(result) : std::nullopt;
}

double resolveDistanceUnitScale(const QStringList& tokens)
{
    for (const QString& token : tokens) {
        if (token == QLatin1StringView("km") || token == QLatin1StringView("kilometre") ||
            token == QLatin1StringView("kilometres") || token == QLatin1StringView("kilometer") ||
            token == QLatin1StringView("kilometers") || token == QLatin1StringView("kilometreye")) {
            return kMetersPerKilometer;
        }
        if (token == QLatin1StringView("cm") || token == QLatin1StringView("santimetre") ||
            token == QLatin1StringView("santimetreye") || token == QLatin1StringView("centimeter") ||
            token == QLatin1StringView("centimeters") || token == QLatin1StringView("centimetre") ||
            token == QLatin1StringView("centimetres")) {
            return kMetersPerCentimeter;
        }
        if (token == QLatin1StringView("ft") || token == QLatin1StringView("feet") ||
            token == QLatin1StringView("foot")) {
            return kMetersPerFoot;
        }
    }
    return 1.0;
}

bool isKmhSpeedUnit(const QStringList& tokens)
{
    for (int i = 0; i < tokens.size(); ++i) {
        const QString& token = tokens.at(i);
        if (token == QLatin1StringView("km/h") || token == QLatin1StringView("kph") ||
            token == QLatin1StringView("kmh") || token == QLatin1StringView("km/saat") ||
            token == QLatin1StringView("km/sa")) {
            return true;
        }
        if ((token == QLatin1StringView("kilometers") || token == QLatin1StringView("kilometres") ||
             token == QLatin1StringView("kilometre")) &&
            i + 2 < tokens.size() && tokens.at(i + 1) == QLatin1StringView("per") &&
            tokens.at(i + 2) == QLatin1StringView("hour")) {
            return true;
        }
    }
    return false;
}

QList<ClauseToken> tokenizeForClauseSplit(const QString& transcript)
{
    QList<ClauseToken> tokens;
    const int len = static_cast<int>(transcript.size());
    int pos = 0;

    while (pos < len) {
        if (transcript.at(pos).isSpace()) {
            ++pos;
            continue;
        }

        const QChar ch = transcript.at(pos);
        if (ch == QLatin1Char(';') || (ch == QLatin1Char(',') && !isDecimalComma(transcript, pos))) {
            tokens.append(ClauseToken{.start = pos, .end = pos + 1, .folded = QString(ch), .isPunctSeparator = true});
            ++pos;
            continue;
        }

        const int start = pos;
        while (pos < len && !transcript.at(pos).isSpace()) {
            const QChar cur = transcript.at(pos);
            if (cur == QLatin1Char(';') || (cur == QLatin1Char(',') && !isDecimalComma(transcript, pos))) {
                break;
            }
            ++pos;
        }

        const QStringView slice = QStringView(transcript).sliced(start, pos - start);
        tokens.append(ClauseToken{
            .start = start, .end = pos, .folded = foldTurkishLower(slice), .isPunctSeparator = false});
    }

    return tokens;
}

bool isCompoundNumberAnd(const QList<ClauseToken>& tokens, int index)
{
    if (index <= 0 || index + 1 >= tokens.size()) {
        return false;
    }

    const ClauseToken& prev = tokens.at(index - 1);
    const ClauseToken& next = tokens.at(index + 1);
    if (prev.isPunctSeparator || next.isPunctSeparator) {
        return false;
    }

    const bool prevIsNum = isNumberWord(prev.folded) || hasDigitToken(prev.folded);
    if (!prevIsNum) {
        return false;
    }

    if (isNumberWord(next.folded)) {
        return true;
    }

    return next.folded == QLatin1StringView("a") && index + 2 < tokens.size() &&
           isHalfWord(tokens.at(index + 2).folded);
}

int matchConnectorLength(const QList<ClauseToken>& tokens, int index)
{
    const ClauseToken& token = tokens.at(index);
    if (token.isPunctSeparator) {
        return 1;
    }

    const bool hasNext = index + 1 < tokens.size() && !tokens.at(index + 1).isPunctSeparator;
    if (hasNext) {
        const QString& next = tokens.at(index + 1).folded;
        if ((token.folded == QLatin1StringView("and") && next == QLatin1StringView("then")) ||
            (token.folded == QLatin1StringView("ve") && next == QLatin1StringView("sonra"))) {
            return 2;
        }
    }

    if (token.folded == QLatin1StringView("then") || token.folded == QLatin1StringView("sonra") ||
        token.folded == QStringLiteral("ardindan") || token.folded == QLatin1StringView("ve")) {
        return 1;
    }

    if (token.folded == QLatin1StringView("and") && !isCompoundNumberAnd(tokens, index)) {
        return 1;
    }

    return 0;
}

void flushClause(const QString& transcript, int& clauseStart, int& clauseEnd, QStringList& outClauses)
{
    if (clauseStart >= 0 && clauseEnd > clauseStart) {
        const QString clause = transcript.sliced(clauseStart, clauseEnd - clauseStart).trimmed();
        if (!clause.isEmpty()) {
            outClauses.append(clause);
        }
    }
    clauseStart = -1;
    clauseEnd = -1;
}

}  // namespace

std::optional<double> SlotNormalizer::parseNumber(QStringView text)
{
    const QStringView trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        return std::nullopt;
    }

    int endIndex = 0;
    if (const std::optional<double> literal = parseNumericLiteral(trimmed, endIndex)) {
        const QStringList trailingTokens = tokenizeWords(trimmed.sliced(endIndex));
        if (!trailingTokens.isEmpty() && isHalfWord(trailingTokens.first())) {
            const double halfOffset = (*literal < 0.0) ? -kHalfValue : kHalfValue;
            return *literal + halfOffset;
        }
        return literal;
    }

    return parseNumberWords(tokenizeWords(trimmed));
}

std::optional<double> SlotNormalizer::parseDistanceMeters(QStringView text)
{
    const std::optional<double> raw = parseNumber(text);
    if (!raw.has_value()) {
        return std::nullopt;
    }

    const double meters = *raw * resolveDistanceUnitScale(tokenizeWords(text));
    if (!std::isfinite(meters) || meters <= 0.0) {
        return std::nullopt;
    }

    return meters;
}

std::optional<double> SlotNormalizer::parseSpeedMetersPerSec(QStringView text)
{
    const std::optional<double> raw = parseNumber(text);
    if (!raw.has_value()) {
        return std::nullopt;
    }

    const double divisor = isKmhSpeedUnit(tokenizeWords(text)) ? kKmhToMpsDivisor : 1.0;
    const double metersPerSec = *raw / divisor;
    if (!std::isfinite(metersPerSec) || metersPerSec <= 0.0) {
        return std::nullopt;
    }

    return metersPerSec;
}

std::optional<double> SlotNormalizer::parseHeadingDegrees(QStringView text)
{
    const std::optional<double> raw = parseNumber(text);
    if (!raw.has_value() || !std::isfinite(*raw) || *raw < kMinHeadingDeg || *raw > kMaxHeadingDeg) {
        return std::nullopt;
    }

    return raw;
}

std::optional<QString> SlotNormalizer::parseDirection(QStringView text)
{
    static const QHash<QString, QString> kDirectionMap{
        {QStringLiteral("forward"), QStringLiteral("forward")},
        {QStringLiteral("fwd"), QStringLiteral("forward")},
        {QStringLiteral("ahead"), QStringLiteral("forward")},
        {QStringLiteral("front"), QStringLiteral("forward")},
        {QStringLiteral("ileri"), QStringLiteral("forward")},
        {QStringLiteral("ileriye"), QStringLiteral("forward")},
        {QStringLiteral("öne"), QStringLiteral("forward")},
        {QStringLiteral("backward"), QStringLiteral("backward")},
        {QStringLiteral("back"), QStringLiteral("backward")},
        {QStringLiteral("reverse"), QStringLiteral("backward")},
        {QStringLiteral("geri"), QStringLiteral("backward")},
        {QStringLiteral("geriye"), QStringLiteral("backward")},
        {QStringLiteral("arkaya"), QStringLiteral("backward")},
        {QStringLiteral("left"), QStringLiteral("left")},
        {QStringLiteral("sol"), QStringLiteral("left")},
        {QStringLiteral("sola"), QStringLiteral("left")},
        {QStringLiteral("right"), QStringLiteral("right")},
        {QStringLiteral("sağ"), QStringLiteral("right")},
        {QStringLiteral("sağa"), QStringLiteral("right")},
        {QStringLiteral("north"), QStringLiteral("north")},
        {QStringLiteral("kuzey"), QStringLiteral("north")},
        {QStringLiteral("kuzeye"), QStringLiteral("north")},
        {QStringLiteral("south"), QStringLiteral("south")},
        {QStringLiteral("güney"), QStringLiteral("south")},
        {QStringLiteral("güneye"), QStringLiteral("south")},
        {QStringLiteral("east"), QStringLiteral("east")},
        {QStringLiteral("doğu"), QStringLiteral("east")},
        {QStringLiteral("doğuya"), QStringLiteral("east")},
        {QStringLiteral("west"), QStringLiteral("west")},
        {QStringLiteral("bati"), QStringLiteral("west")},
        {QStringLiteral("batiya"), QStringLiteral("west")},
    };

    for (const QString& token : tokenizeWords(text)) {
        const auto it = kDirectionMap.constFind(token);
        if (it != kDirectionMap.constEnd()) {
            return it.value();
        }
    }

    return std::nullopt;
}

std::optional<int> SlotNormalizer::parseVehicleId(QStringView text)
{
    const std::optional<double> raw = parseNumber(text);
    if (!raw.has_value() || !std::isfinite(*raw) || *raw < 1.0 || std::trunc(*raw) != *raw ||
        *raw > static_cast<double>(std::numeric_limits<int>::max())) {
        return std::nullopt;
    }

    return static_cast<int>(*raw);
}

QStringList SlotNormalizer::splitClauses(const QString& transcript)
{
    const QList<ClauseToken> tokens = tokenizeForClauseSplit(transcript);
    QStringList clauses;
    int clauseStart = -1;
    int clauseEnd = -1;

    for (int i = 0; i < tokens.size();) {
        const int connectorLen = matchConnectorLength(tokens, i);
        if (connectorLen > 0) {
            flushClause(transcript, clauseStart, clauseEnd, clauses);
            i += connectorLen;
            continue;
        }

        if (clauseStart < 0) {
            clauseStart = tokens.at(i).start;
        }
        clauseEnd = tokens.at(i).end;
        ++i;
    }

    flushClause(transcript, clauseStart, clauseEnd, clauses);
    return clauses;
}
