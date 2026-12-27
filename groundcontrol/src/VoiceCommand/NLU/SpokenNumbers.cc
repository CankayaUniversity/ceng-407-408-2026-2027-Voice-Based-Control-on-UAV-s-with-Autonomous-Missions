#include "SpokenNumbers.h"

#include <QtCore/QHash>
#include <QtCore/QRegularExpression>
#include <QtCore/QStringList>

namespace {

struct Vocabulary
{
    QHash<QString, int> units;  ///< Everything that cannot be followed by another number word
    QHash<QString, int> tens;
    QString hundred;
    int smallestFactor = 1;  ///< Of a hundred. Turkish does not say "one hundred".
    QString article;         ///< Can replace the factor, as in "a hundred"
    QString conjunction;     ///< Allowed after "hundred"
    QString unitPattern;     ///< Units of measurement
};

const Vocabulary& english()
{
    static const Vocabulary vocabulary{
        .units = {{QStringLiteral("zero"), 0},      {QStringLiteral("one"), 1},       {QStringLiteral("two"), 2},
                  {QStringLiteral("three"), 3},     {QStringLiteral("four"), 4},      {QStringLiteral("five"), 5},
                  {QStringLiteral("six"), 6},       {QStringLiteral("seven"), 7},     {QStringLiteral("eight"), 8},
                  {QStringLiteral("nine"), 9},      {QStringLiteral("ten"), 10},      {QStringLiteral("eleven"), 11},
                  {QStringLiteral("twelve"), 12},   {QStringLiteral("thirteen"), 13}, {QStringLiteral("fourteen"), 14},
                  {QStringLiteral("fifteen"), 15},  {QStringLiteral("sixteen"), 16},  {QStringLiteral("seventeen"), 17},
                  {QStringLiteral("eighteen"), 18}, {QStringLiteral("nineteen"), 19}},
        .tens = {{QStringLiteral("twenty"), 20},
                 {QStringLiteral("thirty"), 30},
                 {QStringLiteral("forty"), 40},
                 {QStringLiteral("fifty"), 50},
                 {QStringLiteral("sixty"), 60},
                 {QStringLiteral("seventy"), 70},
                 {QStringLiteral("eighty"), 80},
                 {QStringLiteral("ninety"), 90}},
        .hundred = QStringLiteral("hundred"),
        .smallestFactor = 1,
        .article = QStringLiteral("a"),
        .conjunction = QStringLiteral("and"),
        .unitPattern = QStringLiteral("(?:meters?|metres?|degrees?)"),
    };
    return vocabulary;
}

const Vocabulary& turkish()
{
    static const Vocabulary vocabulary{
        .units = {{QStringLiteral("sıfır"), 0},
                  {QStringLiteral("bir"), 1},
                  {QStringLiteral("iki"), 2},
                  {QStringLiteral("üç"), 3},
                  {QStringLiteral("dört"), 4},
                  {QStringLiteral("beş"), 5},
                  {QStringLiteral("altı"), 6},
                  {QStringLiteral("yedi"), 7},
                  {QStringLiteral("sekiz"), 8},
                  {QStringLiteral("dokuz"), 9}},
        .tens = {{QStringLiteral("on"), 10},
                 {QStringLiteral("yirmi"), 20},
                 {QStringLiteral("otuz"), 30},
                 {QStringLiteral("kırk"), 40},
                 {QStringLiteral("elli"), 50},
                 {QStringLiteral("altmış"), 60},
                 {QStringLiteral("yetmiş"), 70},
                 {QStringLiteral("seksen"), 80},
                 {QStringLiteral("doksan"), 90}},
        .hundred = QStringLiteral("yüz"),
        .smallestFactor = 2,
        .article = QString(),
        .conjunction = QString(),
        .unitPattern = QStringLiteral("(?:metre|derece)\\p{L}*"),
    };
    return vocabulary;
}

std::optional<int> parseWords(const QString& text, const Vocabulary& vocabulary)
{
    static const QRegularExpression separator(QStringLiteral("[\\s-]+"));
    QStringList words = text.split(separator, Qt::SkipEmptyParts);
    if (words.isEmpty()) {
        return std::nullopt;
    }

    int value = 0;
    const qsizetype hundredIndex = words.indexOf(vocabulary.hundred);
    if (hundredIndex > 1) {
        return std::nullopt;
    }
    if (hundredIndex >= 0) {
        int factor = 1;
        if (hundredIndex == 1 && (vocabulary.article.isEmpty() || words.first() != vocabulary.article)) {
            factor = vocabulary.units.value(words.first(), 0);
            if (factor < vocabulary.smallestFactor || factor > 9) {
                return std::nullopt;
            }
        }
        value = 100 * factor;
        words.remove(0, hundredIndex + 1);
        if (words.size() > 1 && !vocabulary.conjunction.isEmpty() && words.first() == vocabulary.conjunction) {
            words.removeFirst();
        }
        if (words.isEmpty()) {
            return value;
        }
    }

    bool hasTens = false;
    if (const auto tens = vocabulary.tens.constFind(words.first()); tens != vocabulary.tens.constEnd()) {
        value += *tens;
        hasTens = true;
        words.removeFirst();
        if (words.isEmpty()) {
            return value;
        }
    }
    const int unit = vocabulary.units.value(words.first(), -1);
    const bool isAddition = hasTens || value > 0;
    if (words.size() != 1 || unit < 0 || (isAddition && unit == 0) || (hasTens && unit > 9)) {
        return std::nullopt;
    }
    return value + unit;
}

QRegularExpression numberBeforeUnit(const Vocabulary& vocabulary)
{
    QStringList words = vocabulary.units.keys() + vocabulary.tens.keys();
    words.append(vocabulary.hundred);
    if (!vocabulary.article.isEmpty()) {
        words.append(vocabulary.article);
    }
    const QString first = words.join(QLatin1Char('|'));
    if (!vocabulary.conjunction.isEmpty()) {
        words.append(vocabulary.conjunction);
    }
    return QRegularExpression(QStringLiteral("(?<![\\p{L}\\d-])(?:%1)(?:[\\s-]+(?:%2))*(?=\\s+%3(?![\\p{L}\\d]))")
                                  .arg(first, words.join(QLatin1Char('|')), vocabulary.unitPattern),
                              QRegularExpression::UseUnicodePropertiesOption);
}

QString replaceWords(const QString& command, const Vocabulary& vocabulary, const QRegularExpression& pattern)
{
    QString result;
    qsizetype end = 0;
    for (const QRegularExpressionMatch& match : pattern.globalMatch(command)) {
        result += QStringView(command).sliced(end, match.capturedStart() - end);
        const std::optional<int> value = parseWords(match.captured(), vocabulary);
        result += value ? QString::number(*value) : match.captured();
        end = match.capturedEnd();
    }
    return result + QStringView(command).sliced(end);
}

}  // namespace

std::optional<int> SpokenNumbers::parse(const QString& text)
{
    static const QRegularExpression digits(QStringLiteral("^\\s*[0-9]{1,6}\\s*$"));
    if (digits.match(text).hasMatch()) {
        return text.trimmed().toInt();
    }
    const std::optional<int> value = parseWords(text, english());
    return value ? value : parseWords(text, turkish());
}

QString SpokenNumbers::replaceBeforeUnits(const QString& command)
{
    static const QRegularExpression englishPattern = numberBeforeUnit(english());
    static const QRegularExpression turkishPattern = numberBeforeUnit(turkish());
    return replaceWords(replaceWords(command, english(), englishPattern), turkish(), turkishPattern);
}
