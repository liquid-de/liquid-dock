// SPDX-License-Identifier: GPL-2.0-or-later
#include "systeminfo.h"

#include <KIO/ApplicationLauncherJob>
#include <KIO/CommandLauncherJob>
#include <KService>
#include <Plasma/Containment>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QStandardPaths>
#include <QIcon>
#include <QTextStream>

static QString osReleaseValue(const QString &key)
{
    for (const QString &path : {QStringLiteral("/etc/os-release"), QStringLiteral("/usr/lib/os-release")}) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            continue;
        }
        QTextStream in(&file);
        while (!in.atEnd()) {
            const QString line = in.readLine();
            if (line.startsWith(key + QLatin1Char('='))) {
                QString value = line.mid(key.size() + 1);
                if (value.size() >= 2 && (value.startsWith(QLatin1Char('"')) || value.startsWith(QLatin1Char('\'')))) {
                    value = value.mid(1, value.size() - 2);
                }
                return value;
            }
        }
        return {};
    }
    return {};
}

SystemInfo::SystemInfo(QObject *parent)
    : QObject(parent)
{
    m_distroName = osReleaseValue(QStringLiteral("NAME"));
    const QString logo = osReleaseValue(QStringLiteral("LOGO"));
    if (!logo.isEmpty() && QIcon::hasThemeIcon(logo)) {
        m_logo = logo;
        return;
    }
    // Some distributions install their logo outside the icon theme (e.g. /usr/share/icons/cachyos.svg).
    for (const QString &dir : {QStringLiteral("/usr/share/icons/"), QStringLiteral("/usr/share/pixmaps/")}) {
        for (const QString &ext : {QStringLiteral(".svg"), QStringLiteral(".png")}) {
            if (!logo.isEmpty() && QFile::exists(dir + logo + ext)) {
                m_logo = QUrl::fromLocalFile(dir + logo + ext).toString();
                return;
            }
        }
    }
    m_logo = QStringLiteral("start-here-kde");
}

void SystemInfo::openApplication(const QString &desktopName)
{
    const KService::Ptr service = KService::serviceByDesktopName(desktopName);
    if (!service) {
        qWarning() << "liquidshell: no application" << desktopName;
        return;
    }
    auto *job = new KIO::ApplicationLauncherJob(service);
    job->start();
}

void SystemInfo::openSettings(const QString &page)
{
    if (!QStandardPaths::findExecutable(QStringLiteral("liquid-settings")).isEmpty()) {
        auto *job = new KIO::CommandLauncherJob(QStringLiteral("liquid-settings"), page.isEmpty() ? QStringList() : QStringList{page});
        job->setDesktopName(QStringLiteral("org.kde.liquidsettings"));
        job->start();
        return;
    }
    // System Settings' module for each page the top bar links to.
    static const QHash<QString, QString> modules = {
        {QStringLiteral("wifi"), QStringLiteral("kcm_networkmanagement")},
        {QStringLiteral("network"), QStringLiteral("kcm_networkmanagement")},
        {QStringLiteral("bluetooth"), QStringLiteral("kcm_bluetooth")},
        {QStringLiteral("sound"), QStringLiteral("kcm_pulseaudio")},
        {QStringLiteral("energy"), QStringLiteral("kcm_powerdevilprofilesconfig")},
    };
    const QString module = modules.value(page.section(QLatin1Char('/'), 0, 0));
    auto *job = new KIO::CommandLauncherJob(QStringLiteral("systemsettings"), module.isEmpty() ? QStringList() : QStringList{module});
    job->setDesktopName(QStringLiteral("systemsettings"));
    job->start();
}

QObject *SystemInfo::addApplet(QObject *containment, const QString &plugin)
{
    auto *c = qobject_cast<Plasma::Containment *>(containment);
    if (!c) {
        qWarning() << "liquidshell: not a containment" << containment;
        return nullptr;
    }
    return c->createApplet(plugin);
}

void SystemInfo::unfocusActiveWindow()
{
    static const QString pluginName = QStringLiteral("liquidshell-unfocus");
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    const QString path = dir + QStringLiteral("/liquidshell-unfocus.js");
    if (!QFile::exists(path)) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return;
        }
        file.write("workspace.activeWindow = null;\n");
    }

    auto kwin = [](const QString &path, const QString &interface, const QString &method, const QVariantList &args) {
        QDBusMessage message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), path, interface, method);
        message.setArguments(args);
        return QDBusConnection::sessionBus().asyncCall(message);
    };
    const QString scripting = QStringLiteral("org.kde.kwin.Scripting");

    // Unload the last run's copy (a name can only be loaded once), load it again and run it.
    auto *unload = new QDBusPendingCallWatcher(kwin(QStringLiteral("/Scripting"), scripting, QStringLiteral("unloadScript"), {pluginName}), this);
    connect(unload, &QDBusPendingCallWatcher::finished, this, [=, this] {
        unload->deleteLater();
        auto *load = new QDBusPendingCallWatcher(kwin(QStringLiteral("/Scripting"), scripting, QStringLiteral("loadScript"), {path, pluginName}), this);
        connect(load, &QDBusPendingCallWatcher::finished, this, [=] {
            load->deleteLater();
            const QDBusPendingReply<int> reply = *load;
            if (reply.isValid() && reply.value() >= 0) {
                kwin(QStringLiteral("/Scripting/Script") + QString::number(reply.value()), QStringLiteral("org.kde.kwin.Script"), QStringLiteral("run"), {});
            }
        });
    });
}
