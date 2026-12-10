// SPDX-License-Identifier: GPL-2.0-or-later
#include "appearance.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

Appearance::Appearance(QObject *parent)
    : QObject(parent)
{
    checkGlass();
}

void Appearance::checkGlass()
{
    QDBusMessage message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/Effects"),
                                                          QStringLiteral("org.kde.kwin.Effects"), QStringLiteral("isEffectLoaded"));
    message << QStringLiteral("liquidglass");
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<bool> reply = *call;
        call->deleteLater();
        const bool available = reply.isValid() && reply.value();
        if (available != m_glassAvailable) {
            m_glassAvailable = available;
            Q_EMIT glassAvailableChanged();
        }
    });
}

QColor Appearance::foreground() const
{
    return QColor(255, 255, 255);
}

QColor Appearance::secondary() const
{
    return QColor(255, 255, 255, 140);
}

QColor Appearance::tertiary() const
{
    return QColor(255, 255, 255, 80);
}

QColor Appearance::accent() const
{
    return QColor(10, 132, 255);
}

QColor Appearance::hover() const
{
    return QColor(255, 255, 255, 28);
}

QColor Appearance::separator() const
{
    return QColor(255, 255, 255, 34);
}

QColor Appearance::tile() const
{
    return QColor(255, 255, 255, 22);
}

QColor Appearance::control() const
{
    return QColor(255, 255, 255, 42);
}

QColor Appearance::fallbackFill() const
{
    return QColor(30, 30, 32, 225);
}
