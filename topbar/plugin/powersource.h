// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantMap>
#include <QtQmlIntegration>

#include <KConfigWatcher>

class QDBusPendingCallWatcher;
class QDBusServiceWatcher;

// The battery and the power mode, for the bar's battery item. Read over the system bus from
// UPower (the display device: the system battery, or batteries combined; peripherals like a mouse
// aren't in it) and power-profiles-daemon (org.freedesktop.UPower.PowerProfiles, or its older
// name net.hadess.PowerProfiles).
// [Tray] ShowBattery (default: there's a system battery) and ShowBatteryPercentage (default off)
// in liquidshellrc are shared with Liquid Settings (src/pages/liquidshell/tray.cpp): keep the
// keys and defaults alike.
class PowerSource : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool hasBattery READ hasBattery NOTIFY batteryChanged)
    Q_PROPERTY(double percentage READ percentage NOTIFY batteryChanged)
    // Plugged in and charging; fullyCharged: plugged in and full (or not charging, at a limit).
    Q_PROPERTY(bool charging READ charging NOTIFY batteryChanged)
    Q_PROPERTY(bool fullyCharged READ fullyCharged NOTIFY batteryChanged)
    Q_PROPERTY(bool pluggedIn READ pluggedIn NOTIFY batteryChanged)
    // Seconds, 0 while unknown.
    Q_PROPERTY(qlonglong timeToEmpty READ timeToEmpty NOTIFY batteryChanged)
    Q_PROPERTY(qlonglong timeToFull READ timeToFull NOTIFY batteryChanged)
    // Watts, 0 while unknown.
    Q_PROPERTY(double energyRate READ energyRate NOTIFY batteryChanged)
    // Health: full charge now against new, in percent; 0 while unknown.
    Q_PROPERTY(double capacity READ capacity NOTIFY batteryChanged)

    Q_PROPERTY(bool profilesAvailable READ profilesAvailable NOTIFY profilesChanged)
    // Of power-saver, balanced, performance: the ones this machine has.
    Q_PROPERTY(QStringList profiles READ profiles NOTIFY profilesChanged)
    Q_PROPERTY(QString activeProfile READ activeProfile NOTIFY profilesChanged)
    // Why performance is held back (e.g. "lap-detected", "high-operating-temperature"), or empty.
    Q_PROPERTY(QString performanceDegraded READ performanceDegraded NOTIFY profilesChanged)

    Q_PROPERTY(bool show READ show NOTIFY settingsChanged)
    Q_PROPERTY(bool showPercentage READ showPercentage NOTIFY settingsChanged)

public:
    explicit PowerSource(QObject *parent = nullptr);

    bool hasBattery() const;
    double percentage() const;
    bool charging() const;
    bool fullyCharged() const;
    bool pluggedIn() const;
    qlonglong timeToEmpty() const;
    qlonglong timeToFull() const;
    double energyRate() const;
    double capacity() const
    {
        return m_capacity;
    }

    bool profilesAvailable() const
    {
        return !m_profilesService.isEmpty() && !m_profiles.isEmpty();
    }
    QStringList profiles() const
    {
        return m_profiles;
    }
    QString activeProfile() const
    {
        return m_activeProfile;
    }
    QString performanceDegraded() const
    {
        return m_performanceDegraded;
    }

    bool show() const
    {
        return m_show;
    }
    bool showPercentage() const
    {
        return m_showPercentage;
    }

    Q_INVOKABLE void setActiveProfile(const QString &profile);

Q_SIGNALS:
    void batteryChanged();
    void profilesChanged();
    void settingsChanged();

private Q_SLOTS:
    void fetchBattery();
    void fetchProfiles();

private:
    void findProfilesService();
    void fetchCapacity();
    void readSettings();

    QVariantMap m_display;
    bool m_onBattery = false;
    double m_capacity = 0;
    bool m_capacityFetched = false;

    QDBusServiceWatcher *m_profilesWatcher;
    QString m_profilesService;
    QString m_profilesPath;
    QStringList m_profiles;
    QString m_activeProfile;
    QString m_performanceDegraded;

    KConfigWatcher::Ptr m_config;
    bool m_show = false;
    bool m_showPercentage = false;
};
