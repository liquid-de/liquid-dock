// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QColor>
#include <KConfigWatcher>
#include <QObject>
#include <QtQmlIntegration>

// The colours the bar and its popups use (dark style only), and whether the liquidglass KWin
// effect is there to draw the popups' glass.
class Appearance : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Text and symbols: main, secondary, faint.
    Q_PROPERTY(QColor foreground READ foreground NOTIFY changed)
    Q_PROPERTY(QColor secondary READ secondary NOTIFY changed)
    Q_PROPERTY(QColor tertiary READ tertiary NOTIFY changed)
    // The system accent colour (kdeglobals: the accent, else the scheme's selection colour), for
    // sliders and toggles that are on.
    Q_PROPERTY(QColor accent READ accent NOTIFY changed)
    // Hover and pressed highlights, separators, the fill of tiles and inactive controls.
    Q_PROPERTY(QColor hover READ hover NOTIFY changed)
    Q_PROPERTY(QColor separator READ separator NOTIFY changed)
    Q_PROPERTY(QColor tile READ tile NOTIFY changed)
    Q_PROPERTY(QColor control READ control NOTIFY changed)
    // A plain fill for when there's no glass. With glass, Popup tells the effect its text is
    // light (text=light in its title), and the effect keeps the glass dark enough behind it.
    Q_PROPERTY(QColor fallbackFill READ fallbackFill NOTIFY changed)
    Q_PROPERTY(bool glassAvailable READ glassAvailable NOTIFY glassAvailableChanged)

public:
    explicit Appearance(QObject *parent = nullptr);

    QColor foreground() const;
    QColor secondary() const;
    QColor tertiary() const;
    QColor accent() const;
    QColor hover() const;
    QColor separator() const;
    QColor tile() const;
    QColor control() const;
    QColor fallbackFill() const;
    bool glassAvailable() const
    {
        return m_glassAvailable;
    }

    // Asks KWin again whether the glass effect is loaded (e.g. when a popup opens).
    Q_INVOKABLE void checkGlass();


Q_SIGNALS:
    void changed(); // when the system accent colour changes
    void glassAvailableChanged();

private:
    void readAccent();

    bool m_glassAvailable = false;
    QColor m_accent;
    KConfigWatcher::Ptr m_watcher;
};
