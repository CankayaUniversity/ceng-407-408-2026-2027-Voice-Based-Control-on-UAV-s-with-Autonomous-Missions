#pragma once

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <functional>

class Fact;

/// \brief Manages global Push-to-Talk keyboard shortcut filtering and Push-to-Talk Fact synchronization.
class PttShortcutHandler : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(PttShortcutHandler)

public:
    explicit PttShortcutHandler(std::function<bool()> canActivate, QObject* parent = nullptr);
    ~PttShortcutHandler() override;

    void init(Fact* pushToTalkKeyFact);

    QString pushToTalkKey() const { return _pushToTalkKey; }

    void setPushToTalkKey(const QString& key);

    bool isKeyPressed() const { return _isKeyPressed; }

    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void pushToTalkKeyChanged(const QString& key);
    void pttPressed();
    void pttReleased();

private slots:
    void _onFactValueChanged();

private:
    bool _matchesPttKey(int key, const QString& text) const;
    static bool _isTextInputFocused();

    std::function<bool()> _canActivate;
    QPointer<Fact> _pushToTalkKeyFact;
    QString _pushToTalkKey = QStringLiteral("P");
    bool _isKeyPressed = false;
    bool _isEventFilterInstalled = false;
};
