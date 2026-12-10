// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "effect/effect.h"
#include "scene/borderradius.h"
#include "effect/effectwindow.h"
#include "effect/offscreeneffect.h"
#include "opengl/glutils.h"

#include <QColor>
#include <QDBusContext>
#include <QHash>
#include <QStringList>
#include <QTimer>

#include <chrono>

#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace KWin
{

class BackgroundEffectItem;
class Window;
class LiquidGlassEffect;
class ShapeClientTracker;

// D-Bus face of the effect: org.kde.KWin /LiquidGlass, interface org.kde.liquidglass.
// Lets a client draw its glass as several shapes that melt into each other, and move them
// every frame (Beacon's search pill and the buttons that pull out of it).
class LiquidGlassShapesAdaptor : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.liquidglass")

public:
    explicit LiquidGlassShapesAdaptor(LiquidGlassEffect *effect);

public Q_SLOTS:
    // 1: SetShapes exists.
    Q_SCRIPTABLE int Version() const;
    // Glass for the caller's own windows (same pid) whose class contains windowClass.
    // style: "liquidglass;key=value;..." as in a window title. shapes: x, y, width, height,
    // radius per shape (logical px, window-local; radius < 0 = fully round), at most 8.
    // smoothness: how far (px) shapes reach out to melt into each other; 0 = plain union.
    // opacity: 0..1 for the glass. An empty list removes the glass.
    Q_SCRIPTABLE void SetShapes(const QString &windowClass, const QString &style, const QList<double> &shapes, double smoothness, double opacity);

private:
    LiquidGlassEffect *m_effect;
    ShapeClientTracker *m_tracker; // child object
};

// A CrossFadeEffect so the fill animation can fade the window's old contents into the new.
class LiquidGlassEffect : public CrossFadeEffect
{
    Q_OBJECT

public:
    LiquidGlassEffect();
    ~LiquidGlassEffect() override;

    static bool supported();

    void reconfigure(ReconfigureFlags flags) override;
    void prePaintScreen(ScreenPrePaintData &data) override;
    void postPaintScreen() override;
    void prePaintWindow(RenderView *view, EffectWindow *w, WindowPrePaintData &data) override;
    bool paintWindow(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w, int mask, const Region &deviceRegion, WindowPaintData &data) override;
    bool drawWindow(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w, int mask, const Region &deviceRegion, WindowPaintData &data) override;
    bool isActive() const override;

    // Run just after the built-in blur (20): a window that also asks for blur (the top bar's
    // popups) gets its frosted backdrop first, and our glass refracts that. The dock asks for no
    // blur, so it sees the plain backdrop.
    int requestedEffectChainPosition() const override
    {
        return 21;
    }

    static constexpr int MaxShapes = 8;
    void setShapes(const QString &busName, pid_t pid, const QString &windowClass, const QString &style, const QList<double> &shapes, double smoothness, double opacity);
    void forgetShapeClient(const QString &busName);

private:
    using Clock = std::chrono::steady_clock;

    // How one window's glass looks and behaves. The dock's comes from the config; any other
    // window can ask for glass with a title like "liquidglass;radius=16;tint=30,30,32,120;anim=popup"
    // (see styleFromCaption()).
    struct GlassStyle
    {
        qreal radius = 46; // <= 0: fully rounded ends (pill)
        qreal squircle = 3; // corner superellipse exponent; 2 = circular
        qreal bezel = 32;
        qreal refraction = 21;
        qreal aberration = 0.14;
        qreal blurRadius = 1.6;
        qreal saturation = 1.08;
        QColor tint = QColor(255, 255, 255, 16);
        qreal highlight = 0.3;
        qreal sideLight = 0; // 0: the side edges are a dark hairline (the dock); 1: lit like the top and bottom
        qreal insetTop = 0; // transparent strip at the top that isn't glass
        qreal insetBottom = 0; // transparent strip at the bottom that isn't glass
        // The window's text, so the glass keeps it readable over any backdrop (see glass.frag):
        // 1 = light text (the glass is kept dark enough), -1 = dark text (kept light enough), 0 = none.
        int textTone = 0;
        qreal toneLimit = 0; // brightest (light text) or darkest (dark text) the glass may get, 0..1
        enum class Animation {
            None,
            Popup, // fades in and drops a few pixels into place; fades out
            Notification, // slides in from the right; slides out; glides to new positions
        } animation = Animation::None;
        bool dock = false; // hides when windows overlap it, and maximized windows stop above it
        bool shaped = false; // drawn from a client's shapes (SetShapes) instead of the window rect
        // Shapes from the window title (shapes=): the glass is these boxes, the rest is clear.
        QList<RectF> titleRects; // window-local, logical px
        QList<qreal> titleRadii; // logical px; < 0 = fully round
    };

    // Glass a client draws itself as a few shapes, set over D-Bus (see LiquidGlassShapesAdaptor).
    struct ShapeClient
    {
        QString busName;
        pid_t pid = 0;
        QString windowClass;
        QString styleSpec; // the style string last parsed into style
        GlassStyle style;
        QList<RectF> rects; // window-local, logical px
        QList<qreal> radii; // logical px; < 0 = fully round
        qreal smoothness = 0;
        qreal opacity = 1;
    };

    struct RenderData
    {
        std::unique_ptr<GLTexture> texture; // unmodified backdrop behind the window, device pixels
        std::unique_ptr<GLFramebuffer> framebuffer;
        // For glass with text over it: the backdrop halved three times (1/2, 1/4, 1/8), a smooth
        // local average for the shader. Plain blits, as mipmaps came out as garbage on some drivers.
        std::vector<std::unique_ptr<GLTexture>> smallTextures;
        std::vector<std::unique_ptr<GLFramebuffer>> smallFramebuffers;
    };

    struct WindowData
    {
        std::unique_ptr<BackgroundEffectItem> item; // makes the scene repaint us when anything below changes
        std::unordered_map<RenderView *, RenderData> render;

        // Dodge ("hide when a window overlaps") state. 0 = fully shown, 1 = fully hidden.
        qreal hideProgress = 0;
        bool wantHidden = false;
        bool hiddenByUs = false; // we called Window::setHidden(true)
        bool revealed = false; // shown despite an overlapping window: the pointer hit the screen edge
        std::chrono::steady_clock::time_point lastTick;

        GlassStyle style;

        // Open, close and move animations (styles with an animation).
        Clock::time_point added;
        bool appearing = false;
        Clock::time_point appearStart;
        bool closing = false;
        Clock::time_point closeStart;
        EffectWindowDeletedRef deletedRef; // keeps a closed window around while it animates out
        bool moving = false;
        QPointF moveFrom; // offset from the new position at the start of the move
        Clock::time_point moveStart;
    };

    // The style for a window, or nothing if it gets no glass.
    std::optional<GlassStyle> styleFor(EffectWindow *w) const;
    std::optional<GlassStyle> styleFromCaption(const QString &caption) const;
    const ShapeClient *shapeClientFor(EffectWindow *w) const;
    RectF effectRect(EffectWindow *w, const GlassStyle &style) const; // window-local area the glass covers
    void slotWindowClosed(EffectWindow *w);
    void windowMoved(EffectWindow *w, const RectF &oldGeometry);
    bool animating(const WindowData &data, Clock::time_point now) const;
    // Offset and opacity of a window's open/close/move animation right now.
    void animationState(EffectWindow *w, const WindowData &data, Clock::time_point now, QPointF *offset, qreal *opacity, qreal *scale = nullptr) const;
    // How long a window's open animation runs.
    std::chrono::milliseconds appearDuration(const WindowData &data) const;
    void updateWindow(EffectWindow *w);
    void slotWindowAdded(EffectWindow *w);
    void slotWindowDeleted(EffectWindow *w);
    void slotViewRemoved(RenderView *view);
    void scheduleDodgeCheck();
    void updateDodge();
    // coveringOnly: count only fullscreen and (really) maximized windows, which hide the dock
    // even when DodgeWindows is off.
    bool overlapsDock(EffectWindow *dock, bool coveringOnly = false) const;
    void setDockHidden(EffectWindow *dock, WindowData &data, bool hidden);
    bool isAnimating(const WindowData &data) const;
    void slotMouseChanged(const QPointF &pos);
    void endRevealIfPointerLeft();
    bool atRevealEdge(EffectWindow *dock, const QPointF &pos) const;
    bool keepsRevealed(EffectWindow *dock, const QPointF &pos) const;
    static RectF glassRect(EffectWindow *w, const GlassStyle &style); // window-local
    void slotMaximizeAboutToChange(Window *window, MaximizeMode mode);
    void updateCornerRadius(Window *window);
    void fillOrRestore(Window *window);
    void fillOnOpen(Window *window);
    RectF fillArea(Window *window) const;
    bool isSensibleRestore(Window *window, const RectF &rect) const;
    RectF restoreGeometryFor(Window *window, const RectF &candidate) const;
    static QString appKey(Window *window);
    void startMorph(Window *window);
    void endMorph(EffectWindow *w);
    void paintGlass(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w, WindowData &info, int mask, const Region &deviceRegion, const WindowPaintData &data);

    std::unique_ptr<GLShader> m_shader;
    struct
    {
        int mvp = -1;
        int box = -1;
        int texSize = -1;
        int radius = -1;
        int squircle = -1;
        int bezel = -1;
        int refraction = -1;
        int aberration = -1;
        int blurRadius = -1;
        int saturation = -1;
        int tint = -1;
        int highlight = -1;
        int sideLight = -1;
        int opacity = -1;
        int shapes = -1;
        int shapeRadius = -1;
        int shapeCount = -1;
        int smoothness = -1;
        int textTone = -1;
        int toneLimit = -1;
        int toneTex = -1;
        int toneSpacing = -1;
    } m_loc;

    std::vector<ShapeClient> m_shapeClients;
    std::unique_ptr<LiquidGlassShapesAdaptor> m_dbus;

    // Config ([Effect-liquidglass] in kwinrc), logical pixels where applicable.
    QString m_matchCaption;
    QString m_matchClass;
    QString m_matchDockClass;
    GlassStyle m_dockStyle; // the dock's glass, and that of windows matched by caption or class
    std::chrono::milliseconds m_popupDuration{200};
    // Popups grow out of the bar on a spring (with a hint of overshoot) instead of only fading in.
    bool m_popupSpring = true;
    std::chrono::milliseconds m_popupSpringDuration{380};
    std::chrono::milliseconds m_notificationDuration{420};
    bool m_dodgeWindows = true;
    QStringList m_dodgeIgnore; // window captions that never hide the dock (e.g. a fake wallpaper)
    std::chrono::milliseconds m_hideDuration{280};
    bool m_dodgeCheckPending = false;
    bool m_revealOnEdge = true; // pointer at the bottom screen edge shows a dodged dock
    QTimer m_revealEndTimer; // hides a revealed dock again once the pointer has left it

    // Maximize above the dock: with DodgeWindows off, a maximize makes the window fill the area
    // above the dock instead (not maximized, so it keeps its corners and shadow). With it on,
    // maximizing is left alone: the window covers the dock, which hides.
    bool m_fillOnMaximize = true;
    qreal m_fillGap = 0; // space between a filled window and the dock's glass
    bool m_adjustingMaximize = false;
    std::unordered_map<Window *, RectF> m_filled; // window filled by us -> geometry to go back to
    // App (desktop file name or class) -> geometry to go back to of its last window that closed
    // while filled. A reopened app comes back filled (it saved the filled size, or reopens
    // maximized); this is where un-filling it goes. In memory only.
    QHash<QString, RectF> m_lastRestore;

    // Fill/un-fill animation, like KWin's Maximize effect: the window is drawn moving and scaling
    // from its old geometry to the new one while its old contents fade out.
    struct Morph
    {
        RectF from; // frame geometry before the fill
        bool started = false; // the window has its new size (the app has committed it)
        std::chrono::steady_clock::time_point start;
    };
    std::unordered_map<EffectWindow *, Morph> m_morphs;
    std::chrono::milliseconds m_fillDuration{150};

    // KWin's blur rounds its corners by Window::borderRadius(), which only the decoration sets.
    // With the Rounded Corners effect (shapecorners) loaded, report its radius instead, so the
    // blur behind translucent windows follows the same corners.
    bool m_matchRoundedCorners = true;
    qreal m_roundedActive = 0;
    qreal m_roundedInactive = 0;
    bool m_roundedSkipMaximized = false;
    std::unordered_map<Window *, BorderRadius> m_cornerOriginal; // windows we set a radius on -> their own

    RenderView *m_currentView = nullptr;
    std::unordered_map<EffectWindow *, WindowData> m_windows;
};

} // namespace KWin
