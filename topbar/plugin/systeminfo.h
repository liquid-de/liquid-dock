// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QObject>
#include <QUrl>
#include <QtQmlIntegration>

// Facts about the system for the top bar, e.g. the distribution's logo for the logo menu.
class SystemInfo : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString distroName READ distroName CONSTANT)
    Q_PROPERTY(QString logo READ logo CONSTANT)

public:
    explicit SystemInfo(QObject *parent = nullptr);

    QString distroName() const
    {
        return m_distroName;
    }
    // An icon name, or a file URL when the logo isn't in the icon theme.
    QString logo() const
    {
        return m_logo;
    }

    // Starts an app by its desktop file name (e.g. "systemsettings").
    Q_INVOKABLE void openApplication(const QString &desktopName);
    // Adds a Plasma widget to a containment (the bar's Plasmoid), e.g. the hidden Notifications
    // widget. Not available to QML in this Plasma version.
    Q_INVOKABLE QObject *addApplet(QObject *containment, const QString &plugin);
    // Opens a Liquid Settings page by its id (e.g. "sound", "wifi/known"; see
    // `liquid-settings --list`), or Liquid Settings' main window for an empty id. Without
    // liquid-settings installed it falls back to the matching System Settings module, or to
    // System Settings' main window when there is none.
    Q_INVOKABLE void openSettings(const QString &page = {});
    // Takes focus away from the active window without focusing another, through a short KWin
    // script. A fullscreen window (a game) then drops below the panels, so the bar and the dock
    // can show over it until it's clicked again.
    Q_INVOKABLE void unfocusActiveWindow();

private:
    QString m_distroName;
    QString m_logo;
};
