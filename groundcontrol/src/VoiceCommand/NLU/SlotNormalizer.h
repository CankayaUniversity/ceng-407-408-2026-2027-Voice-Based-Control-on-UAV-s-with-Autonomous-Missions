#pragma once

#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QStringView>
#include <optional>

/// Regex-free bilingual (EN/TR) slot normalizer and clause splitter for GLiNER2 NLU.
class SlotNormalizer
{
public:
    SlotNormalizer() = delete;

    static std::optional<double> parseNumber(QStringView text);
    static std::optional<double> parseDistanceMeters(QStringView text);
    static std::optional<double> parseSpeedMetersPerSec(QStringView text);
    static std::optional<double> parseHeadingDegrees(QStringView text);
    static std::optional<QString> parseDirection(QStringView text);
    static std::optional<int> parseVehicleId(QStringView text);
    static QStringList splitClauses(const QString& transcript);
};
