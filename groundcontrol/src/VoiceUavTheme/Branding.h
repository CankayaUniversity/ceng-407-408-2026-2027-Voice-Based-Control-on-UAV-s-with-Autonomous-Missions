#pragma once

#include <QtGui/QGuiApplication>
#include <QtGui/QIcon>
#include <QtGui/QPainter>
#include <QtGui/QRasterWindow>
#include <QtGui/QScreen>
#include <QtSvg/QSvgRenderer>
#include <memory>

#include "Theme.h"

namespace VoiceUavTheme {

inline void applyBranding()
{
    if (enabled()) {
        // Leave applicationName, the settings namespace and the executable unchanged.
        QGuiApplication::setApplicationDisplayName(QStringLiteral("Voice UAV"));
        QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/voice-uav/mark.svg")));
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
        painter.fillRect(QRect(QPoint(), size()), QColor("#10100F"));
        QSvgRenderer mark(QStringLiteral(":/voice-uav/mark.svg"));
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
        painter.setPen(QColor("#FFCF24"));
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

}  // namespace VoiceUavTheme
