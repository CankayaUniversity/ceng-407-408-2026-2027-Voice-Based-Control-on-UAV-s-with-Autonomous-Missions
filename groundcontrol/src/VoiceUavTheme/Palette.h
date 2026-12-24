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
    {"window",              "#EFF4F3", "#0D1928"},
    {"windowTransparent",   "#F5EFF4F3", "#F50D1928"},
    {"windowShade",         "#E2EBE9", "#17293C"},
    {"windowShadeDark",     "#D4E1DF", "#09121F"},
    {"windowShadeLight",    "#96AEAC", "#40566B"},
    {"text",                "#243B40", "#F0F6FB", "#516567", "#8DA2B7"},
    {"colorGrey",           "#425D60", "#ADC1D3"},
    {"groupBorder",         "#94ACAA", "#405A70"},
    {"button",              "#DAE8E6", "#263F55", "#E3EBEA", "#203345"},
    {"buttonBorder",        "#64817F", "#5E7F96", "#A5B9B6", "#40566B"},
    {"buttonText",          "#203D40", "#F4F9FF", "#506566", "#93AABE"},
    {"buttonHighlight",     "#176760", "#57E2CC", "#A5C5C1", "#345E62"},
    {"buttonHighlightText", "#FFFFFF", "#062722", "#214443", "#C2D7D7"},
    {"primaryButton",       "#176760", "#57E2CC", "#BDD6D2", "#26494E"},
    {"primaryButtonText",   "#FFFFFF", "#062722", "#385854", "#ACC5C7"},
    {"textField",           "#FAFCFB", "#0A1624", "#E0EAE8", "#152538"},
    {"textFieldText",       "#203D40", "#F0F6FB", "#516567", "#8DA2B7"},
    {"toolbarBackground",   "#EFF4F3", "#0D1928"},
    {"toolStripHoverColor", "#CDE4DF", "#23475A"},
    {"missionItemEditor",   "#D1E8E3", "#164044"},
    {"brandingPurple",      "#C4E3DC", "#11433F"},
    {"brandingBlue",        "#176760", "#57E2CC"},
    {"colorBlue",           "#005E99", "#79CBFF"},
    {"colorGreen",          "#006C4B", "#5BE5A2"},
    {"colorYellowGreen",    "#446400", "#C2EB77"},
    {"colorYellow",         "#805600", "#FFDA72"},
    {"colorOrange",         "#974000", "#FFB463"},
    {"colorRed",            "#B31F38", "#FF8793"},
    {"warningText",         "#AA1936", "#FF96A2"},
    {"modifiedParamValue",  "#974000", "#FFB463"},
    {"mapButton",           "#10273A", "#10273A"},
    {"mapButtonHighlight",  "#176760", "#00675F"},
    {"mapIndicator",        "#176760", "#00675F"},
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
