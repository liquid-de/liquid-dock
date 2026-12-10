// SPDX-License-Identifier: GPL-2.0-or-later
//
// Liquid Glass: renders a refractive glass material behind matching windows.
// Structure follows KWin 6.8's built-in blur effect (src/plugins/blur/blur.cpp):
// the backdrop behind the window is copied out of the render target, then a
// shader draws it back with lens-like distortion before the window is painted.

#include "liquidglasseffect.h"

#include "core/output.h"
#include "core/rendertarget.h"
#include "core/renderviewport.h"
#include "effect/effecthandler.h"
#include "effect/effectwindow.h"
#include "opengl/eglcontext.h"
#include "scene/backgroundeffectitem.h"
#include "scene/windowitem.h"
#include "window.h"
#include "workspace.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QLoggingCategory>
#include <QMatrix4x4>
#include <QPointer>
#include <QTimer>

#include <algorithm>
#include <array>
#include <cmath>

Q_LOGGING_CATEGORY(LIQUIDGLASS, "kwin_effect_liquidglass", QtInfoMsg)

static void ensureResources()
{
    Q_INIT_RESOURCE(liquidglass);
}

namespace KWin
{

namespace
{
const QString ShapesPath = QStringLiteral("/LiquidGlass");
}

// Remembers which process each D-Bus client is (looked up once per connection, not per call:
// clients send shapes every frame) and drops its shapes when it disconnects.
class ShapeClientTracker : public QObject
{
public:
    explicit ShapeClientTracker(LiquidGlassEffect *effect)
        : m_watcher(QString(), QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForUnregistration)
    {
        connect(&m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this, effect](const QString &name) {
            m_pids.remove(name);
            m_watcher.removeWatchedService(name);
            effect->forgetShapeClient(name);
        });
    }

    pid_t pidOf(const QDBusConnection &connection, const QString &name)
    {
        if (const auto it = m_pids.constFind(name); it != m_pids.constEnd()) {
            return *it;
        }
        const QDBusReply<uint> reply = connection.interface()->servicePid(name);
        if (!reply.isValid()) {
            return 0;
        }
        m_pids.insert(name, pid_t(reply.value()));
        m_watcher.addWatchedService(name);
        return pid_t(reply.value());
    }

private:
    QDBusServiceWatcher m_watcher;
    QHash<QString, pid_t> m_pids;
};

LiquidGlassShapesAdaptor::LiquidGlassShapesAdaptor(LiquidGlassEffect *effect)
    : m_effect(effect)
    , m_tracker(new ShapeClientTracker(effect))
{
    m_tracker->setParent(this);
}

int LiquidGlassShapesAdaptor::Version() const
{
    return 1;
}

void LiquidGlassShapesAdaptor::SetShapes(const QString &windowClass, const QString &style, const QList<double> &shapes, double smoothness, double opacity)
{
    const QString sender = message().service();
    const pid_t pid = m_tracker->pidOf(connection(), sender);
    if (pid <= 0) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Could not tell which process is calling"));
        return;
    }
    m_effect->setShapes(sender, pid, windowClass, style, shapes, smoothness, opacity);
}

LiquidGlassEffect::LiquidGlassEffect()
{
    ensureResources();

    m_shader = ShaderManager::instance()->generateShaderFromFile(ShaderTrait::MapTexture,
                                                                 QStringLiteral(":/effects/liquidglass/shaders/glass.vert"),
                                                                 QStringLiteral(":/effects/liquidglass/shaders/glass.frag"));
    if (!m_shader) {
        qCWarning(LIQUIDGLASS) << "Failed to compile the liquid glass shader";
        m_shader.reset();
        return;
    }
    m_loc.mvp = m_shader->uniformLocation("modelViewProjectionMatrix");
    m_loc.box = m_shader->uniformLocation("box");
    m_loc.texSize = m_shader->uniformLocation("texSize");
    m_loc.radius = m_shader->uniformLocation("radius");
    m_loc.squircle = m_shader->uniformLocation("squircle");
    m_loc.bezel = m_shader->uniformLocation("bezel");
    m_loc.refraction = m_shader->uniformLocation("refraction");
    m_loc.aberration = m_shader->uniformLocation("aberration");
    m_loc.blurRadius = m_shader->uniformLocation("blurRadius");
    m_loc.saturation = m_shader->uniformLocation("saturation");
    m_loc.tint = m_shader->uniformLocation("tint");
    m_loc.highlight = m_shader->uniformLocation("highlight");
    m_loc.sideLight = m_shader->uniformLocation("sideLight");
    m_loc.opacity = m_shader->uniformLocation("opacity");
    m_loc.shapes = m_shader->uniformLocation("shapes");
    m_loc.shapeRadius = m_shader->uniformLocation("shapeRadius");
    m_loc.shapeCount = m_shader->uniformLocation("shapeCount");
    m_loc.smoothness = m_shader->uniformLocation("smoothness");
    m_loc.textTone = m_shader->uniformLocation("textTone");
    m_loc.toneLimit = m_shader->uniformLocation("toneLimit");
    m_loc.toneTex = m_shader->uniformLocation("toneTex");
    m_loc.toneSpacing = m_shader->uniformLocation("toneSpacing");

    m_dbus = std::make_unique<LiquidGlassShapesAdaptor>(this);
    if (!QDBusConnection::sessionBus().registerObject(ShapesPath, m_dbus.get(), QDBusConnection::ExportScriptableSlots)) {
        qCWarning(LIQUIDGLASS) << "Could not register" << ShapesPath << "on D-Bus";
    }

    reconfigure(ReconfigureAll);

    connect(effects, &EffectsHandler::windowAdded, this, &LiquidGlassEffect::slotWindowAdded);
    // Only windows that open from now on, not the ones already there when the effect loads.
    connect(effects, &EffectsHandler::windowAdded, this, [this](EffectWindow *w) {
        if (Window *window = w->window()) {
            // After KWin has finished mapping it (placement, initial maximize).
            QTimer::singleShot(0, this, [this, guard = QPointer<Window>(window)]() {
                if (guard) {
                    fillOnOpen(guard);
                }
            });
        }
    });
    connect(effects, &EffectsHandler::windowDeleted, this, &LiquidGlassEffect::slotWindowDeleted);
    connect(effects, &EffectsHandler::viewRemoved, this, &LiquidGlassEffect::slotViewRemoved);
    connect(effects, &EffectsHandler::windowClosed, this, &LiquidGlassEffect::slotWindowClosed);
    connect(effects, &EffectsHandler::desktopChanged, this, &LiquidGlassEffect::scheduleDodgeCheck);
    connect(effects, &EffectsHandler::stackingOrderChanged, this, &LiquidGlassEffect::scheduleDodgeCheck);
    connect(effects, &EffectsHandler::mouseChanged, this, &LiquidGlassEffect::slotMouseChanged);
    m_revealEndTimer.setSingleShot(true);
    connect(&m_revealEndTimer, &QTimer::timeout, this, &LiquidGlassEffect::endRevealIfPointerLeft);

    const auto windows = effects->stackingOrder();
    for (EffectWindow *w : windows) {
        slotWindowAdded(w);
    }
    qCInfo(LIQUIDGLASS) << "Liquid glass effect loaded";
}

LiquidGlassEffect::~LiquidGlassEffect()
{
    if (m_dbus) {
        QDBusConnection::sessionBus().unregisterObject(ShapesPath);
    }
    // Never leave a dock hidden behind when the effect is unloaded.
    for (auto &[w, data] : m_windows) {
        if (data.hiddenByUs && w->window()) {
            w->window()->setHidden(false);
        }
    }
    for (auto &[window, original] : m_cornerOriginal) {
        window->setBorderRadius(original);
    }
    effects->makeOpenGLContextCurrent();
    m_windows.clear();
}

bool LiquidGlassEffect::supported()
{
    return effects->isOpenGLCompositing();
}

void LiquidGlassEffect::reconfigure(ReconfigureFlags)
{
    const KConfigGroup cfg = effects->config()->group(QStringLiteral("Effect-liquidglass"));
    m_matchCaption = cfg.readEntry("MatchCaption", QString());
    m_matchClass = cfg.readEntry("MatchClass", QString());
    m_matchDockClass = cfg.readEntry("MatchDockClass", QStringLiteral("liquid-dock"));
    m_dockStyle.radius = cfg.readEntry("CornerRadius", 30.0);
    m_dockStyle.squircle = std::clamp(cfg.readEntry("Squircle", 2.0), 2.0, 12.0);
    m_dockStyle.bezel = cfg.readEntry("BezelWidth", 16.0);
    m_dockStyle.refraction = cfg.readEntry("Refraction", 16.0);
    m_dockStyle.aberration = cfg.readEntry("Aberration", 0.05);
    m_dockStyle.blurRadius = cfg.readEntry("BlurRadius", 4.0);
    m_dockStyle.saturation = cfg.readEntry("Saturation", 1.1);
    m_dockStyle.tint = cfg.readEntry("Tint", QColor(126, 136, 165, 90));
    m_dockStyle.highlight = cfg.readEntry("Highlight", 1.0);
    m_dockStyle.insetTop = std::max(0.0, cfg.readEntry("ShapeInsetTop", 80.0));
    m_dockStyle.insetBottom = std::max(0.0, cfg.readEntry("ShapeInsetBottom", 0.0));
    m_dockStyle.dock = true;
    // Plain milliseconds, not scaled by Plasma's animation speed: these are part of the look.
    m_popupDuration = std::chrono::milliseconds(std::max(1, cfg.readEntry("PopupAnimationDuration", 200)));
    m_popupSpring = cfg.readEntry("PopupSpring", true);
    m_popupSpringDuration = std::chrono::milliseconds(std::max(1, cfg.readEntry("PopupSpringDuration", 380)));
    m_notificationDuration = std::chrono::milliseconds(std::max(1, cfg.readEntry("NotificationAnimationDuration", 420)));
    m_dodgeWindows = cfg.readEntry("DodgeWindows", true);
    m_dodgeIgnore = cfg.readEntry("DodgeIgnore", QStringList());
    m_hideDuration = std::chrono::milliseconds(std::max(1, cfg.readEntry("HideDuration", 280)));
    m_revealOnEdge = cfg.readEntry("RevealOnEdge", true);
    m_revealEndTimer.setInterval(std::max(0, cfg.readEntry("RevealHideDelay", 400)));
    m_fillOnMaximize = cfg.readEntry("FillOnMaximize", true);
    m_fillGap = std::max(0.0, cfg.readEntry("FillGap", 0.0));
    m_fillDuration = animationTime(cfg, QStringLiteral("FillAnimationDuration"), std::chrono::milliseconds(150));
    m_matchRoundedCorners = cfg.readEntry("MatchRoundedCorners", true);
    const KConfigGroup rounded = effects->config()->group(QStringLiteral("Round-Corners"));
    m_roundedActive = rounded.readEntry("Size", 10.0);
    m_roundedInactive = rounded.readEntry("InactiveCornerRadius", m_roundedActive);
    // KWin rounds the blur with circular arcs. Rounded Corners' squircle (a blend toward a
    // superellipse) fills more of the corner than a circle of the same radius; a circle of
    // about R * (1 - 0.25 * blend) follows it within a pixel, and stays inside it.
    if (rounded.readEntry("UseSquircleShape", true)) {
        const qreal blend = std::clamp(rounded.readEntry("Squircleness", 0.55), 0.0, 1.0);
        m_roundedActive *= 1.0 - 0.25 * blend;
        m_roundedInactive *= 1.0 - 0.25 * blend;
    }
    m_roundedSkipMaximized = rounded.readEntry("DisableRoundMaximize", false);

    const auto windows = effects->stackingOrder();
    for (EffectWindow *w : windows) {
        updateWindow(w);
        if (w->window()) {
            updateCornerRadius(w->window());
        }
    }
    effects->addRepaintFull();
    scheduleDodgeCheck();
}

RectF LiquidGlassEffect::glassRect(EffectWindow *w, const GlassStyle &style)
{
    const qreal top = std::min<qreal>(style.insetTop, w->height() - 1);
    const qreal height = std::max<qreal>(1, w->height() - top - style.insetBottom);
    return RectF(0, top, w->width(), height);
}

// "liquidglass;key=value;..." -> a style. Keys: radius, squircle, bezel, refraction, aberration,
// blur, saturation, highlight, insettop, insetbottom (logical px or plain numbers), tint=r,g,b,a
// (0-255), anim=popup|notification and material=dock, which starts from the dock's glass (its
// bezel, refraction, aberration, blur, saturation, tint and highlight, as configured) so a window
// looks like the dock; keys given after it still override. text=light|dark says what colour the
// window's text is, and the glass then darkens (or lightens) over backdrops that would wash it
// out; contrast=0..1 moves that limit (default 0.25 for light text, the most the glass may
// brighten to, and 0.80 for dark text, the least). Anything after the first space is ignored
// (KWin may add " <2>" to repeated titles). Defaults suit small frosted panels.
// shapes=x,y,w,h,r/x,y,w,h,r/... (window-local logical px, r < 0 = fully round, at most 8) makes
// the glass those boxes instead of the window rect, each with its own edge; the rest of the window
// is clear (a popup of separate glass tiles, with no panel behind them). sidelight=0..1: the side
// edges are a dark hairline (0, the dock's look) or lit like the top and bottom (1, macOS's tiles).
std::optional<LiquidGlassEffect::GlassStyle> LiquidGlassEffect::styleFromCaption(const QString &caption) const
{
    static const QString prefix = QStringLiteral("liquidglass");
    if (!caption.startsWith(prefix)) {
        return std::nullopt;
    }
    const QString spec = caption.section(QLatin1Char(' '), 0, 0);
    if (spec.size() > prefix.size() && spec.at(prefix.size()) != QLatin1Char(';')) {
        return std::nullopt;
    }
    GlassStyle style;
    style.radius = 16;
    style.squircle = 4;
    style.bezel = 10;
    style.refraction = 6;
    style.aberration = 0.04;
    style.blurRadius = 1.0;
    style.saturation = 1.5;
    style.tint = QColor(30, 30, 32, 110);
    style.highlight = 0.35;
    const QStringList parts = spec.mid(prefix.size()).split(QLatin1Char(';'), Qt::SkipEmptyParts);
    if (parts.contains(QLatin1String("material=dock"))) {
        style.bezel = m_dockStyle.bezel;
        style.refraction = m_dockStyle.refraction;
        style.aberration = m_dockStyle.aberration;
        style.blurRadius = m_dockStyle.blurRadius;
        style.saturation = m_dockStyle.saturation;
        style.tint = m_dockStyle.tint;
        style.highlight = m_dockStyle.highlight;
    }
    for (const QString &part : parts) {
        const QString key = part.section(QLatin1Char('='), 0, 0).toLower();
        const QString value = part.section(QLatin1Char('='), 1);
        bool ok = true;
        const qreal number = value.toDouble(&ok);
        if (key == QLatin1String("tint")) {
            const QStringList c = value.split(QLatin1Char(','));
            if (c.size() == 4) {
                style.tint = QColor(c[0].toInt(), c[1].toInt(), c[2].toInt(), c[3].toInt());
            }
        } else if (key == QLatin1String("text")) {
            if (value == QLatin1String("light")) {
                style.textTone = 1;
            } else if (value == QLatin1String("dark")) {
                style.textTone = -1;
            }
        } else if (key == QLatin1String("shapes")) {
            for (const QString &box : value.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
                const QStringList v = box.split(QLatin1Char(','));
                if (v.size() != 5 || style.titleRects.size() >= MaxShapes) {
                    continue;
                }
                const RectF rect(v[0].toDouble(), v[1].toDouble(), v[2].toDouble(), v[3].toDouble());
                if (rect.width() > 0.5 && rect.height() > 0.5) {
                    style.titleRects.append(rect);
                    style.titleRadii.append(v[4].toDouble());
                }
            }
        } else if (key == QLatin1String("anim")) {
            if (value == QLatin1String("popup")) {
                style.animation = GlassStyle::Animation::Popup;
            } else if (value == QLatin1String("notification")) {
                style.animation = GlassStyle::Animation::Notification;
            }
        } else if (!ok) {
            continue;
        } else if (key == QLatin1String("radius")) {
            style.radius = number;
        } else if (key == QLatin1String("squircle")) {
            style.squircle = std::clamp<qreal>(number, 2.0, 12.0);
        } else if (key == QLatin1String("bezel")) {
            style.bezel = number;
        } else if (key == QLatin1String("refraction")) {
            style.refraction = number;
        } else if (key == QLatin1String("aberration")) {
            style.aberration = number;
        } else if (key == QLatin1String("blur")) {
            style.blurRadius = number;
        } else if (key == QLatin1String("saturation")) {
            style.saturation = number;
        } else if (key == QLatin1String("highlight")) {
            style.highlight = number;
        } else if (key == QLatin1String("insettop")) {
            style.insetTop = std::max<qreal>(0, number);
        } else if (key == QLatin1String("insetbottom")) {
            style.insetBottom = std::max<qreal>(0, number);
        } else if (key == QLatin1String("sidelight")) {
            style.sideLight = std::clamp<qreal>(number, 0.0, 1.0);
        } else if (key == QLatin1String("contrast")) {
            style.toneLimit = std::clamp<qreal>(number, 0.0, 1.0);
        }
    }
    if (style.toneLimit <= 0 && style.textTone != 0) {
        style.toneLimit = style.textTone > 0 ? 0.25 : 0.80;
    }
    return style;
}

const LiquidGlassEffect::ShapeClient *LiquidGlassEffect::shapeClientFor(EffectWindow *w) const
{
    if (m_shapeClients.empty()) {
        return nullptr;
    }
    const pid_t pid = w->pid();
    for (const ShapeClient &client : m_shapeClients) {
        if (client.pid == pid && !client.rects.isEmpty()
            && (client.windowClass.isEmpty() || w->windowClass().contains(client.windowClass, Qt::CaseInsensitive))) {
            return &client;
        }
    }
    return nullptr;
}

RectF LiquidGlassEffect::effectRect(EffectWindow *w, const GlassStyle &style) const
{
    if (!style.shaped && style.titleRects.isEmpty()) {
        return glassRect(w, style);
    }
    const ShapeClient *client = style.shaped ? shapeClientFor(w) : nullptr;
    if (style.shaped && !client) {
        return RectF();
    }
    RectF bounds;
    for (const RectF &rect : client ? client->rects : style.titleRects) {
        bounds = bounds.isEmpty() ? rect : bounds.united(rect);
    }
    // A pixel of slack for antialiasing.
    return bounds.adjusted(-1, -1, 1, 1).intersected(RectF(0, 0, w->width(), w->height()));
}

void LiquidGlassEffect::setShapes(const QString &busName, pid_t pid, const QString &windowClass, const QString &style, const QList<double> &shapes, double smoothness, double opacity)
{
    auto it = std::find_if(m_shapeClients.begin(), m_shapeClients.end(), [&](const ShapeClient &c) {
        return c.busName == busName && c.windowClass == windowClass;
    });
    if (shapes.size() < 5) {
        if (it != m_shapeClients.end()) {
            m_shapeClients.erase(it);
        }
    } else {
        if (it == m_shapeClients.end()) {
            m_shapeClients.push_back(ShapeClient{.busName = busName, .pid = pid, .windowClass = windowClass});
            it = std::prev(m_shapeClients.end());
        }
        ShapeClient &client = *it;
        if (client.styleSpec != style || !client.style.shaped) {
            client.styleSpec = style;
            client.style = styleFromCaption(style.startsWith(QLatin1String("liquidglass")) ? style : QStringLiteral("liquidglass"))
                               .value_or(GlassStyle());
            client.style.shaped = true;
            client.style.animation = GlassStyle::Animation::None; // the client animates its shapes itself
            client.style.insetTop = 0;
            client.style.insetBottom = 0;
        }
        client.rects.clear();
        client.radii.clear();
        for (qsizetype i = 0; i + 4 < shapes.size() && client.rects.size() < MaxShapes; i += 5) {
            const RectF rect(shapes[i], shapes[i + 1], shapes[i + 2], shapes[i + 3]);
            if (!std::isfinite(shapes[i]) || !std::isfinite(shapes[i + 1]) || rect.width() <= 0.5 || rect.height() <= 0.5) {
                continue;
            }
            client.rects.append(rect);
            client.radii.append(std::isfinite(shapes[i + 4]) ? shapes[i + 4] : -1.0);
        }
        client.smoothness = std::isfinite(smoothness) ? std::clamp(smoothness, 0.0, 200.0) : 0.0;
        client.opacity = std::isfinite(opacity) ? std::clamp(opacity, 0.0, 1.0) : 1.0;
    }
    const auto windows = effects->stackingOrder();
    for (EffectWindow *w : windows) {
        if (w->pid() == pid) {
            updateWindow(w);
        }
    }
}

void LiquidGlassEffect::forgetShapeClient(const QString &busName)
{
    std::vector<pid_t> pids;
    std::erase_if(m_shapeClients, [&](const ShapeClient &c) {
        if (c.busName == busName) {
            pids.push_back(c.pid);
            return true;
        }
        return false;
    });
    if (pids.empty()) {
        return;
    }
    const auto windows = effects->stackingOrder();
    for (EffectWindow *w : windows) {
        if (std::ranges::find(pids, w->pid()) != pids.end()) {
            updateWindow(w);
        }
    }
}

std::optional<LiquidGlassEffect::GlassStyle> LiquidGlassEffect::styleFor(EffectWindow *w) const
{
    if (w->isDeleted() || w->isDesktop()) {
        return std::nullopt;
    }
    if (const ShapeClient *client = shapeClientFor(w)) {
        return client->style;
    }
    if (auto style = styleFromCaption(w->caption())) {
        return style;
    }
    if (!m_matchCaption.isEmpty() && w->caption() == m_matchCaption) {
        return m_dockStyle;
    }
    if (!m_matchClass.isEmpty() && w->windowClass().contains(m_matchClass, Qt::CaseInsensitive)) {
        return m_dockStyle;
    }
    // Layer-shell docks have no title, so match them by window class, but only Dock-type windows.
    if (!m_matchDockClass.isEmpty() && w->isDock() && w->windowClass().contains(m_matchDockClass, Qt::CaseInsensitive)) {
        return m_dockStyle;
    }
    return std::nullopt;
}

void LiquidGlassEffect::updateWindow(EffectWindow *w)
{
    if (auto it = m_windows.find(w); it != m_windows.end() && it->second.closing) {
        return; // animating out: keep it as it was
    }
    if (const auto style = styleFor(w)) {
        const bool isNew = !m_windows.contains(w);
        WindowData &data = m_windows[w];
        data.style = *style;
        if (!data.item) {
            data.item = std::make_unique<BackgroundEffectItem>(w->windowItem());
            qCInfo(LIQUIDGLASS) << "Applying liquid glass to" << w->caption() << w->windowClass();
        }
        if (isNew && data.style.shaped) {
            // The client animates its own shapes in and out; keep KWin's fade and scale away.
            w->setData(WindowAddedGrabRole, QVariant::fromValue(static_cast<void *>(this)));
            w->setData(WindowClosedGrabRole, QVariant::fromValue(static_cast<void *>(this)));
        }
        if (isNew) {
            data.added = Clock::now();
            if (data.style.animation != GlassStyle::Animation::None) {
                // We animate it in and out ourselves; other effects (fade, scale) stay away.
                w->setData(WindowAddedGrabRole, QVariant::fromValue(static_cast<void *>(this)));
                w->setData(WindowClosedGrabRole, QVariant::fromValue(static_cast<void *>(this)));
                data.appearing = true;
                data.appearStart = data.added;
                effects->addRepaintFull();
            }
        }
        // All refraction samples stay inside the window, so the effect area is the window itself.
        data.item->setEffectBoundingRect(effectRect(w, data.style));
        w->addRepaintFull();
    } else if (auto it = m_windows.find(w); it != m_windows.end()) {
        if (it->second.hiddenByUs && w->window()) {
            w->window()->setHidden(false);
        }
        effects->makeOpenGLContextCurrent();
        m_windows.erase(it);
        w->addRepaintFull();
    }
}

void LiquidGlassEffect::slotWindowAdded(EffectWindow *w)
{
    connect(w, &EffectWindow::windowFrameGeometryChanged, this, [this](EffectWindow *window, const RectF &oldGeometry) {
        windowMoved(window, oldGeometry);
        if (auto it = m_morphs.find(window); it != m_morphs.end() && !it->second.started
            && window->frameGeometry().size() != it->second.from.size()) {
            it->second.started = true;
            it->second.start = std::chrono::steady_clock::now();
            effects->addRepaintFull();
        }
        updateWindow(window);
        scheduleDodgeCheck();
    });
    connect(w, &EffectWindow::minimizedChanged, this, &LiquidGlassEffect::scheduleDodgeCheck);
    connect(w, &EffectWindow::windowHiddenChanged, this, &LiquidGlassEffect::scheduleDodgeCheck);
    connect(w, &EffectWindow::windowDesktopsChanged, this, &LiquidGlassEffect::scheduleDodgeCheck);
    if (Window *window = w->window()) {
        connect(window, &Window::captionChanged, this, [this, w]() {
            updateWindow(w);
        });
        connect(window, &Window::maximizedAboutToChange, this, [this, window](MaximizeMode mode) {
            slotMaximizeAboutToChange(window, mode);
        });
        // Moved or resized by hand: no longer "filled", so maximizing it fills it again.
        connect(window, &Window::interactiveMoveResizeFinished, this, [this, window]() {
            m_filled.erase(window);
        });
        connect(window, &Window::closed, this, [this, window]() {
            if (auto it = m_filled.find(window); it != m_filled.end()) {
                // Closed while filled: the app will likely reopen at the filled size.
                m_lastRestore.insert(appKey(window), it->second);
                m_filled.erase(it);
            }
            m_cornerOriginal.erase(window);
        });
        for (auto signal : {&Window::activeChanged, &Window::maximizedChanged, &Window::fullScreenChanged, &Window::borderRadiusChanged}) {
            connect(window, signal, this, [this, window]() {
                updateCornerRadius(window);
                scheduleDodgeCheck();
            });
        }
        updateCornerRadius(window);
    }
    if (w->isDock()) {
        qCDebug(LIQUIDGLASS) << "dock window added: caption" << w->caption() << "class" << w->windowClass();
    }
    updateWindow(w);
    scheduleDodgeCheck();
}

void LiquidGlassEffect::slotWindowClosed(EffectWindow *w)
{
    if (auto it = m_windows.find(w); it != m_windows.end() && it->second.style.animation != GlassStyle::Animation::None
        && w->data(WindowClosedGrabRole).value<void *>() == this) {
        WindowData &data = it->second;
        data.closing = true;
        data.closeStart = Clock::now();
        data.deletedRef = EffectWindowDeletedRef(w);
        effects->addRepaintFull();
    }
    scheduleDodgeCheck();
}

// A notification moved (the stack changed): glide from where it was instead of jumping.
void LiquidGlassEffect::windowMoved(EffectWindow *w, const RectF &oldGeometry)
{
    auto it = m_windows.find(w);
    if (it == m_windows.end() || it->second.closing || it->second.style.animation != GlassStyle::Animation::Notification) {
        return;
    }
    WindowData &data = it->second;
    const auto now = Clock::now();
    const QPointF delta = oldGeometry.topLeft() - w->frameGeometry().topLeft();
    // Ignore the first placement right after it appears, and resizes.
    if (now - data.added < std::chrono::milliseconds(120) || delta.isNull() || oldGeometry.isEmpty()) {
        return;
    }
    QPointF offset;
    qreal opacity;
    animationState(w, data, now, &offset, &opacity);
    data.appearing = false; // a move during the slide-in continues from where it's drawn
    data.moving = true;
    data.moveFrom = offset + delta;
    data.moveStart = now;
    effects->addRepaintFull();
}

static qreal easeOutCubic(qreal t);

std::chrono::milliseconds LiquidGlassEffect::appearDuration(const WindowData &data) const
{
    if (data.style.animation == GlassStyle::Animation::Notification) {
        return m_notificationDuration;
    }
    return m_popupSpring ? m_popupSpringDuration : m_popupDuration;
}

// An underdamped spring from `from` to 1, t seconds in, settled (to 1%) after `settle` seconds:
// the same feel as Beacon's pill (a slight overshoot, then rest).
static qreal springValue(qreal from, qreal t, qreal settle)
{
    constexpr qreal zeta = 0.62; // damping ratio: ~1% overshoot for a 12% start
    const qreal omega = 4.6 / (zeta * std::max(settle, 0.01));
    const qreal omegaD = omega * std::sqrt(1 - zeta * zeta);
    const qreal decay = std::exp(-zeta * omega * t);
    return 1 - (1 - from) * decay * (std::cos(omegaD * t) + zeta * omega / omegaD * std::sin(omegaD * t));
}

bool LiquidGlassEffect::animating(const WindowData &data, Clock::time_point now) const
{
    const auto duration = data.style.animation == GlassStyle::Animation::Notification ? m_notificationDuration : m_popupDuration;
    return (data.appearing && now - data.appearStart < appearDuration(data))
        || (data.moving && now - data.moveStart < duration)
        || data.closing;
}

void LiquidGlassEffect::animationState(EffectWindow *w, const WindowData &data, Clock::time_point now, QPointF *offset, qreal *opacity, qreal *scale) const
{
    *offset = QPointF();
    *opacity = 1.0;
    if (scale) {
        *scale = 1.0;
    }
    if (data.style.animation == GlassStyle::Animation::None) {
        return;
    }
    const bool notification = data.style.animation == GlassStyle::Animation::Notification;
    const auto duration = notification ? m_notificationDuration : m_popupDuration;
    auto progress = [&](Clock::time_point start, std::chrono::milliseconds length) {
        return std::clamp(std::chrono::duration<qreal>(now - start) / std::chrono::duration<qreal>(length), 0.0, 1.0);
    };
    // Notifications slide in from (and out to) beyond the right edge of the screen.
    const qreal slide = w->width() + 24;
    if (data.closing) {
        const auto length = notification ? duration * 3 / 4 : duration * 3 / 4;
        const qreal t = progress(data.closeStart, length);
        const qreal e = t * t; // ease in
        if (notification) {
            *offset = QPointF(slide * e, 0);
            *opacity = 1.0 - t;
        } else if (m_popupSpring) {
            // Sinks back into the bar a little as it fades.
            if (scale) {
                *scale = 1.0 - 0.05 * e;
            }
            *opacity = 1.0 - t;
        } else {
            *offset = QPointF(0, -4 * e);
            *opacity = 1.0 - t;
        }
        return;
    }
    if (data.appearing) {
        const qreal t = progress(data.appearStart, duration);
        if (notification) {
            // A slight overshoot, like a spring settling.
            const qreal c = 1.2;
            const qreal e = 1 + (c + 1) * std::pow(t - 1, 3) + c * std::pow(t - 1, 2);
            *offset = QPointF(slide * (1 - e), 0);
            *opacity = std::min(1.0, t * 2.5);
        } else if (m_popupSpring) {
            // Grows out of the bar: 88% to full size on a spring, quickly fading in.
            const qreal seconds = std::chrono::duration<qreal>(now - data.appearStart).count();
            const qreal settle = std::chrono::duration<qreal>(m_popupSpringDuration).count();
            if (scale) {
                *scale = data.appearing ? springValue(0.88, seconds, settle) : 1.0;
            }
            *opacity = std::min(1.0, seconds / 0.12);
        } else {
            const qreal e = easeOutCubic(t);
            *offset = QPointF(0, -8 * (1 - e));
            *opacity = std::min(1.0, t * 1.6);
        }
    }
    if (data.moving) {
        const qreal e = easeOutCubic(progress(data.moveStart, duration));
        *offset += data.moveFrom * (1 - e);
    }
}

void LiquidGlassEffect::slotWindowDeleted(EffectWindow *w)
{
    m_morphs.erase(w);
    if (auto it = m_windows.find(w); it != m_windows.end()) {
        effects->makeOpenGLContextCurrent();
        m_windows.erase(it);
    }
    scheduleDodgeCheck();
}

void LiquidGlassEffect::slotViewRemoved(RenderView *view)
{
    effects->makeOpenGLContextCurrent();
    for (auto &[window, data] : m_windows) {
        data.render.erase(view);
    }
}

// ---- Maximize above the dock -----------------------------------------------------------------
//
// Like the green button on macOS: maximizing a window (title bar button, double-click, shortcut)
// makes it fill the screen above the dock instead, so the dock stays in view. The window isn't
// really maximized, so it keeps its rounded corners and shadow, and maximizing it again puts it
// back where it was. That's only with DodgeWindows off (the dock always shows): with it on, the
// dock auto-hides anyway, so a maximize is left as KWin's own and covers the dock, which hides.
//
// Effects can't veto a maximize, so it's undone right after KWin starts it. Both changes happen
// before KWin sends the app its next configure (they're batched), so the app only sees the end
// result.
//
// Since a filled window isn't maximized, the app saves it as a normal window of nearly screen
// size, and on Wayland it can't place itself: it reopens at that size wherever KWin's placement
// puts it (centered, offset from the corner). So a window that opens that big, or opens really
// maximized, is filled right away. Whatever the source, the geometry to go back to is checked
// (restoreGeometryFor): an empty one would shrink the window to its minimum size, and one as
// big as the fill would make maximizing do nothing.

RectF LiquidGlassEffect::fillArea(Window *window) const
{
    LogicalOutput *output = window->output();
    if (!output) {
        return RectF();
    }
    RectF area = workspace()->clientArea(MaximizeArea, window, output);
    bool found = false;
    for (const auto &[dock, data] : m_windows) {
        if (!dock->isDock() || dock->screen() != output) {
            continue;
        }
        if (!data.style.dock) {
            continue;
        }
        const qreal glassTop = dock->frameGeometry().y() + glassRect(dock, data.style).y();
        if (glassTop - m_fillGap < area.y() + area.height()) {
            area.setHeight(glassTop - m_fillGap - area.y());
            found = true;
        }
    }
    return found && area.height() > 100 ? area : RectF();
}

bool LiquidGlassEffect::isSensibleRestore(Window *window, const RectF &rect) const
{
    if (!rect.isValid() || rect.width() < std::max<qreal>(window->minSize().width(), 150)
        || rect.height() < std::max<qreal>(window->minSize().height(), 150)) {
        return false;
    }
    LogicalOutput *output = window->output();
    if (!output) {
        return true;
    }
    RectF big = fillArea(window);
    if (big.isEmpty()) {
        big = workspace()->clientArea(MaximizeArea, window, output);
    }
    // Going back to about the filled/maximized size looks like nothing happened.
    return rect.width() < big.width() * 0.9 || rect.height() < big.height() * 0.9;
}

RectF LiquidGlassEffect::restoreGeometryFor(Window *window, const RectF &candidate) const
{
    if (isSensibleRestore(window, candidate)) {
        return candidate;
    }
    LogicalOutput *output = window->output();
    if (!output) {
        return candidate;
    }
    const RectF area = workspace()->clientArea(MaximizeArea, window, output);
    if (const auto it = m_lastRestore.constFind(appKey(window)); it != m_lastRestore.constEnd()
        && isSensibleRestore(window, *it) && area.contains(it->center())) {
        return *it;
    }
    // Nothing better known: two thirds of the screen, centered.
    QSizeF size = area.size() * 2.0 / 3.0;
    size = size.expandedTo(window->minSize()).boundedTo(window->maxSize()).boundedTo(area.size());
    RectF rect(QPointF(), size);
    rect.moveCenter(area.center());
    return RectF(rect.topLeft().toPoint(), rect.size().toSize());
}

QString LiquidGlassEffect::appKey(Window *window)
{
    return window->desktopFileName().isEmpty() ? window->resourceClass() : window->desktopFileName();
}

void LiquidGlassEffect::slotMaximizeAboutToChange(Window *window, MaximizeMode mode)
{
    if (mode == MaximizeRestore && window->requestedMaximizeMode() == MaximizeFull && !m_adjustingMaximize
        && window->isNormalWindow() && !isSensibleRestore(window, window->geometryRestore())) {
        // Un-maximizing a window with nothing sensible to go back to: one mapped maximized has an
        // empty restore geometry, and KWin then lets the app pick its size, which is usually the
        // same big size. KWin reads the restore geometry after this signal, so this replaces it.
        window->setGeometryRestore(restoreGeometryFor(window, window->geometryRestore()));
        return;
    }
    if (!m_fillOnMaximize || m_adjustingMaximize || mode != MaximizeFull
        || window->requestedMaximizeMode() == MaximizeFull || !window->isNormalWindow()) {
        return;
    }
    // Let KWin finish this maximize first (it also records the geometry to restore).
    QPointer<Window> guard(window);
    QTimer::singleShot(0, this, [this, guard]() {
        if (guard) {
            fillOrRestore(guard);
        }
    });
}

void LiquidGlassEffect::updateCornerRadius(Window *window)
{
    if (window->isDeleted()) {
        return;
    }
    auto it = m_cornerOriginal.find(window);
    const bool rounds = m_matchRoundedCorners && effects->isEffectLoaded(QStringLiteral("kwin4_effect_shapecorners"))
        && (window->isNormalWindow() || window->isDialog() || window->isUtility()) && !window->isFullScreen()
        && !(m_roundedSkipMaximized && window->maximizeMode() == MaximizeFull);
    if (!rounds) {
        if (it != m_cornerOriginal.end()) {
            const BorderRadius original = it->second;
            m_cornerOriginal.erase(it);
            window->setBorderRadius(original);
        }
        return;
    }
    const BorderRadius wanted(window->isActive() ? m_roundedActive : m_roundedInactive);
    if (window->borderRadius() == wanted) {
        return;
    }
    if (it == m_cornerOriginal.end()) {
        m_cornerOriginal.emplace(window, window->borderRadius());
    }
    // Re-entered through borderRadiusChanged; returns above once the radius is ours.
    window->setBorderRadius(wanted);
}

void LiquidGlassEffect::fillOrRestore(Window *window)
{
    if (window->requestedMaximizeMode() != MaximizeFull || window->isDeleted()) {
        return;
    }
    const auto filled = m_filled.find(window);
    if (m_dodgeWindows) {
        // The dock auto-hides: keep the real maximize. From a window filled while it didn't,
        // un-maximizing goes back to before the fill.
        if (filled != m_filled.end()) {
            window->setGeometryRestore(restoreGeometryFor(window, filled->second));
            m_filled.erase(filled);
        }
        return;
    }
    RectF target;
    if (filled != m_filled.end()) {
        target = restoreGeometryFor(window, filled->second); // maximizing a filled window un-fills it
        m_filled.erase(filled);
    } else {
        target = fillArea(window);
        if (target.isEmpty()) {
            return; // no dock on this screen: keep the real maximize
        }
        m_filled[window] = restoreGeometryFor(window, window->geometryRestore());
    }
    qCDebug(LIQUIDGLASS) << "maximize of" << window->caption() << "->" << target << "restore" << window->geometryRestore();
    startMorph(window);
    m_adjustingMaximize = true;
    window->maximize(MaximizeRestore);
    window->moveResize(target);
    m_adjustingMaximize = false;
}

void LiquidGlassEffect::fillOnOpen(Window *window)
{
    if (!m_fillOnMaximize || m_dodgeWindows || window->isDeleted() || !window->isNormalWindow() || window->isTransient()
        || !window->isResizable() || window->isFullScreen() || m_filled.contains(window)) {
        return;
    }
    const RectF target = fillArea(window);
    if (target.isEmpty()) {
        return;
    }
    const bool maximized = window->requestedMaximizeMode() == MaximizeFull;
    const RectF frame = window->moveResizeGeometry();
    if (!maximized && (frame.width() < target.width() * 0.9 || frame.height() < target.height() * 0.9)) {
        return; // an ordinary window
    }
    const RectF restore = restoreGeometryFor(window, maximized ? window->geometryRestore() : frame);
    qCInfo(LIQUIDGLASS) << "opened" << (maximized ? "maximized:" : "at about the fill size:") << window->caption()
                         << frame << "-> fill" << target << "restore" << restore;
    m_adjustingMaximize = true;
    if (maximized) {
        window->maximize(MaximizeRestore);
    }
    window->moveResize(target);
    m_adjustingMaximize = false;
    m_filled[window] = restore;

    // The app may still ack the configure KWin sent before the fill, which carries the placed
    // position, and KWin then moves the window back there (Firefox does). Put it back on the fill
    // if that happens while it's just opened.
    auto conn = std::make_shared<QMetaObject::Connection>();
    auto retries = std::make_shared<int>(10);
    *conn = connect(window, &Window::frameGeometryChanged, this, [this, window, target, conn, retries]() {
        if (window->isDeleted() || window->isInteractiveMove() || window->isInteractiveResize() || !m_filled.contains(window) || *retries <= 0) {
            disconnect(*conn);
            return;
        }
        const RectF frame = window->frameGeometry();
        if (frame == target || window->moveResizeGeometry() == target) {
            return;
        }
        --*retries;
        qCInfo(LIQUIDGLASS) << "opened window" << window->caption() << "moved back to" << frame << ", filling again";
        window->moveResize(target);
    });
    QTimer::singleShot(3000, this, [conn]() {
        disconnect(*conn);
    });
}

void LiquidGlassEffect::startMorph(Window *window)
{
    EffectWindow *w = window->effectWindow();
    if (!w || !w->isVisible() || m_fillDuration.count() <= 0) {
        return;
    }
    if (m_morphs.contains(w)) {
        endMorph(w); // filled again mid-animation: start over from where it is now
    }
    // Snapshot the current contents now; the animation starts once the app has resized.
    redirect(w);
    Morph morph;
    morph.from = window->frameGeometry();
    m_morphs[w] = morph;
    // The app may never resize (it can refuse, or already have that size): don't wait forever.
    QTimer::singleShot(1000, this, [this, guard = QPointer<EffectWindow>(w)]() {
        if (guard) {
            if (auto it = m_morphs.find(guard); it != m_morphs.end() && !it->second.started) {
                endMorph(guard);
            }
        }
    });
}

void LiquidGlassEffect::endMorph(EffectWindow *w)
{
    if (m_morphs.erase(w)) {
        unredirect(w);
        w->addRepaintFull();
    }
}

static qreal easeOutCubic(qreal t)
{
    return 1 - std::pow(1 - t, 3);
}

// ---- Dodge windows -------------------------------------------------------------------------
//
// When any ordinary window overlaps a glass window (the dock), the dock slides down and fades
// out. Once fully out it is really hidden (Window::setHidden) so clicks reach the window above.
// When nothing overlaps any more it is unhidden and animates back in.

static qreal easeInOutCubic(qreal t)
{
    return t < 0.5 ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3) / 2;
}

void LiquidGlassEffect::scheduleDodgeCheck()
{
    // Coalesce bursts of signals (a drag emits one per step) and stay out of the paint path.
    if (m_dodgeCheckPending) {
        return;
    }
    m_dodgeCheckPending = true;
    QTimer::singleShot(0, this, [this]() {
        m_dodgeCheckPending = false;
        updateDodge();
    });
}

bool LiquidGlassEffect::overlapsDock(EffectWindow *dock, bool coveringOnly) const
{
    const RectF dockRect = glassRect(dock, m_windows.at(dock).style).translated(dock->frameGeometry().topLeft());
    const auto windows = effects->stackingOrder();
    for (EffectWindow *w : windows) {
        if (w == dock || m_windows.contains(w) || w->isDeleted() || w->isMinimized() || !w->isOnCurrentDesktop()) {
            continue;
        }
        if (!(w->isNormalWindow() || w->isDialog() || w->isUtility())) {
            continue;
        }
        if (w->window() && w->window()->isHidden()) {
            continue;
        }
        if (m_dodgeIgnore.contains(w->caption())) {
            continue;
        }
        if (coveringOnly && !(w->isFullScreen() || (w->window() && w->window()->maximizeMode() == MaximizeFull))) {
            continue;
        }
        if (w->frameGeometry().intersects(dockRect)) {
            qCDebug(LIQUIDGLASS) << "dock" << dockRect << "overlapped by" << w->caption() << w->frameGeometry();
            return true;
        }
    }
    return false;
}

void LiquidGlassEffect::updateDodge()
{
    for (auto &[dock, data] : m_windows) {
        if (!data.style.dock || data.closing) {
            continue;
        }
        // With DodgeWindows off the dock still gets out of the way of a fullscreen or
        // maximized window, like a macOS dock does.
        const bool want = !data.revealed && overlapsDock(dock, !m_dodgeWindows);
        if (want == data.wantHidden) {
            continue;
        }
        data.wantHidden = want;
        qCDebug(LIQUIDGLASS) << (want ? "hiding" : "showing") << dock->caption() << dock->frameGeometry();
        data.lastTick = std::chrono::steady_clock::now();
        if (!want && data.hiddenByUs) {
            // Bring it back (still drawn fully faded/slid out) and let the animation run.
            setDockHidden(dock, data, false);
        }
        dock->addRepaintFull();
        effects->addRepaintFull();
    }
}

// Reveal on edge: like an auto-hiding macOS dock, pushing the pointer against the bottom of the
// screen brings back a dock that a window has hidden. It stays while the pointer is on it (or on
// its menu) and hides again a moment after the pointer leaves.
bool LiquidGlassEffect::atRevealEdge(EffectWindow *dock, const QPointF &pos) const
{
    const LogicalOutput *output = dock->screen();
    if (!output) {
        return false;
    }
    const Rect area = output->geometry();
    return pos.x() >= area.x() && pos.x() < area.x() + area.width() && pos.y() >= area.y() + area.height() - 2;
}

bool LiquidGlassEffect::keepsRevealed(EffectWindow *dock, const QPointF &pos) const
{
    if (dock->frameGeometry().contains(pos) || atRevealEdge(dock, pos)) {
        return true;
    }
    // The dock's own popups. Its right-click menu keeps it up while open; its tooltips only while
    // the pointer is on them (they linger briefly after the pointer leaves an icon). KWin can't
    // tell a menu from a tooltip on Wayland, so a menu is a popup taller than one line of text.
    const auto windows = effects->stackingOrder();
    for (EffectWindow *w : windows) {
        if (w->isDeleted() || !(w->isPopupMenu() || w->isPopupWindow()) || w->transientFor() != dock) {
            continue;
        }
        const RectF frame = w->frameGeometry();
        if (frame.height() >= 48 || frame.adjusted(-24, -24, 24, 24).contains(pos)) {
            return true;
        }
    }
    return false;
}

void LiquidGlassEffect::slotMouseChanged(const QPointF &pos)
{
    if (!m_revealOnEdge) {
        return;
    }
    for (auto &[dock, data] : m_windows) {
        if (!data.style.dock) {
            continue;
        }
        if (!data.revealed) {
            if (data.wantHidden && atRevealEdge(dock, pos)) {
                qCDebug(LIQUIDGLASS) << "revealing" << dock->caption() << "at" << pos;
                data.revealed = true;
                m_revealEndTimer.stop();
                scheduleDodgeCheck();
            }
        } else if (keepsRevealed(dock, pos)) {
            m_revealEndTimer.stop();
        } else if (!m_revealEndTimer.isActive()) {
            m_revealEndTimer.start();
        }
    }
}

void LiquidGlassEffect::endRevealIfPointerLeft()
{
    const QPointF pos = effects->cursorPos();
    bool changed = false;
    bool stillRevealed = false;
    for (auto &[dock, data] : m_windows) {
        if (!data.revealed) {
            continue;
        }
        if (keepsRevealed(dock, pos)) {
            stillRevealed = true;
        } else {
            data.revealed = false;
            changed = true;
        }
    }
    if (changed) {
        scheduleDodgeCheck();
    }
    // Kept only by a popup (menu, fading tooltip) while the pointer is elsewhere: check again
    // later rather than wait for the pointer to move.
    if (stillRevealed && !m_revealEndTimer.isActive()) {
        m_revealEndTimer.start();
    }
}

void LiquidGlassEffect::setDockHidden(EffectWindow *dock, WindowData &data, bool hidden)
{
    if (Window *window = dock->window()) {
        window->setHidden(hidden);
        data.hiddenByUs = hidden;
    }
}

bool LiquidGlassEffect::isAnimating(const WindowData &data) const
{
    return data.wantHidden ? data.hideProgress < 1.0 : data.hideProgress > 0.0;
}

void LiquidGlassEffect::prePaintScreen(ScreenPrePaintData &data)
{
    m_currentView = data.view;

    const auto now = std::chrono::steady_clock::now();
    for (auto &[w, info] : m_windows) {
        if (!isAnimating(info)) {
            continue;
        }
        const qreal step = std::chrono::duration<qreal>(now - info.lastTick) / std::chrono::duration<qreal>(m_hideDuration);
        info.lastTick = now;
        info.hideProgress = std::clamp(info.hideProgress + (info.wantHidden ? step : -step), 0.0, 1.0);
        if (info.wantHidden && info.hideProgress >= 1.0 && !info.hiddenByUs) {
            // Fully out: hide for real, but not from inside the paint pass.
            QTimer::singleShot(0, this, [this, win = QPointer<EffectWindow>(w)]() {
                if (!win) {
                    return;
                }
                if (auto it = m_windows.find(win); it != m_windows.end() && it->second.wantHidden && it->second.hideProgress >= 1.0) {
                    setDockHidden(win, it->second, true);
                }
            });
        }
    }

    effects->prePaintScreen(data);
}

void LiquidGlassEffect::postPaintScreen()
{
    const auto now = std::chrono::steady_clock::now();
    std::vector<EffectWindow *> finished;
    for (const auto &[w, morph] : m_morphs) {
        if (morph.started && now - morph.start >= m_fillDuration) {
            finished.push_back(w);
        }
    }
    for (EffectWindow *w : finished) {
        endMorph(w);
    }
    if (!m_morphs.empty()) {
        effects->addRepaintFull();
    }
    bool repaint = false;
    std::vector<EffectWindow *> closed;
    for (auto &[w, info] : m_windows) {
        if (isAnimating(info) || animating(info, now)) {
            repaint = true;
        }
        const auto duration = info.style.animation == GlassStyle::Animation::Notification ? m_notificationDuration : m_popupDuration;
        if (info.appearing && now - info.appearStart >= appearDuration(info)) {
            info.appearing = false;
        }
        if (info.moving && now - info.moveStart >= duration) {
            info.moving = false;
        }
        if (info.closing && now - info.closeStart >= duration * 3 / 4) {
            closed.push_back(w);
        }
    }
    if (!closed.empty()) {
        effects->makeOpenGLContextCurrent();
        for (EffectWindow *w : closed) {
            m_windows.erase(w); // drops the reference: KWin deletes the window
        }
        repaint = true;
    }
    if (repaint) {
        effects->addRepaintFull();
    }
    effects->postPaintScreen();
}

void LiquidGlassEffect::prePaintWindow(RenderView *view, EffectWindow *w, WindowPrePaintData &data)
{
    if (auto it = m_windows.find(w); it != m_windows.end()
        && (it->second.hideProgress > 0.0 || animating(it->second, Clock::now()))) {
        data.setTransformed();
        data.setTranslucent();
    }
    if (m_morphs.contains(w)) {
        data.setTransformed();
    }
    effects->prePaintWindow(view, w, data);
}

bool LiquidGlassEffect::paintWindow(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w, int mask, const Region &deviceRegion, WindowPaintData &data)
{
    if (auto it = m_windows.find(w); it != m_windows.end() && it->second.hideProgress > 0.0) {
        const qreal e = easeInOutCubic(it->second.hideProgress);
        // Slide to just past the bottom of the screen the dock is on.
        qreal distance = w->height() * 1.5;
        if (LogicalOutput *output = w->screen()) {
            distance = std::max<qreal>(distance * 0.5, output->geometry().bottom() - w->frameGeometry().top() + 8);
        }
        data.translate(0, e * distance);
        data.multiplyOpacity(1.0 - e);
    }
    if (auto it = m_windows.find(w); it != m_windows.end() && it->second.style.animation != GlassStyle::Animation::None) {
        QPointF offset;
        qreal opacity;
        qreal scale;
        animationState(w, it->second, Clock::now(), &offset, &opacity, &scale);
        if (!qFuzzyCompare(scale, 1.0)) {
            // KWin scales about the window's top-left; keep the glass's top centre in place, so the
            // popup grows down out of the bar it opens from.
            const RectF glass = glassRect(w, it->second.style);
            data.setXScale(data.xScale() * scale);
            data.setYScale(data.yScale() * scale);
            data.translate((glass.x() + glass.width() / 2) * (1 - scale), glass.y() * (1 - scale));
        }
        data.translate(offset.x(), offset.y());
        data.multiplyOpacity(opacity);
    }
    if (auto it = m_morphs.find(w); it != m_morphs.end()) {
        // Drawn at the old geometry until the app has resized, then eased to the new one.
        const Morph &morph = it->second;
        qreal t = 0;
        if (morph.started) {
            t = std::clamp(std::chrono::duration<qreal>(std::chrono::steady_clock::now() - morph.start) / std::chrono::duration<qreal>(m_fillDuration), 0.0, 1.0);
        }
        const qreal e = easeOutCubic(t);
        const RectF to = w->frameGeometry();
        if (to.width() > 0 && to.height() > 0) {
            const qreal x = morph.from.x() + (to.x() - morph.from.x()) * e;
            const qreal y = morph.from.y() + (to.y() - morph.from.y()) * e;
            const qreal width = morph.from.width() + (to.width() - morph.from.width()) * e;
            const qreal height = morph.from.height() + (to.height() - morph.from.height()) * e;
            data.setXScale(data.xScale() * width / to.width());
            data.setYScale(data.yScale() * height / to.height());
            data.translate(x - to.x(), y - to.y());
        }
        data.setCrossFadeProgress(e);
    }
    return effects->paintWindow(renderTarget, viewport, w, mask, deviceRegion, data);
}

bool LiquidGlassEffect::isActive() const
{
    return (m_shader && !m_windows.empty() && !effects->isScreenLocked()) || !m_morphs.empty();
}

bool LiquidGlassEffect::drawWindow(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w, int mask, const Region &deviceRegion, WindowPaintData &data)
{
    if (auto it = m_windows.find(w); it != m_windows.end()) {
        paintGlass(renderTarget, viewport, w, it->second, mask, deviceRegion, data);
        return effects->drawWindow(renderTarget, viewport, w, mask, deviceRegion, data);
    }
    // Other windows: draws the window, plus its old contents fading out while it morphs.
    return CrossFadeEffect::drawWindow(renderTarget, viewport, w, mask, deviceRegion, data);
}

void LiquidGlassEffect::paintGlass(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w, WindowData &info, int mask, const Region &deviceRegion, const WindowPaintData &data)
{
    Q_UNUSED(mask)
    if (data.opacity() * w->opacity() <= 0.0) {
        return;
    }

    // The window may be drawn scaled (our popup spring, or another effect), about its top-left
    // corner: the glass scales with it. Lengths that shape the material (radius, bezel…) follow
    // the smaller of the two scales.
    const qreal xs = data.xScale();
    const qreal ys = data.yScale();
    if (xs <= 0.01 || ys <= 0.01) {
        return;
    }
    const qreal gs = std::min(xs, ys);

    const qreal scale = viewport.scale();
    const Rect backgroundRect = RectF(w->pos().x() + data.xTranslation(), w->pos().y() + data.yTranslation(), w->width() * xs, w->height() * ys).rounded();
    const Rect deviceBackgroundRect = viewport.mapToDeviceCoordinates(backgroundRect).rounded();
    const Rect scaledBackgroundRect = backgroundRect.scaled(scale).rounded();
    if (backgroundRect.isEmpty()) {
        return;
    }

    const ShapeClient *client = info.style.shaped ? shapeClientFor(w) : nullptr;
    if (info.style.shaped && (!client || client->opacity <= 0.0)) {
        return;
    }

    // Parts of the glass that actually need painting this frame, in device pixels relative to the window.
    QList<RectF> effectiveShape;
    RectF localDeviceRect(0, 0, scaledBackgroundRect.width(), scaledBackgroundRect.height());
    // Shapes, from a client (SetShapes) or from the title (shapes=).
    const QList<RectF> &shapeRects = client ? client->rects : info.style.titleRects;
    const QList<qreal> &shapeRadii = client ? client->radii : info.style.titleRadii;
    if (!shapeRects.isEmpty()) {
        // Only the area the shapes cover (the rest of a shaped window is clear).
        const RectF bounds = effectRect(w, info.style);
        localDeviceRect = localDeviceRect.intersected(RectF(bounds.x() * xs * scale, bounds.y() * ys * scale, bounds.width() * xs * scale, bounds.height() * ys * scale)
                                                          .adjusted(-1, -1, 1, 1));
        if (localDeviceRect.isEmpty()) {
            return;
        }
    }
    if (deviceRegion != Region::infinite()) {
        for (const Rect &clip : deviceRegion.rects()) {
            const RectF r = RectF(clip.translated(-deviceBackgroundRect.topLeft())).intersected(localDeviceRect);
            if (!r.isEmpty()) {
                effectiveShape.append(r);
            }
        }
    } else {
        effectiveShape.append(localDeviceRect);
    }
    if (effectiveShape.isEmpty()) {
        return;
    }

    // (Re)allocate the backdrop texture at device resolution.
    RenderData &render = info.render[m_currentView];
    GLenum textureFormat = GL_RGBA8;
    if (renderTarget.texture()) {
        textureFormat = renderTarget.texture()->internalFormat();
    }
    const QSize textureSize = scaledBackgroundRect.size();
    if (!render.texture || render.texture->size() != textureSize || render.texture->internalFormat() != textureFormat) {
        render.framebuffer.reset();
        render.smallFramebuffers.clear();
        render.smallTextures.clear();
        render.texture = GLTexture::allocate(textureFormat, textureSize);
        if (!render.texture) {
            qCWarning(LIQUIDGLASS) << "Failed to allocate backdrop texture";
            return;
        }
        render.texture->setFilter(GL_LINEAR);
        render.texture->setWrapMode(GL_CLAMP_TO_EDGE);
        render.framebuffer = std::make_unique<GLFramebuffer>(render.texture.get());
        if (!render.framebuffer->valid()) {
            qCWarning(LIQUIDGLASS) << "Failed to create backdrop framebuffer";
            render.framebuffer.reset();
            render.texture.reset();
            return;
        }
        EglContext::currentContext()->pushFramebuffer(render.framebuffer.get());
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        EglContext::currentContext()->popFramebuffer();
    }

    // Copy the freshly painted backdrop. Unchanged areas keep last frame's copy; the
    // BackgroundEffectItem guarantees the whole window is repainted when anything below changes.
    const Region dirtyRegion = viewport.mapFromDeviceCoordinatesContained(deviceRegion) & backgroundRect;
    for (const Rect &dirty : dirtyRegion.rects()) {
        const Rect dest = RectF(dirty.translated(-backgroundRect.topLeft())).scaled(scale).rounded();
        render.framebuffer->blitFromRenderTarget(renderTarget, viewport, dirty, dest);
    }

    // Glass with text over it: shrink the backdrop to 1/8 in three halvings. A linear blit to
    // exactly half size averages each 2x2 block, so this is a box average the shader can read
    // smoothly. Small, so redone whole whenever anything changed.
    bool toneReady = false;
    if (info.style.textTone != 0) {
        if (render.smallTextures.empty()) {
            QSize size = textureSize;
            for (int i = 0; i < 3; ++i) {
                size = QSize(std::max(1, (size.width() + 1) / 2), std::max(1, (size.height() + 1) / 2));
                auto texture = GLTexture::allocate(textureFormat, size);
                if (!texture) {
                    break;
                }
                texture->setFilter(GL_LINEAR);
                texture->setWrapMode(GL_CLAMP_TO_EDGE);
                auto framebuffer = std::make_unique<GLFramebuffer>(texture.get());
                if (!framebuffer->valid()) {
                    break;
                }
                render.smallTextures.push_back(std::move(texture));
                render.smallFramebuffers.push_back(std::move(framebuffer));
            }
            if (render.smallTextures.size() != 3) {
                render.smallFramebuffers.clear();
                render.smallTextures.clear();
            }
        }
        if (!render.smallTextures.empty()) {
            if (!dirtyRegion.isEmpty()) {
                GLFramebuffer *source = render.framebuffer.get();
                for (size_t i = 0; i < render.smallFramebuffers.size(); ++i) {
                    GLFramebuffer *target = render.smallFramebuffers[i].get();
                    EglContext::currentContext()->pushFramebuffer(source);
                    target->blitFromFramebuffer(Rect(QPoint(0, 0), source->size()), Rect(QPoint(0, 0), target->size()), GL_LINEAR);
                    EglContext::currentContext()->popFramebuffer();
                    source = target;
                }
            }
            toneReady = true;
        }
    }

    // Geometry: the clipped rects, in device pixels relative to the window, with matching texcoords.
    GLVertexBuffer *vbo = GLVertexBuffer::streamingBuffer();
    vbo->reset();
    vbo->setAttribLayout(std::span(GLVertexBuffer::GLVertex2DLayout), sizeof(GLVertex2D));
    const int vertexCount = effectiveShape.size() * 6;
    if (auto result = vbo->map<GLVertex2D>(vertexCount)) {
        auto map = *result;
        size_t i = 0;
        const float tw = textureSize.width();
        const float th = textureSize.height();
        for (const RectF &rect : effectiveShape) {
            const float x0 = rect.left(), y0 = rect.top(), x1 = rect.right(), y1 = rect.bottom();
            const float u0 = x0 / tw, v0 = 1.0f - y0 / th, u1 = x1 / tw, v1 = 1.0f - y1 / th;
            map[i++] = GLVertex2D{.position = QVector2D(x0, y0), .texcoord = QVector2D(u0, v0)};
            map[i++] = GLVertex2D{.position = QVector2D(x1, y1), .texcoord = QVector2D(u1, v1)};
            map[i++] = GLVertex2D{.position = QVector2D(x0, y1), .texcoord = QVector2D(u0, v1)};
            map[i++] = GLVertex2D{.position = QVector2D(x0, y0), .texcoord = QVector2D(u0, v0)};
            map[i++] = GLVertex2D{.position = QVector2D(x1, y0), .texcoord = QVector2D(u1, v0)};
            map[i++] = GLVertex2D{.position = QVector2D(x1, y1), .texcoord = QVector2D(u1, v1)};
        }
        vbo->unmap();
    } else {
        qCWarning(LIQUIDGLASS) << "Failed to map vertex buffer";
        return;
    }

    ShaderManager::instance()->pushShader(m_shader.get());

    QMatrix4x4 projection = viewport.projectionMatrix();
    projection.translate(scaledBackgroundRect.x(), scaledBackgroundRect.y());

    // The glass shape is the window minus the top/bottom insets.
    const GlassStyle &style = info.style;
    const RectF shape = glassRect(w, style);
    const float halfW = textureSize.width() * 0.5f;
    const float halfH = shape.height() * ys * scale * 0.5f;
    const float centerY = shape.y() * ys * scale + halfH;
    const float radius = style.radius > 0 ? std::min<float>(style.radius * gs * scale, std::min(halfW, halfH))
                                            : std::min(halfW, halfH);

    m_shader->setUniform(m_loc.mvp, projection);
    m_shader->setUniform(m_loc.box, QVector4D(halfW, centerY, halfW, halfH));
    m_shader->setUniform(m_loc.texSize, QVector2D(textureSize.width(), textureSize.height()));
    m_shader->setUniform(m_loc.radius, radius);
    m_shader->setUniform(m_loc.squircle, float(style.squircle));
    m_shader->setUniform(m_loc.bezel, float(style.bezel * gs * scale));
    m_shader->setUniform(m_loc.refraction, float(style.refraction * gs * scale));
    m_shader->setUniform(m_loc.aberration, float(style.aberration));
    m_shader->setUniform(m_loc.blurRadius, float(style.blurRadius * scale));
    m_shader->setUniform(m_loc.saturation, float(style.saturation));
    m_shader->setUniform(m_loc.tint, QVector4D(style.tint.redF(), style.tint.greenF(), style.tint.blueF(), style.tint.alphaF()));
    m_shader->setUniform(m_loc.highlight, float(style.highlight));
    m_shader->setUniform(m_loc.sideLight, float(style.sideLight));
    m_shader->setUniform(m_loc.opacity, float(w->opacity() * data.opacity() * (client ? client->opacity : 1.0)));
    // Readable text: average the backdrop over about 32 logical px (16 samples 8 px apart) and
    // keep it on the text's side of the limit, pulling towards a dark grey (light text) or an
    // off-white (dark text).
    const int tone = toneReady ? style.textTone : 0;
    m_shader->setUniform(m_loc.textTone, float(tone));
    m_shader->setUniform(m_loc.toneTex, 1);
    if (tone != 0) {
        m_shader->setUniform(m_loc.toneLimit, float(style.toneLimit));
        m_shader->setUniform(m_loc.toneSpacing, float(10.0 * gs * scale));
    }

    // Shaped glass: the client's boxes (centre, half size) in device px, melted together.
    std::array<float, MaxShapes * 4> boxes{};
    std::array<float, MaxShapes> radii{};
    int count = 0;
    {
        for (qsizetype i = 0; i < shapeRects.size() && count < MaxShapes; ++i) {
            const RectF &r = shapeRects[i];
            const float hw = r.width() * xs * scale * 0.5f;
            const float hh = r.height() * ys * scale * 0.5f;
            boxes[count * 4 + 0] = r.x() * xs * scale + hw;
            boxes[count * 4 + 1] = r.y() * ys * scale + hh;
            boxes[count * 4 + 2] = hw;
            boxes[count * 4 + 3] = hh;
            const qreal wanted = shapeRadii[i];
            radii[count] = wanted < 0 ? std::min(hw, hh) : std::min<float>(wanted * gs * scale, std::min(hw, hh));
            ++count;
        }
    }
    if (m_loc.shapeCount >= 0) {
        m_shader->setUniform(m_loc.shapeCount, count);
    }
    if (count > 0) {
        glUniform4fv(m_loc.shapes, count, boxes.data());
        glUniform1fv(m_loc.shapeRadius, count, radii.data());
        m_shader->setUniform(m_loc.smoothness, float((client ? client->smoothness : 0.0) * gs * scale));
    }

    if (tone != 0) {
        glActiveTexture(GL_TEXTURE1);
        render.smallTextures.back()->bind();
        glActiveTexture(GL_TEXTURE0);
    }
    render.texture->bind();

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    vbo->bindArrays();
    vbo->draw(GL_TRIANGLES, 0, vertexCount);
    vbo->unbindArrays();
    glDisable(GL_BLEND);
    if (tone != 0) {
        glActiveTexture(GL_TEXTURE1);
        render.smallTextures.back()->unbind();
        glActiveTexture(GL_TEXTURE0);
    }

    ShaderManager::instance()->popShader();
}

} // namespace KWin

#include "moc_liquidglasseffect.cpp"
