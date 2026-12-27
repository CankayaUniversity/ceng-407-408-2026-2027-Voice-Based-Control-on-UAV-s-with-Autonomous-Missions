#pragma once

#include <QtCore/QString>
#include <optional>

/// Whole numbers from 0 to 999 that speech recognition has written as English or Turkish words.
/// All functions expect lower case text.
namespace SpokenNumbers {

/// Returns the value of digits ("12") or number words ("twenty-five", "yirmi beş"), or nothing if the text is
/// anything else.
std::optional<int> parse(const QString& text);

/// Replaces number words with digits, but only directly before a unit: meters, degrees, metre, derece.
/// Words that do not form one number are not changed, so that a command containing them is not recognized.
QString replaceBeforeUnits(const QString& command);

}  // namespace SpokenNumbers
