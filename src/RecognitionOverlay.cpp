#include "RecognitionOverlay.h"
#include "AdbBackend.h"
#include <QPainter>

#ifdef Q_OS_WIN
#include <qt_windows.h>

namespace {
QRect clientBounds(HWND window) {
    RECT rc{};
    POINT origin{};
    if (!GetClientRect(window, &rc) || !ClientToScreen(window, &origin)) return {};
    return QRect(origin.x, origin.y, rc.right, rc.bottom);
}

struct Viewport {
    QRect client;
    QSize resolution;
    QRect best;
};

BOOL CALLBACK findViewport(HWND child, LPARAM param) {
    auto& view = *reinterpret_cast<Viewport*>(param);
    if (!IsWindowVisible(child)) return TRUE;
    const QRect bounds = clientBounds(child);
    if (bounds.isEmpty() || !view.client.contains(bounds) || bounds.width() < view.client.width() / 3) return TRUE;
    const double ratio = double(bounds.width()) * view.resolution.height() / (bounds.height() * view.resolution.width());
    if (qAbs(ratio - 1.0) < 0.02 && bounds.width() > view.best.width()) view.best = bounds;
    return TRUE;
}
}

QRect playerViewport(quintptr window, QSize resolution) {
    const HWND player = reinterpret_cast<HWND>(window);
    Viewport view{clientBounds(player), resolution, {}};
    if (view.client.isEmpty()) return {};
    EnumChildWindows(player, findViewport, reinterpret_cast<LPARAM>(&view));
    if (view.best.isEmpty()) {
        view.best.setSize(resolution.scaled(view.client.size(), Qt::KeepAspectRatio));
        view.best.moveCenter(view.client.center());
    }
    return view.best;
}
#endif

RecognitionOverlay::RecognitionOverlay(AdbBackend* backend)
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowTransparentForInput |
                      Qt::WindowDoesNotAcceptFocus | Qt::NoDropShadowWindowHint), backend_(backend) {
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_QuitOnClose, false);
    timer_.setInterval(50);
    connect(&timer_, &QTimer::timeout, this, &RecognitionOverlay::followWindow);
}

void RecognitionOverlay::display(QSize resolution, QRect search, QRect hit) {
    resolution_ = resolution;
    search_ = search;
    hit_ = hit;
    if (resolution.isEmpty() || search.isEmpty()) {
        timer_.stop();
        hide();
        return;
    }
    if (!timer_.isActive()) timer_.start();
    followWindow();
    update();
}

void RecognitionOverlay::followWindow() {
#ifdef Q_OS_WIN
    const HWND player = reinterpret_cast<HWND>(backend_->playerWindow());
    DWORD pid = 0;
    if (!player || !IsWindowVisible(player) || IsIconic(player) ||
        !GetWindowThreadProcessId(player, &pid) || pid != backend_->targetPid()) {
        hide();
        return;
    }
    const QRect viewport = playerViewport(backend_->playerWindow(), resolution_);
    if (viewport.isEmpty()) { hide(); return; }
    const HWND overlay = reinterpret_cast<HWND>(winId());
    if (!isVisible()) show();
    // 앱플레이어 바로 위에만 그려 다른 프로그램을 가리지 않는다.
    HWND above = GetWindow(player, GW_HWNDPREV);
    const bool aligned = above == overlay;
    if (aligned && clientBounds(overlay) == viewport) return;
    SetWindowPos(overlay, aligned ? nullptr : above, viewport.x(), viewport.y(),
                 viewport.width(), viewport.height(), SWP_NOACTIVATE | (aligned ? SWP_NOZORDER : 0));
#endif
}

void RecognitionOverlay::paintEvent(QPaintEvent*) {
    if (resolution_.isEmpty()) return;
    QPainter painter(this);
    const double sx = double(width()) / resolution_.width();
    const double sy = double(height()) / resolution_.height();
    auto outline = [&](QRect region, QColor color) {
        if (region.isEmpty()) return;
        QRectF box(region.x() * sx, region.y() * sy, region.width() * sx, region.height() * sy);
        painter.setPen(QPen(color, 2));
        painter.drawRect(box.adjusted(1, 1, -1, -1));
    };
    outline(search_, QColor("#ffae24"));
    outline(hit_, QColor("#27e581"));
}
