/*
 * Infomaniak kDrive - Desktop
 * Copyright (C) 2023-2026 Infomaniak Network SA
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "windowdecorationcontroller.h"

#include <QByteArray>
#include <QEvent>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QPlatformSurfaceEvent>
#include <QRegion>
#include <QScopedPointer>
#include <QWindow>
#include <QtGui/qguiapplication_platform.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <span>

#include <dlfcn.h>

// Private Qt API. Qt is always bundled with the application, so these headers match the Qt it runs with. They come before
// Xlib, whose None macro would rewrite an enumerator of qplatformwindow_p.h.
#include <QtGui/private/qhighdpiscaling_p.h>
#include <QtGui/qpa/qplatformwindow_p.h>

// Private APIs have no compatibility guarantee, even between patch releases.
#if QT_VERSION != QT_VERSION_CHECK(6, 12, 0)
#error "Qt version changed: check QWaylandWindow::setCustomMargins() and surfaceRole() and QHighDpi in the qtbase sources \
of this version (src/plugins/platforms/wayland/qwaylandwindow.cpp, plugins/shellintegration/xdg-shell), then update this check."
#endif

#include <X11/Xlib.h>
#include <X11/extensions/shape.h>
#include <xcb/xcb.h>
// Xlib defines Expose as the numeric X11 event type, which would rewrite QEvent::Expose into a numeric constant. The
// X11 spelling is unused here, so drop it rather than qualifying every Qt enumerator that collides with it.
#undef Expose

using namespace Qt::StringLiterals;

// libwayland-client types, only handled through pointers: the client needs no Wayland development package.
struct wl_object;
struct wl_proxy;
struct xdg_toplevel;

namespace KDC {

Q_LOGGING_CATEGORY(lcWindowDecoration, "gui.v4.windowdecoration", QtInfoMsg)

namespace {

/*
 * The frameless QML window is larger than its visible surface because it reserves transparent space for a diffuse
 * shadow. If the native input region covered that complete window, the invisible shadow would intercept clicks meant
 * for applications behind kDrive.
 *
 * The controller therefore keeps only the following area interactive:
 *
 *     transparent shadow | resize handle | visible surface | resize handle | transparent shadow
 *
 * QML describes this geometry in device-independent pixels. QWindow::setMask() accepts that coordinate system and lets
 * Qt perform the platform conversion. XShape is a lower-level native X11 API, so its rectangle must first be converted
 * with the target window's device-pixel ratio.
 *
 * The controller also publishes the transparent margin to the window manager: through _GTK_FRAME_EXTENTS on X11, and
 * through the xdg window geometry on native Wayland. Window managers use it to align the visible surface, rather than
 * the outer edge of the shadow, when snapping or maximizing the window.
 *
 * CMake requires both the xcb and wayland Qt features, so the X11 and Wayland code is always compiled. Which one runs is
 * decided at runtime from the active platform plugin.
 *
 * The X11 input-region helper returns true only when the requested native operation was actually applied. A false
 * result always means that applyInputRegion() must use the Qt fallback.
 */

/**
 * Returns whether the application runs through Qt's XCB platform plugin (native X11 or XWayland).
 */
bool runsOnX11() {
    return QGuiApplication::platformName() == u"xcb"_s;
}

/**
 * Returns whether the application runs through Qt's native Wayland platform plugin ("wayland", "wayland-egl", ...).
 */
bool runsOnWayland() {
    return QGuiApplication::platformName().startsWith(u"wayland"_s);
}

using X11ExtensionCode = std::int32_t;
using X11RectangleCoordinate = std::int16_t;
using X11RectangleDimension = std::uint16_t;

/**
 * Returns the Xlib display only when the application is currently running through Qt's XCB platform plugin.
 *
 * The same Qt build also runs with the Wayland platform plugin, in which case calling Xlib would be invalid.
 */
Display *x11Display() {
    if (!runsOnX11()) {
        return nullptr;
    }

    const auto *const x11Application = qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
    return x11Application == nullptr ? nullptr : x11Application->display();
}

/**
 * Returns the xcb connection only when the application is currently running through Qt's XCB platform plugin.
 *
 * Mirrors x11Display() for the lower-level xcb API. It backs the _GTK_FRAME_EXTENTS publication, which uses
 * xcb_change_property to store a genuine 32-bit CARDINAL array (see updateX11FrameExtents).
 */
xcb_connection_t *x11Connection() {
    if (!runsOnX11()) {
        return nullptr;
    }

    const auto *const x11Application = qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
    return x11Application == nullptr ? nullptr : x11Application->connection();
}

/**
 * Returns whether the connected X server advertises the requested extension.
 */
bool x11ExtensionAvailable(Display *const display, const QByteArray &extensionName) {
    // XQueryExtension requires int pointers for its three output parameters.
    X11ExtensionCode opcode = 0;
    X11ExtensionCode eventBase = 0;
    X11ExtensionCode errorBase = 0;
    return XQueryExtension(display, extensionName.constData(), &opcode, &eventBase, &errorBase) != False;
}

/**
 * Flushes the Xlib output buffer so queued requests reach the server promptly.
 *
 * XFlush's int return is not a documented success status and is intentionally ignored: whether a native request took
 * effect cannot be known without a synchronous round-trip (XSync) plus the asynchronous error handler, which this
 * controller does not use. Callers therefore report success from having issued the request, not from this flush.
 */
void flushX11(Display *const display) {
    (void) XFlush(display);
}

/**
 * Detects whether an X11 compositing manager owns the standard per-screen compositor selection.
 *
 * A transparent top-level X11 window needs a compositor to blend its alpha channel with the desktop. Without one, the
 * reserved shadow margin can appear black or opaque. Compositors advertise themselves by owning _NET_WM_CM_S<n>, where
 * <n> is the X11 screen number. XWayland does not need to expose this selection because its Wayland compositor already
 * provides composition; that case is detected separately through the XWAYLAND extension.
 */
bool x11CompositingManagerRunning(Display *const display) {
    const QByteArray selectionName = "_NET_WM_CM_S"_ba + QByteArray::number(DefaultScreen(display));
    const auto selectionAtom = XInternAtom(display, selectionName.constData(), True);
    return selectionAtom != None && XGetSelectionOwner(display, selectionAtom) != None;
}

/**
 * Returns whether the application runs on an X11 server without the Shape extension: the input region then falls back
 * to QWindow::setMask(), which clips the rendered shadow. Fixed for the lifetime of the display, so checked once.
 */
bool x11ShapeExtensionMissing() {
    auto *const display = x11Display();
    if (display == nullptr) {
        return false;
    }

    X11ExtensionCode eventBase = 0;
    X11ExtensionCode errorBase = 0;
    return !XShapeQueryExtension(display, &eventBase, &errorBase);
}

/**
 * Converts a logical Qt rectangle to the native pixel coordinates expected by XShape.
 *
 * The right and bottom boundaries are scaled before rebuilding the size. This keeps the converted edges consistent
 * when the device-pixel ratio is fractional; scaling x and width independently could otherwise introduce a one-pixel
 * gap or overlap through different rounding results.
 */
QRect toNativePixels(const QRect &rect, const qreal devicePixelRatio) {
    const auto left = qRound(rect.x() * devicePixelRatio);
    const auto top = qRound(rect.y() * devicePixelRatio);
    const auto right = qRound((rect.x() + rect.width()) * devicePixelRatio);
    const auto bottom = qRound((rect.y() + rect.height()) * devicePixelRatio);
    return {left, top, qMax(0, right - left), qMax(0, bottom - top)};
}

/**
 * Applies the input region directly through the X11 Shape extension.
 *
 * Returns true only after an XShape request has been issued. Returns false when X11 is not the active platform, the
 * display or native window is unavailable, or the Shape extension is unsupported, allowing applyInputRegion() to use
 * QWindow::setMask() instead.
 */
bool updateX11InputRegion(const QWindow *const window, const QRect &inputRect, const bool customFrameEnabled) {
    auto *const display = x11Display();
    if (display == nullptr) {
        return false;
    }

    X11ExtensionCode eventBase = 0;
    if (X11ExtensionCode errorBase = 0; !XShapeQueryExtension(display, &eventBase, &errorBase)) {
        return false;
    }

    // winId() creates the native platform window when necessary. An unmapped X11 window may still have a valid XID.
    const auto windowId = window->winId();
    if (windowId == 0) {
        return false;
    }

    if (!customFrameEnabled) {
        // A null ShapeInput mask restores the default full-window input region.
        XShapeCombineMask(display, windowId, ShapeInput, 0, 0, None, ShapeSet);
        flushX11(display);
        return true;
    }

    const auto nativeInputRect = toNativePixels(inputRect, window->devicePixelRatio());
    XRectangle rectangle{
            .x = static_cast<X11RectangleCoordinate>(nativeInputRect.x()),
            .y = static_cast<X11RectangleCoordinate>(nativeInputRect.y()),
            .width = static_cast<X11RectangleDimension>(nativeInputRect.width()),
            .height = static_cast<X11RectangleDimension>(nativeInputRect.height()),
    };
    XShapeCombineRectangles(display, windowId, ShapeInput, 0, 0, &rectangle, 1, ShapeSet, Unsorted);
    flushX11(display);
    return true;
}

/**
 * Publishes the invisible decoration margins used by X11 window managers for placement, snapping, and maximization.
 *
 * _GTK_FRAME_EXTENTS contains the left, right, top, and bottom margins, in native pixels, between the native window
 * bounds and the visible application frame. A zero margin tells the window manager that the complete native window is
 * visible, which is the correct state when the custom frame is disabled or maximized.
 *
 * The property is written through xcb rather than Xlib on purpose: xcb stores a format-32 property as genuine 32-bit
 * values, so std::uint32_t is exactly the expected element type. Xlib's XChangeProperty would instead require an array
 * of `long` (64-bit on LP64) for the same format. The atom itself is still interned through Xlib, which caches it
 * client-side and therefore avoids a server round-trip on every decoration update.
 */
void updateX11FrameExtents(const QWindow *const window, const qreal frameMargin) {
    auto *const display = x11Display();
    auto *const connection = x11Connection();
    if (display == nullptr || connection == nullptr) {
        return;
    }

    const auto windowId = static_cast<xcb_window_t>(window->winId());
    if (windowId == 0) {
        return;
    }

    const auto nativeMargin = static_cast<std::uint32_t>(qMax(0, qRound(frameMargin * window->devicePixelRatio())));
    // The shadow margin is uniform, so the four {left, right, top, bottom} extents all carry nativeMargin.
    const std::array<std::uint32_t, 4> frameExtents{nativeMargin, nativeMargin, nativeMargin, nativeMargin};
    // only_if_exists = False makes XInternAtom create the atom when missing, so it always returns a usable value
    // (unlike the True passed for the compositor-selection lookup, which only probes for an already-existing atom).
    const auto frameExtentsAtom = static_cast<xcb_atom_t>(XInternAtom(display, "_GTK_FRAME_EXTENTS", False));

    // xcb_change_property (re)sets _GTK_FRAME_EXTENTS on the native window to our CARDINAL[4]
    // {left, right, top, bottom} array. The window manager treats this margin as decoration/shadow area
    // outside the "real" window, excluding it from snapping, tiling and maximize geometry.
    // The format argument is the value bit-width, fixed at 32 because _GTK_FRAME_EXTENTS is CARDINAL/32
    // (EWMH). The following count is a number of elements (4), not a size in bytes.
    constexpr std::uint8_t frameExtentsFormatBits = 32;
    (void) xcb_change_property(connection, XCB_PROP_MODE_REPLACE, windowId, frameExtentsAtom, XCB_ATOM_CARDINAL,
                               frameExtentsFormatBits, frameExtents.size(), frameExtents.data());
    (void) xcb_flush(connection);
}

/** Whether the custom transparent shadow can be shown, and why, for the log. */
struct CustomShadowSupport {
        bool supported = true;
        QString reason;
};

/**
 * Determines whether the custom transparent shadow is safe on the current platform.
 *
 * Native Wayland and XWayland both run through a Wayland compositor. On a native X11 server, the custom shell is
 * enabled only when an X11 compositing manager owns the standard compositor selection. The result is cached by
 * WindowDecorationController and exposed to QML as a CONSTANT property.
 */
CustomShadowSupport detectCustomShadowSupport() {
    if (runsOnX11()) {
        auto *const display = x11Display();
        if (display == nullptr) {
            return {.supported = false, .reason = u"no X11 display"_s};
        }

        if (x11ExtensionAvailable(display, "XWAYLAND"_ba)) {
            return {.supported = true, .reason = u"XWayland"_s};
        }

        if (x11CompositingManagerRunning(display)) {
            return {.supported = true, .reason = u"X11 compositing manager running"_s};
        }

        return {.supported = false, .reason = u"no X11 compositing manager"_s};
    }

    return {.supported = true, .reason = u"%1 platform"_s.arg(QGuiApplication::platformName())};
}

/**
 * Applies the input region using the most appropriate available integration.
 *
 * The direct XShape path avoids clipping the rendered shadow while changing only ShapeInput. When that path cannot be
 * used, QWindow::setMask() provides the portable fallback and accepts the original logical-pixel rectangle.
 */
void applyInputRegion(QWindow *const window, const QRect &inputRect, const bool customFrameEnabled) {
    if (updateX11InputRegion(window, inputRect, customFrameEnabled)) {
        return;
    }

    window->setMask(customFrameEnabled ? QRegion(inputRect) : QRegion());
}

/**
 * Returns whether the window manager currently sizes @p window to a whole area (maximized or full screen). QML hides
 * the custom frame and its shadow margin in these states.
 */
bool fillsWindowManagerArea(const QWindow *const window) {
    return window->windowStates().testAnyFlags(Qt::WindowMaximized | Qt::WindowFullScreen);
}

/** Outcome of a window menu request, with the reason when it was not sent, for a single diagnostic. */
struct WindowMenuRequest {
        // Not named Status: Xlib defines a Status macro.
        enum class Outcome : std::uint8_t {
            Sent,
            // The window manager does not offer a window menu: an optional capability, not an error.
            Unsupported,
            Failed,
        };

        Outcome outcome = Outcome::Failed;
        QString reason;
};

/** An xcb reply, allocated by xcb with malloc and released with free, as Qt does for its own replies. */
template<typename Reply>
using X11Reply = QScopedPointer<Reply, QScopedPointerPodDeleter>;

/**
 * Returns the atom named @p name, or XCB_ATOM_NONE when @p onlyIfExists and nobody created it yet.
 */
xcb_atom_t x11Atom(xcb_connection_t *const connection, const QByteArray &name, const bool onlyIfExists) {
    const X11Reply<xcb_intern_atom_reply_t> reply(xcb_intern_atom_reply(
            connection,
            xcb_intern_atom(connection, onlyIfExists ? 1 : 0, static_cast<std::uint16_t>(name.size()), name.constData()),
            nullptr));
    return reply.isNull() ? static_cast<xcb_atom_t>(XCB_ATOM_NONE) : reply->atom;
}

/**
 * Returns the root window of @p windowId: with several X screens, it is not always the default one, and the window
 * manager to ask is the one of that root.
 */
xcb_window_t x11RootWindow(xcb_connection_t *const connection, const xcb_window_t windowId) {
    const X11Reply<xcb_get_geometry_reply_t> geometry(
            xcb_get_geometry_reply(connection, xcb_get_geometry(connection, windowId), nullptr));
    return geometry.isNull() ? XCB_NONE : geometry->root;
}

/**
 * Returns whether the X11 window manager of @p root lists @p atom in _NET_SUPPORTED, the EWMH hints it implements.
 */
bool x11WindowManagerSupports(xcb_connection_t *const connection, const xcb_window_t root, const xcb_atom_t atom) {
    const auto supportedAtom = x11Atom(connection, "_NET_SUPPORTED"_ba, true);
    if (supportedAtom == XCB_ATOM_NONE) {
        return false;
    }

    // The length is in 32-bit units: far more than the hints any window manager lists.
    constexpr std::uint32_t maximumAtomCount = 4096;
    const X11Reply<xcb_get_property_reply_t> property(xcb_get_property_reply(
            connection, xcb_get_property(connection, 0, root, supportedAtom, XCB_ATOM_ATOM, 0, maximumAtomCount), nullptr));
    if (constexpr std::uint8_t atomFormatBits = 32;
        property.isNull() || property->type != XCB_ATOM_ATOM || property->format != atomFormatBits) {
        return false;
    }

    const auto valueSize = static_cast<std::size_t>(qMax(0, xcb_get_property_value_length(property.data())));
    const std::span<const xcb_atom_t> atoms(static_cast<const xcb_atom_t *>(xcb_get_property_value(property.data())),
                                            valueSize / sizeof(xcb_atom_t));
    return std::ranges::find(atoms, atom) != atoms.end();
}

/**
 * Asks the X11 window manager to show its window menu at @p position (logical window coordinates), as GTK does for its
 * client-side decorated windows: a _GTK_SHOW_WINDOW_MENU client message, implemented by mutter and KWin.
 */
WindowMenuRequest showX11WindowMenu(const QWindow *const window, const QPointF &position) {
    auto *const display = x11Display();
    auto *const connection = x11Connection();
    if (display == nullptr || connection == nullptr) {
        return {.outcome = WindowMenuRequest::Outcome::Failed, .reason = u"no X11 connection"_s};
    }

    const auto windowId = static_cast<xcb_window_t>(window->winId());
    const xcb_window_t root = windowId == 0 ? xcb_window_t{XCB_NONE} : x11RootWindow(connection, windowId);
    if (root == XCB_NONE) {
        return {.outcome = WindowMenuRequest::Outcome::Failed, .reason = u"no native X11 window"_s};
    }

    const auto showWindowMenuAtom = x11Atom(connection, "_GTK_SHOW_WINDOW_MENU"_ba, true);
    if (showWindowMenuAtom == XCB_ATOM_NONE || !x11WindowManagerSupports(connection, root, showWindowMenuAtom)) {
        return {.outcome = WindowMenuRequest::Outcome::Unsupported,
                .reason = u"the X11 window manager does not support _GTK_SHOW_WINDOW_MENU"_s};
    }

    // The window manager grabs the pointer for its menu: release the implicit grab of the pressed button first.
    (void) XUngrabPointer(display, CurrentTime);

    // Converted before rounding, so that a fractional scale factor does not shift the menu.
    const auto rootPosition = QHighDpi::toNativeGlobalPosition(window->mapToGlobal(position), window).toPoint();
    // GTK sends the XI2 device of the click; mutter and KWin ignore it. 2 is the virtual core pointer.
    constexpr std::uint32_t virtualCorePointerId = 2;
    constexpr std::int32_t clientMessageFormatBits = 32;
    // Designated initializers make xclient, then data.l, the active members of the XEvent unions.
    const XClientMessageEvent message{
            .type = ClientMessage,
            // Set by the X server and by XSendEvent.
            .serial = 0,
            .send_event = False,
            .display = display,
            .window = windowId,
            .message_type = showWindowMenuAtom,
            .format = clientMessageFormatBits,
            .data = {.l = {virtualCorePointerId, rootPosition.x(), rootPosition.y(), 0, 0}},
    };
    XEvent event{.xclient = message};
    const auto sent = XSendEvent(display, root, False, SubstructureNotifyMask | SubstructureRedirectMask, &event) != 0;
    flushX11(display);
    if (!sent || xcb_connection_has_error(connection) != 0) {
        return {.outcome = WindowMenuRequest::Outcome::Failed, .reason = u"the X11 request could not be sent"_s};
    }

    return {.outcome = WindowMenuRequest::Outcome::Sent, .reason = {}};
}

/**
 * Asks the Wayland compositor to show its window menu at @p position (logical surface coordinates): the
 * xdg_toplevel.show_window_menu request.
 *
 * The xdg_toplevel comes from the private Qt window interface, the seat and serial of the click from the public
 * application one. The request is marshalled by wl_proxy_marshal(), looked up at runtime in the libwayland-client
 * already loaded by Qt's Wayland plugin, so the client needs no Wayland development package.
 */
WindowMenuRequest showWaylandWindowMenu(QWindow *const window, const QPointF &position) {
    auto *const waylandWindow = window->nativeInterface<QNativeInterface::Private::QWaylandWindow>();
    auto *const waylandApplication = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (waylandWindow == nullptr || waylandApplication == nullptr) {
        return {.outcome = WindowMenuRequest::Outcome::Failed, .reason = u"Wayland interfaces unavailable"_s};
    }

    // Null unless the window is a mapped toplevel (and not a popup).
    auto *const toplevel = waylandWindow->surfaceRole<xdg_toplevel>();
    auto *const seat = waylandApplication->lastInputSeat();
    if (toplevel == nullptr || seat == nullptr) {
        return {.outcome = WindowMenuRequest::Outcome::Failed, .reason = u"no Wayland toplevel or seat"_s};
    }

    // RTLD_NOLOAD: only reuse the library Qt loaded, never load another one.
    void *const library = dlopen("libwayland-client.so.0", RTLD_LAZY | RTLD_NOLOAD);
    if (library == nullptr) {
        return {.outcome = WindowMenuRequest::Outcome::Failed, .reason = u"libwayland-client not loaded"_s};
    }

    // The exact libwayland-client prototype: void wl_proxy_marshal(struct wl_proxy *proxy, uint32_t opcode, ...).
    using ProxyMarshal = void (*)(wl_proxy *, std::uint32_t, ...);
    const auto marshal = std::bit_cast<ProxyMarshal>(dlsym(library, "wl_proxy_marshal"));
    if (marshal != nullptr) {
        // Request opcode and arguments (object seat, uint serial, int x, int y), fixed by the stable xdg-shell protocol.
        // An xdg_toplevel is a wl_proxy, and libwayland reads an object argument as a wl_object pointer.
        constexpr std::uint32_t showWindowMenuOpcode = 4;
        const auto surfacePosition = QHighDpi::toNativeLocalPosition(position, window).toPoint();
        marshal(std::bit_cast<wl_proxy *>(toplevel), showWindowMenuOpcode, std::bit_cast<wl_object *>(seat),
                static_cast<std::uint32_t>(waylandApplication->lastInputSerial()), static_cast<std::int32_t>(surfacePosition.x()),
                static_cast<std::int32_t>(surfacePosition.y()));
    }

    (void) dlclose(library);
    if (marshal == nullptr) {
        return {.outcome = WindowMenuRequest::Outcome::Failed, .reason = u"wl_proxy_marshal not found"_s};
    }

    return {.outcome = WindowMenuRequest::Outcome::Sent, .reason = {}};
}

} // namespace

WindowDecorationController::WindowDecorationController(QObject *const parent) :
    QObject(parent) {
    const auto support = detectCustomShadowSupport();
    _customShadowsSupported = support.supported;
    _customShadowsReason = support.reason;
    _x11ShapeExtensionMissing = x11ShapeExtensionMissing();
}

bool WindowDecorationController::customShadowsSupported() const {
    return _customShadowsSupported;
}

void WindowDecorationController::showWindowMenu(QWindow *const window, const QPointF position) {
    if (window == nullptr) {
        qCWarning(lcWindowDecoration) << "Window menu requested without a window";
        return;
    }

    const auto request = runsOnWayland() ? showWaylandWindowMenu(window, position) : showX11WindowMenu(window, position);
    switch (request.outcome) {
        case WindowMenuRequest::Outcome::Sent:
            qCDebug(lcWindowDecoration) << "Window menu requested at" << position;
            break;
        case WindowMenuRequest::Outcome::Unsupported:
            qCDebug(lcWindowDecoration).noquote() << u"No window menu: %1"_s.arg(request.reason);
            break;
        case WindowMenuRequest::Outcome::Failed:
            qCWarning(lcWindowDecoration).noquote() << u"Window menu request failed: %1"_s.arg(request.reason);
            break;
    }
}

void WindowDecorationController::applyDecoration(QWindow *const window, const DecorationRequest &request) {
    // Keep the resize handles interactive by excluding only the outer part of the shadow margin. A maximized window
    // passes a zero frameMargin, so clamping the subtraction restores the full-window input region.
    const auto interactiveMargin = qMax<int32_t>(0, qRound(request.frameMargin - request.resizeHandleThickness));
    const auto interactiveWidth = qMax<int32_t>(0, window->width() - (2 * interactiveMargin));
    const auto interactiveHeight = qMax<int32_t>(0, window->height() - (2 * interactiveMargin));
    const QRect inputRect{interactiveMargin, interactiveMargin, interactiveWidth, interactiveHeight};
    applyInputRegion(window, inputRect, request.customFrameEnabled);

    // The window manager learns the shadow margin: through _GTK_FRAME_EXTENTS on X11, the xdg window geometry on Wayland.
    const auto frameMargin = request.customFrameEnabled ? request.frameMargin : 0;
    updateX11FrameExtents(window, frameMargin);
    applyWaylandFrameMargin(window, frameMargin);
}

/**
 * Publishes the shadow margin to a native Wayland compositor (xdg window geometry), so snapping and maximization align
 * the visible surface. No-op on X11.
 *
 * Private Qt API, safe because Qt is bundled. The build fails on another Qt version until it is checked (see the
 * QT_VERSION guard of the private includes).
 *
 * setCustomMargins() resizes the window by the margin difference. Kept after a maximize or restore, whose configured
 * size still holds the previous margin; undone otherwise, as the QML size already reserves the margin.
 */
void WindowDecorationController::applyWaylandFrameMargin(QWindow *const window, const qreal frameMargin) {
    // Before the native window exists (QML completion), there is no interface yet: the Expose replay publishes it.
    if (window->handle() == nullptr) {
        return;
    }

    auto *const waylandWindow = window->nativeInterface<QNativeInterface::Private::QWaylandWindow>();
    if (waylandWindow == nullptr) {
        // Expected on X11. On Wayland, the private interface changed with Qt: snapping would include the shadow again.
        if (!_waylandInterfaceMissingLogged && runsOnWayland()) {
            _waylandInterfaceMissingLogged = true;
            qCWarning(lcWindowDecoration) << "Wayland window interface unavailable, shadow margin not published";
        }
        return;
    }

    const auto margin = static_cast<int32_t>(qMax(0, qRound(frameMargin)));
    // Compared in native pixels: the native margin of a same logical margin changes with the scale factor of the screen.
    const auto nativeMargins = QHighDpi::toNativePixels(QMargins(margin, margin, margin, margin), window);
    const auto previous = _waylandFrameMargins.constFind(window);
    const auto published = previous != _waylandFrameMargins.cend();
    if (published && previous->nativeMargins == nativeMargins) {
        return;
    }

    const auto fillsArea = fillsWindowManagerArea(window);
    const auto resizedByCompositor = published && previous->fillsWindowManagerArea != fillsArea;
    const auto previousSize = window->size();

    // Stored first: setCustomMargins() resizes the window, and QML reapplies the decoration from its size handlers.
    (void) _waylandFrameMargins.insert(window, {.nativeMargins = nativeMargins, .fillsWindowManagerArea = fillsArea});
    waylandWindow->setCustomMargins(nativeMargins);

    if (!resizedByCompositor) {
        window->resize(previousSize);
    }

    const auto windowId = window->property("windowId").toString();
    qCInfo(lcWindowDecoration).noquote() << u"Wayland shadow margin of the %1 window: %2 px, size %3x%4 %5"_s
                                                    .arg(windowId.isEmpty() ? u"unnamed"_s : windowId)
                                                    .arg(margin)
                                                    .arg(window->width())
                                                    .arg(window->height())
                                                    .arg(resizedByCompositor ? u"(set by the compositor)"_s : u"(kept)"_s);
}

void WindowDecorationController::updateWindowDecoration(QWindow *const window, const bool customFrameEnabled,
                                                        const qreal frameMargin, const qreal resizeHandleThickness) {
    if (window == nullptr) {
        qCWarning(lcWindowDecoration) << "Window decoration requested without a window";
        return;
    }

    // Logged here rather than at detection: the controller is built before the application sets up logging.
    if (!_customShadowsLogged) {
        _customShadowsLogged = true;
        qCInfo(lcWindowDecoration).noquote() << u"Custom window frame and shadow %1 (%2)"_s.arg(
                _customShadowsSupported ? u"enabled"_s : u"disabled, native decorations"_s, _customShadowsReason);
        if (_x11ShapeExtensionMissing) {
            qCWarning(lcWindowDecoration) << "X11 Shape extension unavailable, the window mask fallback clips the shadow";
        }
    }

    if (!_decorationRequests.contains(window)) {
        window->installEventFilter(this);
        // The hashes keep a raw pointer, so drop the entries with the window rather than leaving a dangling key that a
        // later window could reuse.
        (void) connect(window, &QObject::destroyed, this, [this, window] {
            (void) _decorationRequests.remove(window);
            (void) _waylandFrameMargins.remove(window);
        });
    }

    const DecorationRequest request{
            .customFrameEnabled = customFrameEnabled, .frameMargin = frameMargin, .resizeHandleThickness = resizeHandleThickness};
    (void) _decorationRequests.insert(window, request);
    applyDecoration(window, request);
}

bool WindowDecorationController::eventFilter(QObject *const watched, QEvent *const event) {
    if (event->type() == QEvent::Expose) {
        if (auto *const window = qobject_cast<QWindow *>(watched); window != nullptr && window->isExposed()) {
            if (const auto request = _decorationRequests.constFind(window); request != _decorationRequests.cend()) {
                applyDecoration(window, *request);
            }
        }
    } else if (event->type() == QEvent::PlatformSurface) {
        const auto *const surfaceEvent = static_cast<QPlatformSurfaceEvent *>(event);
        if (surfaceEvent->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
            (void) _waylandFrameMargins.remove(qobject_cast<QWindow *>(watched));
        }
    }
    return QObject::eventFilter(watched, event);
}

} // namespace KDC
