#pragma once

#include "Theme.h"
#include "QGCPalette.h"

#include <QtGui/QGuiApplication>
#include <QtGui/QIcon>
#include <QtGui/QPainter>
#include <QtSvg/QSvgRenderer>
#include <QtGui/QRasterWindow>
#include <QtGui/QScreen>
#include <memory>

namespace VoiceUavTheme {

inline QString iconPath()
{
    return QGCPalette::globalTheme() == QGCPalette::Cankaya
        ? QStringLiteral(":/voice-uav/mark-cankaya.svg") : QStringLiteral(":/voice-uav/mark.svg");
}

inline void applyBranding()
{
    if (enabled()) {
        // Leave applicationName, the settings namespace and the executable unchanged.
        QGuiApplication::setApplicationDisplayName(QStringLiteral("Voice UAV"));
    }
}

class StartupBanner final : public QRasterWindow
{
public:
    StartupBanner()
    {
        setFlags(Qt::SplashScreen | Qt::WindowDoesNotAcceptFocus);
        resize(440, 160);
        if (screen()) {
            setPosition(screen()->availableGeometry().center() - QPoint(width() / 2, height() / 2));
        }
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        const bool bee = QGCPalette::globalTheme() == QGCPalette::Cankaya;
        painter.fillRect(QRect(QPoint(), size()), QColor(bee ? "#10100F" : "#0D1928"));
        QSvgRenderer mark(iconPath());
        mark.render(&painter, QRectF(40, 36, 88, 88));
        QFont font(QStringLiteral("Open Sans"));
        font.setPixelSize(38);
        font.setWeight(QFont::DemiBold);
        painter.setFont(font);
        painter.setPen(QColor("#F0F6FB"));
        painter.drawText(QPointF(149, 80), QGuiApplication::applicationDisplayName());
        font.setPixelSize(12);
        font.setLetterSpacing(QFont::AbsoluteSpacing, 2);
        painter.setFont(font);
        painter.setPen(QColor(bee ? "#FFCF24" : "#57E2CC"));
        painter.drawText(QPointF(151, 106), QStringLiteral("GROUND CONTROL"));
    }
};

inline std::unique_ptr<StartupBanner> showSplash()
{
#if !defined(Q_OS_ANDROID) && !defined(Q_OS_IOS)
    if (enabled()) {
        auto splash = std::make_unique<StartupBanner>();
        splash->show();
        QGuiApplication::sync();
        return splash;
    }
#endif
    return {};
}

} // namespace VoiceUavTheme
