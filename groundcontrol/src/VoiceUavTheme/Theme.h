#pragma once

#include <QtCore/QtGlobal>

namespace VoiceUavTheme {

inline bool enabled()
{
    // One decision per process, shared by Qt, QML and the palette builder.
    static const bool active = qEnvironmentVariableIntValue("QGC_STOCK_UI") != 1;
    return active;
}

}  // namespace VoiceUavTheme
