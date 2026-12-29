#include "MacroRecorder.h"
#include "AdbBackend.h"
#include "Common.h"
#include "RecognitionOverlay.h"
#include <QKeySequence>
#include <QLineF>
#include <QElapsedTimer>
#include <QTimer>
#include <QThread>
#include <QSet>
#include <deque>

#ifdef Q_OS_WIN
#include <qt_windows.h>

namespace {
constexpr int captureSide = 80;
constexpr int searchSide = 100;
QRect centered(QPoint p, int side, QSize size) {
    return {qBound(0, p.x() - side / 2, size.width() - side),
            qBound(0, p.y() - side / 2, size.height() - side), side, side};
}

QPoint devicePoint(QPoint pos, QRect view, QSize size) {
    pos -= view.topLeft();
    return {qBound(0, pos.x() * size.width() / view.width(), size.width() - 1),
            qBound(0, pos.y() * size.height() / view.height(), size.height() - 1)};
}

// Only read the patch under the pointer. Returning from the mouse hook releases
// the original click, so the emulator cannot react before the copy completes.
QImage capturePatch(HWND player, QRect view, QRect crop, QSize size) {
    const qreal sx = double(view.width()) / size.width();
    const qreal sy = double(view.height()) / size.height();
    const QRect area = QRectF(crop.x()*sx, crop.y()*sy, crop.width()*sx, crop.height()*sy)
                           .toAlignedRect().translated(view.topLeft()).intersected(view);
    if (area.isEmpty()) return {};
    for (QPoint p : {area.topLeft(), area.topRight(), area.bottomLeft(), area.bottomRight()})
        if (GetAncestor(WindowFromPoint({p.x(), p.y()}), GA_ROOT) != player) return {};

    HDC screen = GetDC(nullptr);
    if (!screen) return {};
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = area.width();
    info.bmiHeader.biHeight = -area.height();
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    QImage image;
    if (mem && bitmap) {
        HGDIOBJ old = SelectObject(mem, bitmap);
        if (old && BitBlt(mem, 0, 0, area.width(), area.height(), screen, area.x(), area.y(), SRCCOPY)
            && GdiFlush()) {
            image = QImage(static_cast<uchar*>(pixels), area.width(), area.height(), QImage::Format_RGB32).copy();
        }
        if (old) SelectObject(mem, old);
    }
    if (bitmap) DeleteObject(bitmap);
    if (mem) DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return image.scaled(crop.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

MacroAction shortcut(int vk, bool extended) {
    int code = vk == VK_RETURN && extended ? 160 : AdbBackend::androidKeyForVirtualKey(vk);
    if (!code) return {};
    auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
    const bool ctrl = down(VK_CONTROL), alt = down(VK_MENU), shift = down(VK_SHIFT);
    Qt::KeyboardModifiers mods;
    if (ctrl) mods |= Qt::ControlModifier;
    if (alt) mods |= Qt::AltModifier;
    if (shift) mods |= Qt::ShiftModifier;
    for (const auto& key : keyboardKeyList()) {
        if (key.code != code) continue;
        QString label = key.qtKey
            ? QKeySequence(QKeyCombination(mods, Qt::Key(key.qtKey))).toString(QKeySequence::PortableText)
            : (ctrl ? KR("Ctrl+") : QString()) + (alt ? KR("Alt+") : QString())
              + (shift ? KR("Shift+") : QString()) + key.name;
        return {KR("keyevent"), {{"shortcut",label},{"shortcut_keycode",code},
            {"shortcut_ctrl",ctrl},{"shortcut_alt",alt},{"shortcut_shift",shift}}};
    }
    return {};
}
}

struct MacroRecorder::State {
    MacroRecorder& owner;
    AdbBackend& backend;
    QSize size;
    HWND player;
    DWORD pid;
    HHOOK mouseHook = nullptr, keyHook = nullptr;
    static inline State* active = nullptr;
    QTimer timer;
    std::unique_ptr<QThread> monitor;
    QString error;
    bool focused = false, rejected = false;
    QElapsedTimer clock;
    qint64 elapsed = 0, tick = 0, previousEnd = 0;
    int count = 0;
    struct Input {
        qint64 start = 0, end = -1;
        QPoint pos, desktop;
        QRect view, roi;
        QSize resolution;
        QImage image;
        MacroAction action;
        bool click = false;
    };
    std::deque<Input> pending;
    Input *mouse = nullptr, *key = nullptr;
    int held = 0;
    QSet<int> pressed;
    bool lastClick = false;
    QPoint lastDesktop, lastPos;
    qint64 lastStart = 0;

    State(MacroRecorder& owner, AdbBackend& backend, QSize size)
        : owner(owner), backend(backend), size(size),
          player(reinterpret_cast<HWND>(backend.playerWindow())), pid(backend.targetPid()) { clock.start(); }

    bool valid() const {
        DWORD current = 0;
        return player && GetWindowThreadProcessId(player, &current) && current == pid;
    }

    void finishKey() {
        if (!key) return;
        key->end = qMin(elapsed, key->start + 600000);
        key->action.params.insert("hold_ms", int(key->end - key->start));
        key = nullptr;
    }

    void finishMouse(QPoint desktop) {
        if (!mouse) return;
        auto& e = *mouse;
        mouse = nullptr;
        const QPoint a = e.pos, b = devicePoint(desktop, e.view, e.resolution);
        const int ms = int(qMin<qint64>(600000, elapsed - e.start));
        e.end = e.start + ms;
        if (QLineF(a,b).length() >= 5) {
            e.action = {KR("swipe"), {{"x1",a.x()},{"y1",a.y()},{"x2",b.x()},{"y2",b.y()},{"duration_ms",ms}}};
        } else if (ms >= 500) {
            e.action = {KR("hold"), {{"x",a.x()},{"y",a.y()},{"duration_ms",ms}}};
        } else {
            e.click = true;
            e.end = e.start;
            e.action = centered(a, captureSide, e.resolution).topLeft() + QPoint(captureSide / 2, captureSide / 2) == a
                ? MacroAction(KR("click_center")) : MacroAction(KR("click_xy"), {{"x",a.x()},{"y",a.y()}});
        }
    }

    void updateClock() {
        const qint64 now = clock.elapsed();
        // The first click can activate the player after the hook returns.
        if (focused || mouse) elapsed += now - tick;
        tick = now;
        const bool next = GetForegroundWindow() == player && valid() && !IsIconic(player);
        if (focused && !next) {
            finishKey();
            pressed.clear();
            if (mouse) finishMouse(mouse->desktop);
            lastClick = false;
        }
        focused = next;
    }

    static LRESULT CALLBACK onMouse(int n, WPARAM msg, LPARAM data) {
        if (n == HC_ACTION && active && (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP)) {
            auto& s = *active;
            const auto& m = *reinterpret_cast<MSLLHOOKSTRUCT*>(data);
            const QPoint pt(m.pt.x,m.pt.y);
            s.updateClock();
            if (msg == WM_LBUTTONUP) {
                if (s.rejected) { s.rejected = false; return 1; }
                s.finishMouse(pt);
            } else if (s.valid() && !s.mouse && GetAncestor(WindowFromPoint(m.pt), GA_ROOT) == s.player) {
                const QRect view = playerViewport(quintptr(s.player), s.size);
                if (view.contains(pt)) {
                    const QPoint pos = devicePoint(pt, view, s.size);
                    const QImage image = capturePatch(s.player, view, centered(pos, captureSide, s.size), s.size);
                    if (image.isNull()) {
                        s.rejected = true;
                        s.error = KR("클릭 전 캡처 실패. 앱플레이어 화면이 가려졌는지 확인하세요.");
                        return 1;
                    }
                    auto& e = s.pending.emplace_back();
                    s.mouse = &e;
                    e.start = s.elapsed;
                    e.pos = pos;
                    e.desktop = pt;
                    e.view = view;
                    e.resolution = s.size;
                    e.roi = centered(pos, searchSide, s.size);
                    e.image = image;
                }
            }
        }
        return CallNextHookEx(nullptr,n,msg,data);
    }

    static LRESULT CALLBACK onKey(int n, WPARAM msg, LPARAM data) {
        if (n == HC_ACTION && active) {
            auto& s = *active;
            s.updateClock();
            if (s.focused) {
                const auto& k = *reinterpret_cast<KBDLLHOOKSTRUCT*>(data);
                const int vk = int(k.vkCode);
                if (k.flags & LLKHF_UP) {
                    s.pressed.remove(vk);
                    if (vk == s.held) s.finishKey();
                } else if (!s.pressed.contains(vk)) {
                    s.pressed.insert(vk);
                    auto action = shortcut(vk, k.flags & LLKHF_EXTENDED);
                    if (action.type == KR("keyevent")) {
                        // Sequential playback cannot hold two ordinary keys at once.
                        s.finishKey();
                        s.key = &s.pending.emplace_back();
                        s.held = vk;
                        s.key->start = s.elapsed;
                        s.key->action = action;
                    }
                }
            }
        }
        return CallNextHookEx(nullptr,n,msg,data);
    }

    void flush() {
        while (!pending.empty() && pending.front().end >= 0) {
            auto e = std::move(pending.front());
            pending.pop_front();
            const QPoint diff = e.desktop - lastDesktop;
            const bool twice = lastClick && e.click && e.start - lastStart <= GetDoubleClickTime()
                && qAbs(diff.x()) <= GetSystemMetrics(SM_CXDOUBLECLK)/2
                && qAbs(diff.y()) <= GetSystemMetrics(SM_CYDOUBLECLK)/2;
            if (twice) {
                e.image = {};
                if (e.pos != lastPos)
                    e.action = {KR("click_xy"), {{"x",e.pos.x()},{"y",e.pos.y()}}};
            }
            if (!count || !e.image.isNull()) ++count;
            lastClick = e.click && !twice;
            lastDesktop = e.desktop;
            lastPos = e.pos;
            lastStart = e.start;
            const int wait = int(qBound(0LL, e.start - previousEnd, 600000LL));
            previousEnd = qMax(previousEnd,e.end);
            emit owner.recorded(e.action,wait,e.image,e.roi,e.resolution.isValid() ? e.resolution : size);
        }
    }

    void detach() {
        timer.stop();
        if (mouseHook) UnhookWindowsHookEx(mouseHook);
        if (keyHook) UnhookWindowsHookEx(keyHook);
        mouseHook = keyHook = nullptr;
        if (active == this) active = nullptr;
        if (monitor) {
            monitor->requestInterruption();
            monitor->wait();
            monitor.reset();
        }
    }
    ~State() { detach(); }
};

MacroRecorder::MacroRecorder(AdbBackend& backend, QSize resolution)
    : state(std::make_unique<State>(*this,backend,resolution)) {}

bool MacroRecorder::start() {
    auto& s = *state;
    if (State::active || !s.valid() || s.size.width() < searchSide || s.size.height() < searchSide) return false;
    State::active = &s;
    s.mouseHook = SetWindowsHookExW(WH_MOUSE_LL, State::onMouse, GetModuleHandleW(nullptr), 0);
    s.keyHook = SetWindowsHookExW(WH_KEYBOARD_LL, State::onKey, GetModuleHandleW(nullptr), 0);
    if (!s.mouseHook || !s.keyHook) { s.detach(); return false; }
    connect(&s.timer,&QTimer::timeout,this,[this,&s] {
        s.updateClock();
        s.flush();
        if (!s.valid()) s.error = KR("앱플레이어 창이 닫혔습니다.");
        if (!s.error.isEmpty()) {
            s.timer.stop();
            emit failed(s.error);
            return;
        }
        emit status(KR("%1 %2초 · %3개").arg(s.focused ? KR("기록 중") : KR("포커스 대기"))
                    .arg(s.elapsed/1000).arg(s.count));
    });
    s.timer.start(50);
    s.monitor.reset(QThread::create([this,&s] {
        auto* thread = QThread::currentThread();
        QByteArray original;
        try {
            while (!thread->isInterruptionRequested()) {
                const auto display = s.backend.displayState();
                if (display.isEmpty()) throw AdbError(KR("ADB 응답 없음"));
                if (display != original) {
                    // Android reports the natural orientation in wm size. Use the
                    // actual frame dimensions after a rotation or size change.
                    QSize resolution;
                    try {
                        const auto frame = s.backend.screencap();
                        resolution = QSize(frame.cols, frame.rows);
                    } catch (const std::exception&) {
                        // A frame may be unavailable during rotation. Retry on the next poll.
                    }
                    if (resolution.width() >= searchSide && resolution.height() >= searchSide) {
                        QMetaObject::invokeMethod(this, [&s, resolution] {
                            if (s.size != resolution) {
                                s.size = resolution;
                                s.lastClick = false;
                            }
                        }, Qt::QueuedConnection);
                        original = display;
                    }
                }
                for (int i=0; i<8 && !thread->isInterruptionRequested(); ++i) QThread::msleep(100);
            }
        } catch (const std::exception&) {
            if (!thread->isInterruptionRequested()) emit failed(KR("ADB 연결이 끊어졌습니다."));
        }
    }));
    s.monitor->start();
    return true;
}

void MacroRecorder::stop() {
    auto& s = *state;
    s.updateClock();
    s.finishKey();
    if (s.mouse) s.finishMouse(s.mouse->desktop);
    s.detach();
    s.flush();
}
#else
struct MacroRecorder::State {};
MacroRecorder::MacroRecorder(AdbBackend&, QSize) {}
bool MacroRecorder::start() { return false; }
void MacroRecorder::stop() {}
#endif
MacroRecorder::~MacroRecorder() = default;
