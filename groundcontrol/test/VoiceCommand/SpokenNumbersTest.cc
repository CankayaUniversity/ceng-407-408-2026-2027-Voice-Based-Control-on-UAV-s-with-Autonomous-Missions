#include "SpokenNumbersTest.h"

#include <QtTest/QTest>

#include "NLU/SpokenNumbers.h"

void SpokenNumbersTest::_testParse_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<int>("expected");  // -1 if the text is not a number

    const auto row = [](const char* text, int expected) { QTest::newRow(text) << QString::fromUtf8(text) << expected; };
    row("12", 12);
    row("zero", 0);
    row("five", 5);
    row("ten", 10);
    row("nineteen", 19);
    row("forty", 40);
    row("twenty five", 25);
    row("twenty-five", 25);
    row("hundred", 100);
    row("a hundred", 100);
    row("one hundred", 100);
    row("one hundred and twenty", 120);
    row("two hundred seventy", 270);
    row("three hundred and fifty nine", 359);
    row("sıfır", 0);
    row("beş", 5);
    row("on", 10);
    row("on iki", 12);
    row("kırk", 40);
    row("yüz", 100);
    row("yüz yirmi", 120);
    row("iki yüz yetmiş", 270);
    row("üç yüz elli dokuz", 359);

    for (const char* const text : {"",
                                   "a",
                                   "and",
                                   "-5",
                                   "5.5",
                                   "five five",
                                   "twenty twelve",
                                   "twenty zero",
                                   "ten five",
                                   "five twenty",
                                   "hundred hundred",
                                   "ten hundred",
                                   "one hundred and",
                                   "hundred zero",
                                   "two point five",
                                   "person",
                                   "beş on",
                                   "bir yüz",
                                   "on on",
                                   "beş buçuk",
                                   "yirmi five"}) {
        row(text, -1);
    }
}

void SpokenNumbersTest::_testParse()
{
    QFETCH(QString, text);
    QFETCH(int, expected);

    QCOMPARE(SpokenNumbers::parse(text).value_or(-1), expected);
}

void SpokenNumbersTest::_testReplaceBeforeUnits_data()
{
    QTest::addColumn<QString>("command");
    QTest::addColumn<QString>("expected");

    const auto row = [](const char* command, const char* expected) {
        QTest::newRow(command) << QString::fromUtf8(command) << QString::fromUtf8(expected);
    };
    row("take off to five meters", "take off to 5 meters");
    row("take off to five metres", "take off to 5 metres");
    row("take off to five meters, and land", "take off to 5 meters, and land");
    row("move left twenty-five meters at two meters per second", "move left 25 meters at 2 meters per second");
    row("turn to one hundred and eighty degrees", "turn to 180 degrees");
    row("irtifayı on beş metreye çıkar", "irtifayı 15 metreye çıkar");
    row("iki yüz yetmiş dereceye dön", "270 dereceye dön");
    row("kalkış yap on metre", "kalkış yap 10 metre");

    const auto unchanged = [&row](const char* command) { row(command, command); };
    unchanged("take off to 5 meters");
    // Only numbers before a unit
    unchanged("follow person three");
    unchanged("üç numaralı kişiyi takip et");
    unchanged("take off to five");
    unchanged("take off to five feet");
    unchanged("five metersx");
    // Not one number. A part of it would be a wrong value.
    unchanged("move left one two meters");
    unchanged("move left five and ten meters");
    unchanged("move left on beş on metre");
}

void SpokenNumbersTest::_testReplaceBeforeUnits()
{
    QFETCH(QString, command);
    QFETCH(QString, expected);

    QCOMPARE(SpokenNumbers::replaceBeforeUnits(command), expected);
}

UT_REGISTER_TEST(SpokenNumbersTest, TestLabel::Unit, TestLabel::Utilities)
