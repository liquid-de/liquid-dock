// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QQmlEngine>
#include <QRectF>
#include <QUrl>
#include <QVariantList>

#include <QWindow>

#include <KConfigWatcher>

class QMenu;


/**
 * Things the QML dock can't do on its own: read an app's desktop actions and recent
 * files for its context menu, launch them, and configure the layer-shell surface.
 *
 * Menu entries are returned as plain maps so QML can build the menu from them:
 *   { kind: "action" | "recent" | "header" | "separator", text, icon, ... }
 */
class DockBackend : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    /// True while a menu from showMenu() is open.
    Q_PROPERTY(bool menuOpen READ menuOpen NOTIFY menuOpenChanged)

    /// Full-size icon size in pixels, from [Dock] IconSize in liquidshellrc (followed live).
    Q_PROPERTY(int iconSize READ iconSize NOTIFY iconSizeChanged)

public:
    explicit DockBackend(QObject *parent = nullptr);
    ~DockBackend() override;

    bool menuOpen() const;
    int iconSize() const;

    /// Shows a native menu (QMenu, drawn by the user's widget style like every other menu in
    /// Plasma) with its bottom-left corner at `scenePosition` in `item`'s window. Entries:
    ///   { kind: "action", id, text, icon?, checkable?, checked?, enabled?, bold? }
    ///   { kind: "header", text }   a section title
    ///   { kind: "separator" }
    /// Picking an action emits menuTriggered(id).
    Q_INVOKABLE void showMenu(QQuickItem *item, const QPointF &scenePosition, const QVariantList &entries);

    /// Desktop-file actions ("jump list"), e.g. "New Private Window".
    /// Entries: { kind: "action", text, icon, launcherUrl, actionName } or { kind: "separator" }.
    Q_INVOKABLE QVariantList jumpListActions(const QUrl &launcherUrl) const;
    Q_INVOKABLE void runJumpListAction(const QUrl &launcherUrl, const QString &actionName) const;

    /// Up to five recently used files/places for the app, newest first, with a heading
    /// and a "Forget Recent …" entry. Entries: { kind: "header" | "recent" | "forget" | "separator", ... }.
    Q_INVOKABLE QVariantList recentDocuments(const QUrl &launcherUrl) const;
    Q_INVOKABLE void openRecentDocument(const QUrl &launcherUrl, const QUrl &url, const QString &mimeType) const;
    Q_INVOKABLE void forgetRecentDocuments(const QUrl &launcherUrl) const;

    /// For something dropped on the dock: the launcher URL to pin if it is an app shortcut (a
    /// .desktop file of type Application, or an applications: URL), else an empty URL.
    /// Shortcuts to installed apps become applications: URLs, so the pin survives deleting the
    /// shortcut; custom shortcuts are pinned as the file itself.
    Q_INVOKABLE QUrl launcherUrlForDrop(const QUrl &url) const;

    /// Opens a file, folder or KIO URL (trash:/) with its default app.
    Q_INVOKABLE void openUrl(const QUrl &url) const;

    /// Opens the app's menu entry in the menu editor (kmenuedit), if installed.
    Q_INVOKABLE bool canEditApplication(const QUrl &launcherUrl) const;
    Q_INVOKABLE void editApplication(const QUrl &launcherUrl) const;

    /// Layer-shell setup that QML can't express (QMargins has no QML type). Call before showing.
    Q_INVOKABLE void setLayerMargins(QWindow *window, int left, int top, int right, int bottom) const;

    /// Restricts where the window accepts input; an empty rect means the whole window.
    /// Used so clicks in the empty space above the dock reach the windows behind it.
    Q_INVOKABLE void setInputRect(QWindow *window, const QRectF &rect) const;

Q_SIGNALS:
    void menuTriggered(const QString &id);
    void menuOpenChanged();
    void iconSizeChanged();

private:
    void setMenuOpen(bool open);
    void readSettings();

    QPointer<QMenu> m_menu;
    bool m_menuOpen = false;
    int m_iconSize = 64;
    KConfigWatcher::Ptr m_watcher;
};
