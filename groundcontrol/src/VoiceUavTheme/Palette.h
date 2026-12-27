#pragma once

#include "../QmlControls/QGCPalette.h"
#include "Theme.h"

namespace VoiceUavTheme {

// Keep flight, camera and terrain semantics from QGC Dark unless explicitly listed.
// Omitted disabled values retain the active color.
struct Swatch
{
    const char* role;
    const char* active;
    const char* disabled = nullptr;
};

inline constexpr Swatch colors[] = {
    {"window", "#10100F"},
    {"windowTransparent", "#F510100F"},
    {"windowShade", "#20201E"},
    {"windowShadeDark", "#090909"},
    {"windowShadeLight", "#484740"},
    {"text", "#FAF9F3", "#AAA89E"},
    {"colorGrey", "#C8C6BB"},
    {"groupBorder", "#55544C"},
    {"button", "#33332F", "#252521"},
    {"buttonBorder", "#858378", "#484740"},
    {"buttonText", "#FCFBF6", "#A9A79B"},
    {"buttonHighlight", "#FFCF24", "#655321"},
    {"buttonHighlightText", "#12110C", "#F2E7C6"},
    {"primaryButton", "#FFCF24", "#544820"},
    {"primaryButtonText", "#12110C", "#E9DCB4"},
    {"textField", "#0A0A09", "#191916"},
    {"textFieldText", "#FAF9F3", "#AAA89E"},
    {"toolbarBackground", "#10100F"},
    {"toolStripHoverColor", "#40371A"},
    {"missionItemEditor", "#392F12"},
    {"brandingPurple", "#4B3B0D"},
    {"brandingBlue", "#FFCF24"},
    {"colorBlue", "#79CBFF"},
    {"colorGreen", "#5BE5A2"},
    {"colorYellowGreen", "#C2EB77"},
    {"colorYellow", "#FFF197"},
    {"colorOrange", "#FFA462"},
    {"colorRed", "#FF8793"},
    {"warningText", "#FF96A2"},
    {"modifiedParamValue", "#FFB463"},
    {"mapButton", "#151512"},
    {"mapButtonHighlight", "#765400"},
    {"mapIndicator", "#765400"},
    {"mapIndicatorChild", "#494233"},
};

inline void apply(QMap<int, QMap<int, QMap<QString, QColor>>>& palette)
{
    if (!enabled()) {
        return;
    }
    auto& dark = palette[QGCPalette::Dark];
    for (const auto& swatch : colors) {
        const QString role = QString::fromLatin1(swatch.role);
        dark[QGCPalette::ColorGroupEnabled][role] = QColor(swatch.active);
        dark[QGCPalette::ColorGroupDisabled][role] = QColor(swatch.disabled ? swatch.disabled : swatch.active);
    }
    palette[QGCPalette::Light] = dark;
}

}  // namespace VoiceUavTheme
