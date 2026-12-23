#pragma once

#include "Theme.h"
#include "../QmlControls/QGCPalette.h"

namespace VoiceUavTheme {

// Keep flight, camera and terrain semantics from QGC unless explicitly listed.
// Each row supplies light and dark values. Omitted disabled values retain the surface.
struct Swatch {
    const char* role;
    const char* light;
    const char* dark;
    const char* disabledLight = nullptr;
    const char* disabledDark = nullptr;
};

inline constexpr Swatch colors[] = {
    {"window",              "#F6F9FC", "#0D1928"},
    {"windowTransparent",   "#F5F6F9FC", "#F50D1928"},
    {"windowShade",         "#E7EEF5", "#17293C"},
    {"windowShadeDark",     "#D6E2EC", "#09121F"},
    {"windowShadeLight",    "#AABECB", "#40566B"},
    {"text",                "#122D43", "#F0F6FB", "#617789", "#8DA2B7"},
    {"colorGrey",           "#485F73", "#ADC1D3"},
    {"groupBorder",         "#A4BACB", "#405A70"},
    {"button",              "#E1EBF2", "#263F55", "#DFE8EF", "#203345"},
    {"buttonBorder",        "#7294A9", "#5E7F96", "#ABBFCE", "#40566B"},
    {"buttonText",          "#112C40", "#F4F9FF", "#62778A", "#93AABE"},
    {"buttonHighlight",     "#00675F", "#57E2CC", "#9BBDBB", "#345E62"},
    {"buttonHighlightText", "#FFFFFF", "#062722", "#214443", "#C2D7D7"},
    {"primaryButton",       "#00675F", "#57E2CC", "#BCD4D5", "#26494E"},
    {"primaryButtonText",   "#FFFFFF", "#062722", "#466367", "#ACC5C7"},
    {"textField",           "#FFFFFF", "#0A1624", "#E2EAF0", "#152538"},
    {"textFieldText",       "#112C40", "#F0F6FB", "#617789", "#8DA2B7"},
    {"toolbarBackground",   "#F6F9FC", "#0D1928"},
    {"toolStripHoverColor", "#CDE8E8", "#23475A"},
    {"missionItemEditor",   "#D4EEEC", "#164044"},
    {"brandingPurple",      "#BDEAE4", "#11433F"},
    {"brandingBlue",        "#00675F", "#57E2CC"},
    {"colorBlue",           "#005E99", "#79CBFF"},
    {"colorGreen",          "#006C4B", "#5BE5A2"},
    {"colorYellowGreen",    "#446400", "#C2EB77"},
    {"colorYellow",         "#805600", "#FFDA72"},
    {"colorOrange",         "#974000", "#FFB463"},
    {"colorRed",            "#B31F38", "#FF8793"},
    {"warningText",         "#AA1936", "#FF96A2"},
    {"modifiedParamValue",  "#974000", "#FFB463"},
    {"mapButton",           "#10273A", "#10273A"},
    {"mapButtonHighlight",  "#00675F", "#00675F"},
    {"mapIndicator",        "#00675F", "#00675F"},
    {"mapIndicatorChild",   "#21465C", "#21465C"},
};

inline void apply(QMap<int, QMap<int, QMap<QString, QColor>>>& palette)
{
    if (!enabled()) {
        return;
    }
    for (const auto& swatch : colors) {
        const QString role = QString::fromLatin1(swatch.role);
        palette[QGCPalette::Light][QGCPalette::ColorGroupEnabled][role] = QColor(swatch.light);
        palette[QGCPalette::Dark][QGCPalette::ColorGroupEnabled][role] = QColor(swatch.dark);
        palette[QGCPalette::Light][QGCPalette::ColorGroupDisabled][role] =
            QColor(swatch.disabledLight ? swatch.disabledLight : swatch.light);
        palette[QGCPalette::Dark][QGCPalette::ColorGroupDisabled][role] =
            QColor(swatch.disabledDark ? swatch.disabledDark : swatch.dark);
    }
}

} // namespace VoiceUavTheme
