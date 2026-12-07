// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QAbstractListModel>
#include <QColor>
#include <QDBusMessage>
#include <QIcon>
#include <QList>
#include <QQuickPaintedItem>
#include <QSortFilterProxyModel>
#include <QtQmlIntegration>

#include <KConfigWatcher>

class QDBusServiceWatcher;

// Other apps' tray icons (StatusNotifierItem, the freedesktop/KDE system tray protocol). We are
// a StatusNotifierHost: kded's StatusNotifierWatcher keeps the list of items, and each item is
// read over D-Bus. Rows are in arrival order; TrayItems below filters and sorts them for the bar.
class StatusNotifierItems : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Roles {
        KeyRole = Qt::UserRole + 1,
        IdRole, // the item's Id, made stable across restarts (see trayId()), unlike the bus address in KeyRole
        LoadedRole, // properties have been read at least once
        TitleRole,
        SubtitleRole,
        IconRole,
        StatusRole,
        ServiceRole,
        MenuPathRole,
        ItemIsMenuRole,
    };

    explicit StatusNotifierItems(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // The item's own actions; x and y are where on screen (for apps that place a window there).
    void activate(int row, int x, int y);
    void secondaryActivate(int row, int x, int y);
    // delta in wheel steps of 120; vertical unless horizontal is set.
    void scroll(int row, int delta, bool horizontal);

private Q_SLOTS:
    void itemRegistered(const QString &address);
    void itemUnregistered(const QString &address);
    void itemChanged(const QDBusMessage &message);
    void itemStatusChanged(const QString &status, const QDBusMessage &message);

private:
    struct Item {
        QString key; // the watcher's "service/path"
        QString id;
        bool loaded = false;
        QString service;
        QString path;
        QString owner; // unique bus name, which signals come from
        uint pid = 0;
        QString pidPrefix; // for an Id made of a prefix and the pid: the prefix (see trayId())
        QString title;
        QString subtitle;
        QString status;
        QIcon icon;
        QString menuPath;
        bool itemIsMenu = false;
    };

    void registerHost();
    void readItems();
    void readProperties(const QString &key);
    int indexOf(const QString &key) const;
    int indexOfSender(const QDBusMessage &message) const;
    void call(int row, const QString &method, const QVariantList &args);
    void remember(const Item &item, const QString &iconName, const QString &iconThemePath);
    void forgetEarlierRuns(const Item &item);

    QList<Item> m_items;
    QString m_hostName;
    QDBusServiceWatcher *m_watcherWatcher = nullptr;
};

// The tray icons as the bar shows them, following [Tray] in liquidshellrc (written by Liquid
// Settings, followed live): Hidden apps and idle (Passive) ones are left out, and the rest
// come in the user's Order, unknown apps after it in arrival order. Apps are named by Id.
class TrayItems : public QSortFilterProxyModel
{
    Q_OBJECT
    QML_ELEMENT
    // Draw the icons as white symbols; off = the apps' own colours.
    Q_PROPERTY(bool monochrome READ monochrome NOTIFY settingsChanged)
    Q_PROPERTY(bool showPassive READ showPassive NOTIFY settingsChanged)
    // "menu": left-click opens the app's menu, middle-click activates it. "activate": the other way round.
    Q_PROPERTY(QString leftClick READ leftClick NOTIFY settingsChanged)

public:
    explicit TrayItems(QObject *parent = nullptr);

    bool monochrome() const
    {
        return m_monochrome;
    }
    bool showPassive() const
    {
        return m_showPassive;
    }
    QString leftClick() const
    {
        return m_leftClick;
    }

    Q_INVOKABLE void activate(int row, int x, int y);
    Q_INVOKABLE void secondaryActivate(int row, int x, int y);
    Q_INVOKABLE void scroll(int row, int delta, bool horizontal);

Q_SIGNALS:
    void settingsChanged();

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;
    bool lessThan(const QModelIndex &left, const QModelIndex &right) const override;

private:
    void readSettings();
    int sourceRow(int row) const;

    StatusNotifierItems *m_items;
    KConfigWatcher::Ptr m_watcher;
    bool m_monochrome = true;
    bool m_showPassive = false;
    QString m_leftClick = QStringLiteral("menu");
    QStringList m_hidden;
    QStringList m_order;
};

// An icon drawn as a solid silhouette in one colour (white in the bar), whatever its own colours.
// `source` is a QIcon or a theme icon name. With `monochrome` off it is drawn as it is.
class TrayIcon : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariant source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged)
    Q_PROPERTY(bool monochrome READ monochrome WRITE setMonochrome NOTIFY monochromeChanged)

public:
    explicit TrayIcon(QQuickItem *parent = nullptr);

    QVariant source() const
    {
        return m_source;
    }
    void setSource(const QVariant &source);
    QColor color() const
    {
        return m_color;
    }
    void setColor(const QColor &color);
    bool monochrome() const
    {
        return m_monochrome;
    }
    void setMonochrome(bool monochrome);

    void paint(QPainter *painter) override;

Q_SIGNALS:
    void sourceChanged();
    void colorChanged();
    void monochromeChanged();

private:
    QVariant m_source;
    QIcon m_icon;
    QColor m_color = Qt::white;
    bool m_monochrome = true;
};
