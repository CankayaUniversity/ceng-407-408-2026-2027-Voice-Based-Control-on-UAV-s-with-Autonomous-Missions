#include "PttShortcutHandler.h"

#include <QtCore/QCoreApplication>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtGui/QKeySequence>

#include "Fact.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(PttShortcutHandlerLog, "VoiceCommand.PttShortcutHandler")

PttShortcutHandler::PttShortcutHandler(std::function<bool()> canActivate, QObject* parent)
    : QObject(parent), _canActivate(std::move(canActivate))
{
}

PttShortcutHandler::~PttShortcutHandler()
{
    if (_isEventFilterInstalled && qApp) {
        qApp->removeEventFilter(this);
        _isEventFilterInstalled = false;
    }
}

void PttShortcutHandler::init(Fact* pushToTalkKeyFact)
{
    if (_pushToTalkKeyFact) {
        disconnect(_pushToTalkKeyFact, &Fact::rawValueChanged, this, &PttShortcutHandler::_onFactValueChanged);
    }

    _pushToTalkKeyFact = pushToTalkKeyFact;
    if (_pushToTalkKeyFact) {
        const QString savedKey = _pushToTalkKeyFact->rawValue().toString().trimmed();
        if (!savedKey.isEmpty()) {
            _pushToTalkKey = savedKey;
        }
        (void) connect(_pushToTalkKeyFact, &Fact::rawValueChanged, this, &PttShortcutHandler::_onFactValueChanged);
    }

    if (!_isEventFilterInstalled && qApp) {
        qApp->installEventFilter(this);
        _isEventFilterInstalled = true;
        qCDebug(PttShortcutHandlerLog) << "Global PTT shortcut event filter installed. Key:" << _pushToTalkKey;
    }
}

void PttShortcutHandler::setPushToTalkKey(const QString& key)
{
    const QString trimmed = key.trimmed();
    if (_pushToTalkKey == trimmed || trimmed.isEmpty()) {
        return;
    }

    _pushToTalkKey = trimmed;
    if (_pushToTalkKeyFact && _pushToTalkKeyFact->rawValue().toString() != trimmed) {
        _pushToTalkKeyFact->setRawValue(trimmed);
    }

    emit pushToTalkKeyChanged(_pushToTalkKey);
    qCDebug(PttShortcutHandlerLog) << "Push-to-Talk shortcut updated to:" << _pushToTalkKey;
}

bool PttShortcutHandler::eventFilter(QObject* watched, QEvent* event)
{
    Q_UNUSED(watched);

    if (!event) {
        return false;
    }

    const QEvent::Type type = event->type();
    if (type != QEvent::KeyPress && type != QEvent::KeyRelease) {
        return false;
    }

    auto* keyEvent = static_cast<QKeyEvent*>(event);
    if (keyEvent->isAutoRepeat()) {
        return false;
    }

    if (type == QEvent::KeyPress) {
        if (_isTextInputFocused()) {
            return false;
        }

        if (_matchesPttKey(keyEvent->key(), keyEvent->text())) {
            if (_canActivate && !_canActivate()) {
                qCDebug(PttShortcutHandlerLog) << "PTT key ignored: activation gate rejected";
                return false;
            }

            _isKeyPressed = true;
            emit pttPressed();
            return true;
        }
    } else if (type == QEvent::KeyRelease) {
        if (_isKeyPressed && _matchesPttKey(keyEvent->key(), keyEvent->text())) {
            _isKeyPressed = false;
            emit pttReleased();
            return true;
        }
    }

    return false;
}

void PttShortcutHandler::_onFactValueChanged()
{
    if (!_pushToTalkKeyFact) {
        return;
    }

    const QString newKey = _pushToTalkKeyFact->rawValue().toString().trimmed();
    if (!newKey.isEmpty() && newKey != _pushToTalkKey) {
        _pushToTalkKey = newKey;
        emit pushToTalkKeyChanged(_pushToTalkKey);
        qCDebug(PttShortcutHandlerLog) << "Push-to-Talk key updated from Fact:" << _pushToTalkKey;
    }
}

bool PttShortcutHandler::_matchesPttKey(int key, const QString& text) const
{
    if (_pushToTalkKey.isEmpty()) {
        return false;
    }

    if (_pushToTalkKey.length() == 1) {
        if (!text.isEmpty() && text.compare(_pushToTalkKey, Qt::CaseInsensitive) == 0) {
            return true;
        }

        const QChar targetChar = _pushToTalkKey.at(0).toUpper();
        if (key == targetChar.unicode()) {
            return true;
        }
    } else {
        const QKeySequence seq(_pushToTalkKey);
        if (!seq.isEmpty() && key == seq[0].toCombined()) {
            return true;
        }
    }

    return false;
}

bool PttShortcutHandler::_isTextInputFocused()
{
    QObject* focusObj = QGuiApplication::focusObject();
    if (!focusObj) {
        return false;
    }

    const QString className = QString::fromLatin1(focusObj->metaObject()->className());
    return (className.contains(QStringLiteral("TextInput"), Qt::CaseInsensitive) ||
            className.contains(QStringLiteral("TextEdit"), Qt::CaseInsensitive) ||
            className.contains(QStringLiteral("TextField"), Qt::CaseInsensitive) ||
            className.contains(QStringLiteral("FactTextField"), Qt::CaseInsensitive) ||
            className.contains(QStringLiteral("LineEdit"), Qt::CaseInsensitive));
}
