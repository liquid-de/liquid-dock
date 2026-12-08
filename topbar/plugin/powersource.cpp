// SPDX-License-Identifier: GPL-2.0-or-later
#include "powersource.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QDebug>

using namespace Qt::Literals::StringLiterals;

namespace
{
const auto UPower = u"org.freedesktop.UPower"_s;
const auto UPowerPath = u"/org/freedesktop/UPower"_s;
const auto DisplayPath = u"/org/freedesktop/UPower/devices/DisplayDevice"_s;
const auto DeviceInterface = u"org.freedesktop.UPower.Device"_s;
const auto Properties = u"org.freedesktop.DBus.Properties"_s;

// power-profiles-daemon's names, the current one first.
struct ProfilesName {
    QString service;
    QString path;
};
const ProfilesName ProfilesNames[] = {
    {u"org.freedesktop.UPower.PowerProfiles"_s, u"/org/freedesktop/UPower/PowerProfiles"_s},
    {u"net.hadess.PowerProfiles"_s, u"/net/hadess/PowerProfiles"_s},
};

// UPower's Device.Type and Device.State.
enum { TypeBattery = 2 };
enum { StateCharging = 1, StateDischarging = 2, StateFullyCharged = 4, StatePendingCharge = 5 };

QDBusConnection bus()
{
    return QDBusConnection::systemBus();
}

QDBusPendingCall getAll(const QString &service, const QString &path, const QString &interface)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(service, path, Properties, u"GetAll"_s);
    msg << interface;
    return bus().asyncCall(msg);
}

KSharedConfig::Ptr shellConfig()
{
    return KSharedConfig::openConfig(u"liquidshellrc"_s, KConfig::NoGlobals);
}
}

PowerSource::PowerSource(QObject *parent)
    : QObject(parent)
    , m_profilesWatcher(new QDBusServiceWatcher(this))
{
    // Any property change: read them all again, they're few.
    bus().connect(UPower, DisplayPath, Properties, u"PropertiesChanged"_s, this, SLOT(fetchBattery()));
    bus().connect(UPower, UPowerPath, Properties, u"PropertiesChanged"_s, this, SLOT(fetchBattery()));
    fetchBattery();

    m_profilesWatcher->setConnection(bus());
    m_profilesWatcher->setWatchMode(QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration);
    for (const auto &name : ProfilesNames) {
        m_profilesWatcher->addWatchedService(name.service);
    }
    connect(m_profilesWatcher, &QDBusServiceWatcher::serviceRegistered, this, &PowerSource::findProfilesService);
    connect(m_profilesWatcher, &QDBusServiceWatcher::serviceUnregistered, this, &PowerSource::findProfilesService);
    findProfilesService();

    readSettings();
    // Liquid Settings writes with KConfig::Notify; the watcher re-reads the file before telling us.
    m_config = KConfigWatcher::create(shellConfig());
    connect(m_config.data(), &KConfigWatcher::configChanged, this, [this](const KConfigGroup &group) {
        if (group.name() == "Tray"_L1) {
            readSettings();
        }
    });
}

void PowerSource::fetchBattery()
{
    auto *display = new QDBusPendingCallWatcher(getAll(UPower, DisplayPath, DeviceInterface), this);
    connect(display, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
        call->deleteLater();
        QDBusPendingReply<QVariantMap> reply = *call;
        if (reply.isError()) {
            return;
        }
        const bool had = hasBattery();
        m_display = reply.value();
        Q_EMIT batteryChanged();
        if (had != hasBattery()) {
            readSettings(); // the default for ShowBattery follows
        }
        if (hasBattery() && !m_capacityFetched) {
            fetchCapacity();
        }
    });
    auto *daemon = new QDBusPendingCallWatcher(getAll(UPower, UPowerPath, UPower), this);
    connect(daemon, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
        call->deleteLater();
        QDBusPendingReply<QVariantMap> reply = *call;
        if (reply.isError()) {
            return;
        }
        const bool onBattery = reply.value().value(u"OnBattery"_s).toBool();
        if (onBattery != m_onBattery) {
            m_onBattery = onBattery;
            Q_EMIT batteryChanged();
        }
    });
}

// The display device has no Capacity: take the first real system battery's.
void PowerSource::fetchCapacity()
{
    m_capacityFetched = true;
    const QDBusMessage msg = QDBusMessage::createMethodCall(UPower, UPowerPath, UPower, u"EnumerateDevices"_s);
    auto *watcher = new QDBusPendingCallWatcher(bus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
        call->deleteLater();
        QDBusPendingReply<QList<QDBusObjectPath>> reply = *call;
        if (reply.isError()) {
            return;
        }
        for (const QDBusObjectPath &path : reply.value()) {
            QDBusPendingReply<QVariantMap> device = getAll(UPower, path.path(), DeviceInterface);
            device.waitForFinished(); // a handful of local calls, once
            const QVariantMap p = device.value();
            if (p.value(u"Type"_s).toUInt() == TypeBattery && p.value(u"PowerSupply"_s).toBool()) {
                m_capacity = p.value(u"Capacity"_s).toDouble();
                Q_EMIT batteryChanged();
                return;
            }
        }
    });
}

bool PowerSource::hasBattery() const
{
    return m_display.value(u"IsPresent"_s).toBool() && m_display.value(u"Type"_s).toUInt() == TypeBattery;
}

double PowerSource::percentage() const
{
    return m_display.value(u"Percentage"_s).toDouble();
}

bool PowerSource::charging() const
{
    return m_display.value(u"State"_s).toUInt() == StateCharging;
}

bool PowerSource::fullyCharged() const
{
    const uint state = m_display.value(u"State"_s).toUInt();
    return state == StateFullyCharged || (state == StatePendingCharge && pluggedIn());
}

bool PowerSource::pluggedIn() const
{
    return hasBattery() && !m_onBattery;
}

qlonglong PowerSource::timeToEmpty() const
{
    return m_display.value(u"State"_s).toUInt() == StateDischarging ? m_display.value(u"TimeToEmpty"_s).toLongLong() : 0;
}

qlonglong PowerSource::timeToFull() const
{
    return charging() ? m_display.value(u"TimeToFull"_s).toLongLong() : 0;
}

double PowerSource::energyRate() const
{
    return m_display.value(u"EnergyRate"_s).toDouble();
}

void PowerSource::findProfilesService()
{
    const auto *iface = bus().interface();
    QString service;
    QString path;
    for (const auto &name : ProfilesNames) {
        if (iface && iface->isServiceRegistered(name.service)) {
            service = name.service;
            path = name.path;
            break;
        }
    }
    if (service == m_profilesService) {
        return;
    }
    if (!m_profilesService.isEmpty()) {
        bus().disconnect(m_profilesService, m_profilesPath, Properties, u"PropertiesChanged"_s, this, SLOT(fetchProfiles()));
    }
    m_profilesService = service;
    m_profilesPath = path;
    m_profiles.clear();
    m_activeProfile.clear();
    m_performanceDegraded.clear();
    Q_EMIT profilesChanged();
    if (!service.isEmpty()) {
        bus().connect(service, path, Properties, u"PropertiesChanged"_s, this, SLOT(fetchProfiles()));
        fetchProfiles();
    }
}

void PowerSource::fetchProfiles()
{
    if (m_profilesService.isEmpty()) {
        return;
    }
    // Both names have the interface under the service's own name.
    auto *watcher = new QDBusPendingCallWatcher(getAll(m_profilesService, m_profilesPath, m_profilesService), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
        call->deleteLater();
        QDBusPendingReply<QVariantMap> reply = *call;
        if (reply.isError()) {
            return;
        }
        const QVariantMap p = reply.value();
        // Profiles: aa{sv}, each with a "Profile" name.
        QStringList available;
        const QDBusArgument list = p.value(u"Profiles"_s).value<QDBusArgument>();
        list.beginArray();
        while (!list.atEnd()) {
            QVariantMap profile;
            list >> profile;
            available.append(profile.value(u"Profile"_s).toString());
        }
        list.endArray();
        // Saver to performance, as the popup lists them.
        QStringList ordered;
        for (const QString &name : {u"power-saver"_s, u"balanced"_s, u"performance"_s}) {
            if (available.contains(name)) {
                ordered.append(name);
            }
        }
        m_profiles = ordered;
        m_activeProfile = p.value(u"ActiveProfile"_s).toString();
        m_performanceDegraded = p.value(u"PerformanceDegraded"_s).toString();
        Q_EMIT profilesChanged();
    });
}

void PowerSource::setActiveProfile(const QString &profile)
{
    if (m_profilesService.isEmpty() || !m_profiles.contains(profile) || profile == m_activeProfile) {
        return;
    }
    QDBusMessage msg = QDBusMessage::createMethodCall(m_profilesService, m_profilesPath, Properties, u"Set"_s);
    msg << m_profilesService << u"ActiveProfile"_s << QVariant::fromValue(QDBusVariant(profile));
    // Shown at once; PropertiesChanged confirms it, or the refetch after an error puts it back.
    m_activeProfile = profile;
    Q_EMIT profilesChanged();
    auto *watcher = new QDBusPendingCallWatcher(bus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
        call->deleteLater();
        if (call->isError()) {
            qWarning() << "liquidshell: can't set the power profile:" << call->error().message();
            fetchProfiles();
        }
    });
}

void PowerSource::readSettings()
{
    const KConfigGroup tray = shellConfig()->group(u"Tray"_s);
    const bool show = tray.readEntry("ShowBattery", hasBattery());
    const bool showPercentage = tray.readEntry("ShowBatteryPercentage", false);
    if (show != m_show || showPercentage != m_showPercentage) {
        m_show = show;
        m_showPercentage = showPercentage;
        Q_EMIT settingsChanged();
    }
}
