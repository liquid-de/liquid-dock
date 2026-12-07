// SPDX-License-Identifier: GPL-2.0-or-later
//
// The menu sections follow Plasma's task manager (plasma-desktop, applets/taskmanager/backend.cpp)
// so the dock offers the same jump-list actions and recent documents as the taskbar.

#include "dockbackend.h"

#include <KApplicationTrader>
#include <KConfigGroup>
#include <KConfigWatcher>
#include <KSharedConfig>
#include <KDesktopFile>
#include <KIO/ApplicationLauncherJob>
#include <KIO/CommandLauncherJob>
#include <KIO/Global>
#include <KIO/OpenUrlJob>
#include <KService>
#include <KServiceAction>

#include <PlasmaActivities/Stats/Cleaning>
#include <PlasmaActivities/Stats/Query>
#include <PlasmaActivities/Stats/ResultSet>
#include <PlasmaActivities/Stats/Terms>

#include <LayerShellQt/Window>

#include <QAction>
#include <algorithm>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QMenu>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegion>
#include <QScreen>
#include <QStandardPaths>
#include <QWindow>

Q_LOGGING_CATEGORY(LIQUIDDOCK, "liquiddock", QtInfoMsg)

namespace KAStats = KActivities::Stats;
using namespace KAStats;
using namespace KAStats::Terms;

namespace
{

// "applications:org.kde.dolphin.desktop" (what the task manager uses) or a .desktop file URL.
KService::Ptr serviceForLauncher(const QUrl &launcherUrl)
{
    if (!launcherUrl.isValid()) {
        return {};
    }
    if (launcherUrl.scheme() == QLatin1String("applications")) {
        return KService::serviceByMenuId(launcherUrl.path());
    }
    if (launcherUrl.isLocalFile() && KDesktopFile::isDesktopFile(launcherUrl.toLocalFile())) {
        return KService::serviceByDesktopPath(launcherUrl.toLocalFile());
    }
    return {};
}

// Recent-document queries are keyed by the desktop file name without ".desktop".
QString agentForService(const KService::Ptr &service)
{
    QString agent = service->storageId();
    if (agent.endsWith(QLatin1String(".desktop"))) {
        agent.chop(8);
    }
    return agent;
}

void startJob(KJob *job)
{
    QObject::connect(job, &KJob::result, job, [job]() {
        if (job->error()) {
            qCWarning(LIQUIDDOCK) << "Launch failed:" << job->errorString();
        }
    });
    job->start();
}

// Qt doesn't know where the compositor put a layer-shell surface and assumes the screen's
// top-left corner. Menus are positioned (and kept on screen) in global coordinates, so tell Qt
// the real position, worked out the way the compositor does: from the anchors and margins.
void syncLayerShellPosition(QWindow *window)
{
    auto *layer = LayerShellQt::Window::get(window);
    QScreen *screen = window->screen();
    if (!layer || !screen) {
        return;
    }
    const QRect area = screen->geometry();
    const QMargins m = layer->margins();
    const auto anchors = layer->anchors();
    const auto place = [](bool start, bool end, int areaStart, int areaSize, int size, int marginStart, int marginEnd) {
        if (start && !end) {
            return areaStart + marginStart;
        }
        if (end && !start) {
            return areaStart + areaSize - size - marginEnd;
        }
        if (start && end) { // stretched or centred between the margins
            return areaStart + marginStart + (areaSize - marginStart - marginEnd - size) / 2;
        }
        return areaStart + (areaSize - size) / 2;
    };
    window->setPosition(place(anchors & LayerShellQt::Window::AnchorLeft, anchors & LayerShellQt::Window::AnchorRight,
                              area.x(), area.width(), window->width(), m.left(), m.right()),
                        place(anchors & LayerShellQt::Window::AnchorTop, anchors & LayerShellQt::Window::AnchorBottom,
                              area.y(), area.height(), window->height(), m.top(), m.bottom()));
}

QVariantMap entry(const QString &kind, const QString &text = {}, const QString &icon = {})
{
    return {{QStringLiteral("kind"), kind}, {QStringLiteral("text"), text}, {QStringLiteral("icon"), icon}};
}

} // namespace

// The dock's settings, written by Liquid Settings (Desktop & Dock) with KConfig::Notify.
// [Dock] IconSize: full-size icons in pixels; the dock's height follows (icon plus padding).
// Keep the range and default in step with Liquid Settings (src/pages/liquidshell/dock.cpp).
static KSharedConfig::Ptr shellConfig()
{
    return KSharedConfig::openConfig(QStringLiteral("liquidshellrc"), KConfig::NoGlobals);
}

DockBackend::DockBackend(QObject *parent)
    : QObject(parent)
{
    readSettings();
    m_watcher = KConfigWatcher::create(shellConfig());
    // The watcher re-reads the file before telling us.
    connect(m_watcher.data(), &KConfigWatcher::configChanged, this, [this](const KConfigGroup &group) {
        if (group.name() == QLatin1String("Dock")) {
            readSettings();
        }
    });
}

void DockBackend::readSettings()
{
    const int size = std::clamp(shellConfig()->group(QStringLiteral("Dock")).readEntry("IconSize", 64), 32, 128);
    if (size != m_iconSize) {
        m_iconSize = size;
        Q_EMIT iconSizeChanged();
    }
}

int DockBackend::iconSize() const
{
    return m_iconSize;
}

DockBackend::~DockBackend()
{
    delete m_menu;
}

bool DockBackend::menuOpen() const
{
    return m_menuOpen;
}

void DockBackend::setMenuOpen(bool open)
{
    if (m_menuOpen != open) {
        m_menuOpen = open;
        Q_EMIT menuOpenChanged();
    }
}

void DockBackend::showMenu(QQuickItem *item, const QPointF &scenePosition, const QVariantList &entries)
{
    QQuickWindow *window = item ? item->window() : nullptr;
    if (!window) {
        return;
    }
    if (m_menu) {
        m_menu->close();
    }

    auto *menu = new QMenu;
    menu->setAttribute(Qt::WA_DeleteOnClose);
    // A '&' in a window title or file name would otherwise become a mnemonic.
    const auto label = [](const QVariantMap &e) {
        return e.value(QStringLiteral("text")).toString().replace(QLatin1Char('&'), QLatin1String("&&"));
    };

    for (const QVariant &value : entries) {
        const QVariantMap e = value.toMap();
        const QString kind = e.value(QStringLiteral("kind")).toString();
        if (kind == QLatin1String("separator")) {
            menu->addSeparator();
            continue;
        }
        if (kind == QLatin1String("header")) {
            menu->addSection(label(e));
            continue;
        }
        QAction *action = menu->addAction(QIcon::fromTheme(e.value(QStringLiteral("icon")).toString()), label(e));
        action->setCheckable(e.value(QStringLiteral("checkable"), false).toBool());
        action->setChecked(e.value(QStringLiteral("checked"), false).toBool());
        action->setEnabled(e.value(QStringLiteral("enabled"), true).toBool());
        if (e.value(QStringLiteral("bold"), false).toBool()) {
            QFont font = action->font();
            font.setBold(true);
            action->setFont(font);
        }
        const QString id = e.value(QStringLiteral("id")).toString();
        connect(action, &QAction::triggered, this, [this, id]() {
            Q_EMIT menuTriggered(id);
        });
    }

    // On Wayland a menu must be a popup of the window that got the click.
    menu->winId();
    menu->windowHandle()->setTransientParent(window);
    connect(menu, &QMenu::aboutToHide, this, [this]() {
        setMenuOpen(false);
    });
    m_menu = menu;
    setMenuOpen(true);

    // Bottom-left corner at the pointer, so the menu opens upwards from the click.
    syncLayerShellPosition(window);
    const QPoint click = window->mapToGlobal(scenePosition).toPoint();
    menu->popup(QPoint(click.x(), click.y() - menu->sizeHint().height()));
}

QVariantList DockBackend::jumpListActions(const QUrl &launcherUrl) const
{
    QVariantList result;
    const KService::Ptr service = serviceForLauncher(launcherUrl);
    if (!service) {
        return result;
    }

    const auto actions = service->actions();
    for (const KServiceAction &action : actions) {
        if (action.noDisplay()) {
            continue;
        }
        if (action.isSeparator()) {
            result << entry(QStringLiteral("separator"));
            continue;
        }
        QVariantMap item = entry(QStringLiteral("action"), action.text(), action.icon());
        item[QStringLiteral("launcherUrl")] = launcherUrl;
        item[QStringLiteral("actionName")] = action.name();
        result << item;
    }
    return result;
}

void DockBackend::runJumpListAction(const QUrl &launcherUrl, const QString &actionName) const
{
    const KService::Ptr service = serviceForLauncher(launcherUrl);
    if (!service) {
        return;
    }
    const auto actions = service->actions();
    for (const KServiceAction &action : actions) {
        if (action.name() == actionName) {
            startJob(new KIO::ApplicationLauncherJob(action));
            return;
        }
    }
}

QVariantList DockBackend::recentDocuments(const QUrl &launcherUrl) const
{
    QVariantList items;
    const KService::Ptr service = serviceForLauncher(launcherUrl);
    if (!service) {
        return items;
    }

    const QString agent = agentForService(service);
    const KAStats::ResultSet results(UsedResources | RecentlyUsedFirst | Agent(agent) | Type::any() | Activity::current());

    bool allFolders = true;
    bool allDownloads = true;
    bool allRemoteWithoutFileName = true;
    const QString downloadsPath = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);

    for (auto it = results.begin(); it != results.end() && items.size() < 5; ++it) {
        const QString mimeType = (*it).mimetype();
        const QUrl url = (*it).url();
        if (!url.isValid()) {
            continue;
        }

        allFolders = allFolders && mimeType == QLatin1String("inode/directory");
        allDownloads = allDownloads && url.toLocalFile().startsWith(downloadsPath);
        allRemoteWithoutFileName = allRemoteWithoutFileName && !url.isLocalFile() && url.fileName().isEmpty();

        const QString name = (url.isLocalFile() && !url.fileName().isEmpty()) ? url.fileName() : url.toDisplayString();
        QVariantMap item = entry(QStringLiteral("recent"), name, KIO::iconNameForUrl(url));
        item[QStringLiteral("launcherUrl")] = launcherUrl;
        item[QStringLiteral("url")] = url;
        item[QStringLiteral("mimeType")] = mimeType;
        items << item;
    }

    if (items.isEmpty()) {
        return items;
    }

    QString heading = QStringLiteral("Recent Files");
    QString forget = QStringLiteral("Forget Recent Files");
    if (allDownloads) {
        heading = QStringLiteral("Recent Downloads");
        forget = QStringLiteral("Forget Recent Downloads");
    } else if (allRemoteWithoutFileName) {
        heading = QStringLiteral("Recent Connections");
        forget = QStringLiteral("Forget Recent Connections");
    } else if (allFolders) {
        heading = QStringLiteral("Recent Places");
        forget = QStringLiteral("Forget Recent Places");
    }

    items.prepend(entry(QStringLiteral("header"), heading));
    QVariantMap forgetItem = entry(QStringLiteral("forget"), forget, QStringLiteral("edit-clear-history"));
    forgetItem[QStringLiteral("launcherUrl")] = launcherUrl;
    items << forgetItem;
    return items;
}

void DockBackend::openRecentDocument(const QUrl &launcherUrl, const QUrl &url, const QString &mimeType) const
{
    KService::Ptr service = serviceForLauncher(launcherUrl);
    if (!service || !url.isValid()) {
        return;
    }
    // Some apps record files they can't open themselves (Spectacle saves screenshots):
    // fall back to the preferred app for that file type.
    if (!mimeType.isEmpty() && mimeType != QLatin1String("application/octet-stream") && !service->hasMimeType(mimeType)) {
        service = KApplicationTrader::preferredService(mimeType);
        if (!service) {
            return;
        }
    }
    auto *job = new KIO::ApplicationLauncherJob(service);
    job->setUrls({url});
    startJob(job);
}

void DockBackend::forgetRecentDocuments(const QUrl &launcherUrl) const
{
    const KService::Ptr service = serviceForLauncher(launcherUrl);
    if (!service) {
        return;
    }
    KAStats::forgetResources(UsedResources | Agent(agentForService(service)) | Type::any() | Activity::current());
}

QUrl DockBackend::launcherUrlForDrop(const QUrl &url) const
{
    if (url.scheme() == QLatin1String("applications")) {
        return KService::serviceByMenuId(url.path()) ? url : QUrl();
    }
    if (!url.isLocalFile()) {
        return {};
    }
    const QString path = url.toLocalFile();
    if (!path.endsWith(QLatin1String(".desktop")) || !KDesktopFile::isDesktopFile(path)) {
        return {};
    }
    if (KDesktopFile(path).readType() != QLatin1String("Application")) {
        return {}; // e.g. a link to a web page or a folder
    }
    // A copy of (or link to) an installed app's entry, as made by "Add to Desktop".
    const QString storageId = QFileInfo(path).fileName();
    if (const KService::Ptr service = KService::serviceByStorageId(storageId); service && !service->exec().isEmpty()) {
        return QUrl(QStringLiteral("applications:") + service->storageId());
    }
    return QUrl::fromLocalFile(path);
}

void DockBackend::openUrl(const QUrl &url) const
{
    if (!url.isValid()) {
        return;
    }
    auto *job = new KIO::OpenUrlJob(url);
    startJob(job);
}

bool DockBackend::canEditApplication(const QUrl &launcherUrl) const
{
    return serviceForLauncher(launcherUrl) && !QStandardPaths::findExecutable(QStringLiteral("kmenuedit")).isEmpty();
}

void DockBackend::editApplication(const QUrl &launcherUrl) const
{
    const KService::Ptr service = serviceForLauncher(launcherUrl);
    if (!service) {
        return;
    }
    // kmenuedit opens the entry given as "/<menu path><menu id>".
    startJob(new KIO::CommandLauncherJob(QStringLiteral("kmenuedit"), {QLatin1Char('/') + service->menuId()}));
}

void DockBackend::setLayerMargins(QWindow *window, int left, int top, int right, int bottom) const
{
    if (auto *layer = LayerShellQt::Window::get(window)) {
        layer->setMargins(QMargins(left, top, right, bottom));
    }
}

void DockBackend::setInputRect(QWindow *window, const QRectF &rect) const
{
    if (!window) {
        return;
    }
    window->setMask(rect.isEmpty() ? QRegion() : QRegion(rect.toAlignedRect()));
}
