#include "AdbBackend.h"

#include "Common.h"
#include "ImageIO.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFile>
#include <QSettings>
#include <QMap>
#include <QMutexLocker>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QTcpSocket>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <QThread>
#include <QtEndian>
#include <vector>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <tlhelp32.h>
#include <iphlpapi.h>
#endif

namespace {

const QStringList kPlayerOrder = {QStringLiteral("auto"), QStringLiteral("mumu"), QStringLiteral("ldplayer"),
                                  QStringLiteral("bluestacks"), QStringLiteral("nox"), QStringLiteral("memu"),
                                  QStringLiteral("custom")};

QString labelFor(const QString& key) {
    if (key == QLatin1String("auto")) return KR("자동 검색");
    if (key == QLatin1String("mumu")) return QStringLiteral("MuMu");
    if (key == QLatin1String("ldplayer")) return QStringLiteral("LDPlayer");
    if (key == QLatin1String("bluestacks")) return QStringLiteral("BlueStacks");
    if (key == QLatin1String("nox")) return QStringLiteral("Nox");
    if (key == QLatin1String("memu")) return QStringLiteral("MEmu");
    if (key == QLatin1String("custom")) return KR("기타 / 직접 입력");
    return key;
}

QStringList endpointsFor(const QString& key) {
    if (key == QLatin1String("mumu")) return {QStringLiteral("127.0.0.1:16384"), QStringLiteral("127.0.0.1:16416")};
    if (key == QLatin1String("ldplayer") || key == QLatin1String("bluestacks"))
        return {QStringLiteral("127.0.0.1:5555"), QStringLiteral("127.0.0.1:5557"), QStringLiteral("emulator-5554")};
    if (key == QLatin1String("nox")) return {QStringLiteral("127.0.0.1:62001"), QStringLiteral("127.0.0.1:62025")};
    if (key == QLatin1String("memu")) return {QStringLiteral("127.0.0.1:21503"), QStringLiteral("127.0.0.1:21513")};
    if (key == QLatin1String("custom")) return {};
    // auto
    return {QStringLiteral("127.0.0.1:16384"), QStringLiteral("127.0.0.1:16416"), QStringLiteral("127.0.0.1:5555"),
            QStringLiteral("127.0.0.1:5557"),  QStringLiteral("emulator-5554"),   QStringLiteral("127.0.0.1:62001"),
            QStringLiteral("127.0.0.1:62025"), QStringLiteral("127.0.0.1:21503"), QStringLiteral("127.0.0.1:21513")};
}

QString normPath(const QString& p) {
    return QDir::toNativeSeparators(QFileInfo(p).absoluteFilePath()).toLower();
}

// ---------------------------------------------------------------- ADB 소켓 프로토콜
void checkInterrupted() {
    if (QThread::currentThread()->isInterruptionRequested()) throw AdbError(KR("ADB 작업 취소"));
}

cv::Mat decodeRaw(QByteArray data) {
    if (data.size() < 12) return {};
    const auto w = qFromLittleEndian<quint32>(data.constData());
    const auto h = qFromLittleEndian<quint32>(data.constData() + 4);
    const auto format = qFromLittleEndian<quint32>(data.constData() + 8);
    if (!w || !h || w > 32768 || h > 32768 || (format != 1 && format != 2 && format != 5)) return {};
    const qint64 header = data.size() - qint64(w) * h * 4;
    if (header != 12 && header != 16) return {};
    cv::Mat pixels(h, w, CV_8UC4, data.data() + header);
    cv::Mat bgr;
    cv::cvtColor(pixels, bgr, format == 5 ? cv::COLOR_BGRA2BGR : cv::COLOR_RGBA2BGR);
    return bgr;
}

class AdbConn {
public:
    AdbConn(const QString& host, int port) {
        checkInterrupted();
        sock.connectToHost(host, static_cast<quint16>(port));
        if (!sock.waitForConnected(3000)) connected = false;
    }
    bool connected = true;
    QTcpSocket sock;

    QByteArray readExact(int n, int timeoutMs = 10000) {
        QByteArray buf;
        QElapsedTimer t;
        t.start();
        while (buf.size() < n) {
            checkInterrupted();
            if (sock.bytesAvailable() == 0) {
                const int remain = timeoutMs - static_cast<int>(t.elapsed());
                if (remain <= 0) throw AdbError(KR("ADB 응답 시간이 초과되었습니다."));
                if (!sock.waitForReadyRead(qMin(100, remain)) && !sock.bytesAvailable()) {
                    if (sock.state() == QAbstractSocket::ConnectedState && sock.error() == QAbstractSocket::SocketTimeoutError) continue;
                    throw AdbError(KR("ADB 서버 응답이 없거나 연결이 끊어졌습니다."));
                }
            }
            buf += sock.read(n - buf.size());
        }
        return buf;
    }

    void sendRequest(const QString& cmd) {
        checkInterrupted();
        const QByteArray req = cmd.toUtf8();
        const QByteArray head = QByteArray::number(req.size(), 16).rightJustified(4, '0');
        sock.write(head + req);
        QElapsedTimer timer;
        timer.start();
        while (sock.bytesToWrite() > 0) {
            checkInterrupted();
            if (!sock.waitForBytesWritten(100) &&
                (sock.error() != QAbstractSocket::SocketTimeoutError || timer.elapsed() >= 5000))
                throw AdbError(KR("ADB 서버로 요청을 보내지 못했습니다."));
        }
    }

    void readStatus() {
        const QByteArray status = readExact(4, 10000);
        if (status == "OKAY") return;
        if (status == "FAIL") {
            bool ok = false;
            const int len = readExact(4, 5000).toInt(&ok, 16);
            const QByteArray msg = ok && len > 0 ? readExact(len, 5000) : QByteArray();
            throw AdbError(QString::fromUtf8(msg));
        }
        throw AdbError(KR("알 수 없는 ADB 응답입니다."));
    }

    QByteArray readLengthPrefixed() {
        bool ok = false;
        const int len = readExact(4, 10000).toInt(&ok, 16);
        if (!ok || len <= 0) return QByteArray();
        return readExact(len, 10000);
    }

    QByteArray readUntilClose(int timeoutMs) {
        QByteArray all;
        QElapsedTimer t;
        t.start();
        for (;;) {
            checkInterrupted();
            if (sock.bytesAvailable() > 0) {
                all += sock.readAll();
                continue;
            }
            if (sock.state() != QAbstractSocket::ConnectedState) break;
            const int remain = timeoutMs - static_cast<int>(t.elapsed());
            if (remain <= 0) throw AdbError(KR("ADB 응답 시간이 초과되었습니다."));
            if (!sock.waitForReadyRead(qMin(100, remain))) {
                if (sock.error() == QAbstractSocket::SocketTimeoutError) continue;
                if (sock.bytesAvailable() > 0) continue;
                if (sock.state() != QAbstractSocket::ConnectedState) break;
                throw AdbError(KR("ADB 응답 시간이 초과되었습니다."));
            }
        }
        all += sock.readAll();
        return all;
    }
};

}  // namespace

// ================================================================ AdbBackend
QList<QPair<QString, QString>> AdbBackend::playerChoices() {
    QList<QPair<QString, QString>> out;
    for (const QString& k : kPlayerOrder) out.append({k, labelFor(k)});
    return out;
}

QString AdbBackend::playerLabel(const QString& key) { return labelFor(key); }
bool AdbBackend::isKnownPlayer(const QString& key) { return kPlayerOrder.contains(key); }

QStringList AdbBackend::suggestedEndpoints(const QString& playerKey) {
    const QString key = isKnownPlayer(playerKey) ? playerKey : QStringLiteral("auto");
    QStringList out;
    for (const QString& e : endpointsFor(key))
        if (!out.contains(e)) out << e;
    return out;
}

AdbBackend::AdbBackend(const QString& adbPathArg, const QString& host, int port) : host_(host), port_(port) {
    if (!adbPathArg.isEmpty()) manualAdbPath = QFileInfo(adbPathArg).absoluteFilePath();
    resolveAdbPath();
}

// ---------------------------------------------------------------- ADB 탐색
void AdbBackend::setPlayer(const QString& key) {
    playerKey = isKnownPlayer(key) ? key : QStringLiteral("auto");
    if (adbPath.isEmpty() || !QFileInfo::exists(adbPath)) resolveAdbPath();
}

void AdbBackend::setManualAdbPath(const QString& pathIn) {
    QString path = pathIn.trimmed();
    if (path.startsWith(QLatin1Char('"'))) path.remove(0, 1);
    if (path.endsWith(QLatin1Char('"'))) path.chop(1);
    if (!path.isEmpty()) {
        const QString full = QFileInfo(path).absoluteFilePath();
        if (!QFileInfo(full).isFile()) throw AdbError(KR("ADB 실행 파일을 찾을 수 없습니다:\n") + full);
        manualAdbPath = full;
        adbPath = full;
        adbSource = KR("직접 지정");
    } else {
        manualAdbPath.clear();
        resolveAdbPath(true);
    }
    QMutexLocker lock(&mutex_);
    serverStarted_ = false;
    serial_.clear();
}

QStringList AdbBackend::bundledAdbCandidates() const {
    const QDir root(QCoreApplication::applicationDirPath());
    const QStringList rel = {QStringLiteral("tools/adb/adb.exe"), QStringLiteral("tools/platform-tools/adb.exe"),
                             QStringLiteral("adb/adb.exe"), QStringLiteral("adb.exe")};
    QStringList out;
    for (const QString& r : rel) {
        const QString p = root.filePath(r);
        if (QFileInfo(p).isFile()) out << p;
    }
    return out;
}

QList<QPair<QString, QString>> AdbBackend::findAdbCandidates() const {
    QList<QPair<QString, QString>> result;
    QSet<QString> seen;
    auto add = [&](const QString& path, const QString& source) {
        if (path.isEmpty()) return;
        const QFileInfo fi(path);
        if (!fi.isFile()) return;
        const QString full = fi.canonicalFilePath().isEmpty() ? fi.absoluteFilePath() : fi.canonicalFilePath();
        const QString norm = normPath(full);
        if (seen.contains(norm)) return;
        seen.insert(norm);
        result.append({QDir::toNativeSeparators(full), source});
    };

    if (!manualAdbPath.isEmpty()) add(manualAdbPath, KR("직접 지정"));
    for (const QString& p : bundledAdbCandidates()) add(p, KR("프로그램에 포함"));
    QString pathAdb = QStandardPaths::findExecutable(QStringLiteral("adb"));
    if (pathAdb.isEmpty()) pathAdb = QStandardPaths::findExecutable(QStringLiteral("adb.exe"));
    if (!pathAdb.isEmpty()) add(pathAdb, QStringLiteral("PATH"));
    return result;
}

QString AdbBackend::resolveAdbPath(bool force) {
    if (!manualAdbPath.isEmpty() && QFileInfo(manualAdbPath).isFile()) {
        adbPath = manualAdbPath;
        adbSource = KR("직접 지정");
        return adbPath;
    }
    if (!force && !adbPath.isEmpty() && QFileInfo(adbPath).isFile()) return adbPath;

    const QStringList bundled = bundledAdbCandidates();
    if (!bundled.isEmpty()) {
        const QFileInfo fi(bundled.first());
        adbPath = QDir::toNativeSeparators(fi.canonicalFilePath().isEmpty() ? fi.absoluteFilePath() : fi.canonicalFilePath());
        adbSource = KR("프로그램에 포함");
        return adbPath;
    }

    QString pathAdb = QStandardPaths::findExecutable(QStringLiteral("adb"));
    if (pathAdb.isEmpty()) pathAdb = QStandardPaths::findExecutable(QStringLiteral("adb.exe"));
    if (!pathAdb.isEmpty() && QFileInfo(pathAdb).isFile()) {
        const QFileInfo fi(pathAdb);
        adbPath = QDir::toNativeSeparators(fi.canonicalFilePath().isEmpty() ? fi.absoluteFilePath() : fi.canonicalFilePath());
        adbSource = QStringLiteral("PATH");
        return adbPath;
    }

    adbPath.clear();
    adbSource = KR("찾지 못함");
    return adbPath;
}

QString AdbBackend::adbStatus() const {
    if (!adbPath.isEmpty()) return adbSource + QStringLiteral(": ") + adbPath;
    return KR("ADB를 찾지 못함");
}

// ---------------------------------------------------------------- 서버 / 통신
void AdbBackend::startServer() {
    checkInterrupted();
    const QString path = resolveAdbPath();
    if (path.isEmpty()) {
        throw AdbError(KR("adb.exe를 찾지 못했습니다.\n\n"
                          "[앱플레이어 설정]에서 adb.exe를 직접 지정하거나 PATH에 등록하세요.\n"
                          "프로그램 폴더의 tools\\adb\\adb.exe가 있으면 자동으로 사용합니다."));
    }
    QProcess proc;
#ifdef Q_OS_WIN
    proc.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) { args->flags |= CREATE_NO_WINDOW; });
#endif
    proc.start(path, {QStringLiteral("start-server")});
    QElapsedTimer timer;
    timer.start();
    while (!proc.waitForFinished(100) && proc.state() != QProcess::NotRunning) {
        if (QThread::currentThread()->isInterruptionRequested() || timer.elapsed() >= 15000) {
            proc.kill();
            proc.waitForFinished();
            checkInterrupted();
            throw AdbError(KR("ADB 서버 시작 시간이 초과되었습니다."));
        }
    }
    if (proc.error() == QProcess::FailedToStart || proc.exitCode() != 0)
        throw AdbError(KR("ADB 서버를 시작하지 못했습니다."));
    QMutexLocker lock(&mutex_);
    serverStarted_ = true;
}

QByteArray AdbBackend::hostQuery(const QString& command) {
    auto attempt = [&]() -> QByteArray {
        AdbConn conn(host_, port_);
        if (!conn.connected) throw AdbError(KR("ADB 서버에 연결할 수 없습니다."));
        conn.sendRequest(command);
        conn.readStatus();
        return conn.readLengthPrefixed();
    };
    bool started;
    {
        QMutexLocker lock(&mutex_);
        started = serverStarted_;
    }
    if (!started) startServer();
    try {
        return attempt();
    } catch (const AdbError&) {
        startServer();   // 서버가 죽었을 수 있으므로 한 번 더 시도
        return attempt();
    }
}

QByteArray AdbBackend::deviceExec(const QString& kind, const QString& command, int timeoutMs) {
    QString serial;
    {
        QMutexLocker lock(&mutex_);
        serial = serial_;
    }
    if (serial.isEmpty()) throw AdbError(KR("연결된 ADB 디바이스가 없습니다."));
    AdbConn conn(host_, port_);
    if (!conn.connected) throw AdbError(KR("ADB 서버에 연결할 수 없습니다."));
    conn.sendRequest(QStringLiteral("host:transport:") + serial);
    conn.readStatus();
    conn.sendRequest(kind + QLatin1Char(':') + command);
    conn.readStatus();
    return conn.readUntilClose(timeoutMs);
}

void AdbBackend::shell(const QString& command) { deviceExec(QStringLiteral("shell"), command, 15000); }

QStringList AdbBackend::listDevices() {
    const QString text = QString::fromUtf8(hostQuery(QStringLiteral("host:devices")));
    QStringList out;
    for (const QString& line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const QStringList parts = line.trimmed().split(QLatin1Char('\t'), Qt::SkipEmptyParts);
        if (parts.size() >= 2 && parts[1].trimmed() == QLatin1String("device")) {
            out << parts.first().trimmed();
        }
    }
    return out;
}

quintptr AdbBackend::playerWindow() const {
    QMutexLocker lock(&mutex_);
    return targetHwnd_;
}

QString AdbBackend::autoConnect() {
    disconnectDevice();
    const QStringList online = listDevices();
    QStringList candidates;
    for (const QString& address : online + activeEndpoints("auto") + suggestedEndpoints("auto")) {
        if (address.startsWith("emulator-") || address.startsWith("127.0.0.1:") || address.startsWith("localhost:"))
            candidates.append(address);
    }
    candidates.removeDuplicates();
    for (const QString& address : candidates) {
        checkInterrupted();
        try {
            return online.contains(address) ? useDevice(address) : connectDevice(address);
        } catch (const AdbError&) {
            disconnectDevice();
            checkInterrupted();
        }
    }
    throw AdbError(KR("화면 캡처가 가능한 앱플레이어를 찾지 못했습니다. 앱플레이어의 ADB 설정을 확인하세요."));
}

QString AdbBackend::connectDevice(const QString& endpointIn) {
    disconnectDevice();
    QString endpoint = endpointIn.trimmed();
    if (endpoint.isEmpty()) throw AdbError(KR("연결할 디바이스 주소를 입력하세요."));
    const QStringList online = listDevices();
    if (online.contains(endpoint)) return useDevice(endpoint);

    // ADB에 등록된 시리얼과 로컬 TCP 주소는 같은 인스턴스를 가리킬 수 있다.
    if (endpoint.startsWith("localhost:", Qt::CaseInsensitive)) endpoint.replace(0, 9, "127.0.0.1");
    if (endpoint.startsWith("emulator-") && endpoint.mid(9).toUShort() > 0)
        endpoint = QStringLiteral("127.0.0.1:%1").arg(endpoint.mid(9).toInt() + 1);
    if (endpoint.toUShort() > 0) endpoint.prepend("127.0.0.1:");
    const bool local = endpoint.startsWith("127.0.0.1:");
    const int port = endpoint.section(':', -1).toUShort();
    const QString alias = QStringLiteral("emulator-%1").arg(port - 1);
    const QString localhost = QStringLiteral("localhost:%1").arg(port);
    auto resolve = [&](const QStringList& devices) -> QString {
        if (devices.contains(endpoint)) return endpoint;
        if (local && devices.contains(localhost)) return localhost;
        if (local && devices.contains(alias)) return alias;
        return {};
    };
    if (const auto serial = resolve(online); !serial.isEmpty()) return useDevice(serial);
    if (!port || !endpoint.contains(':')) throw AdbError(KR("ADB 디바이스를 찾지 못했습니다: ") + endpoint);

    // 다른 인스턴스가 사용하는 ADB 세션은 끊지 않는다.
    const QString reply = QString::fromUtf8(hostQuery("host:connect:" + endpoint)).trimmed();
    for (int attempt = 0; attempt < 12; ++attempt) {
        checkInterrupted();
        if (const auto serial = resolve(listDevices()); !serial.isEmpty()) return useDevice(serial);
        if (!reply.contains("connected to", Qt::CaseInsensitive)) break;
        QThread::msleep(100);
    }
    throw AdbError(KR("ADB 디바이스 연결 실패: ") + endpoint + "\n" + reply);
}

QString AdbBackend::useDevice(const QString& serial) {
    {
        QMutexLocker lock(&mutex_);
        serial_ = serial;
    }
    captureMode_ = CaptureMode::ProbePng;
    try {
        screencap();
        detectPlayerProcess(serial);
    } catch (...) {
        disconnectDevice();
        throw;
    }
    return serial;
}

void AdbBackend::disconnectDevice() {
    QMutexLocker lock(&mutex_);
    serial_.clear();
    targetProcessName_.clear();
    targetPid_ = 0;
    targetWindowTitle_.clear();
    targetHwnd_ = 0;
}

bool AdbBackend::hasDevice() const {
    QMutexLocker lock(&mutex_);
    return !serial_.isEmpty();
}

QString AdbBackend::deviceSerial() const {
    QMutexLocker lock(&mutex_);
    return serial_;
}

QString AdbBackend::targetProcessName() const {
    QMutexLocker lock(&mutex_);
    return targetProcessName_;
}

quint32 AdbBackend::targetPid() const {
    QMutexLocker lock(&mutex_);
    return targetPid_;
}

QString AdbBackend::targetWindowTitle() const {
    QMutexLocker lock(&mutex_);
    return targetWindowTitle_;
}

cv::Mat AdbBackend::screencap() {
    // 연결 검증과 다음 캡처에서 전송 및 디코딩 시간을 비교한다.
    QElapsedTimer timer;
    timer.start();
    if (captureMode_ == CaptureMode::Raw || captureMode_ == CaptureMode::ProbeRaw) {
        try {
            cv::Mat frame = decodeRaw(deviceExec(QStringLiteral("exec"), QStringLiteral("screencap"), 15000));
            if (!frame.empty()) {
                if (captureMode_ == CaptureMode::ProbeRaw)
                    captureMode_ = timer.nsecsElapsed() < pngTimeNs_ ? CaptureMode::Raw : CaptureMode::Png;
                return frame;
            }
        } catch (const AdbError&) {
            checkInterrupted();
        }
        captureMode_ = CaptureMode::Png;
    }
    QByteArray raw = deviceExec(QStringLiteral("exec"), QStringLiteral("screencap -p"), 15000);
    if (raw.isEmpty()) throw AdbError(KR("화면 캡처 데이터를 받지 못했습니다."));
    cv::Mat image = cv::imdecode(cv::Mat(1, int(raw.size()), CV_8U, raw.data()), cv::IMREAD_COLOR);
    if (captureMode_ == CaptureMode::ProbePng) {
        pngTimeNs_ = timer.nsecsElapsed();
        captureMode_ = CaptureMode::ProbeRaw;
    }
    if (image.empty()) throw AdbError(KR("화면 캡처 디코딩에 실패했습니다."));
    return image;
}

void AdbBackend::tap(int x, int y) { shell(QStringLiteral("input tap %1 %2").arg(x).arg(y)); }

void AdbBackend::hold(int x, int y, int durationMs) {
    shell(QStringLiteral("input swipe %1 %2 %1 %2 %3").arg(x).arg(y).arg(qMax(1, durationMs)));
}

void AdbBackend::swipe(int x1, int y1, int x2, int y2, int durationMs) {
    shell(QStringLiteral("input swipe %1 %2 %3 %4 %5").arg(x1).arg(y1).arg(x2).arg(y2).arg(qMax(1, durationMs)));
}

void AdbBackend::keyevent(int keycode) { shell(QStringLiteral("input keyevent %1").arg(keycode)); }

bool AdbBackend::keyCombination(const QList<int>& keycodes) {
    QStringList args;
    for (int code : keycodes) args << QString::number(code);
    const QString out = QString::fromUtf8(deviceExec(QStringLiteral("shell"), QStringLiteral("input keycombination ") + args.join(QLatin1Char(' ')), 15000));
    // 지원하지 않는 안드로이드에서는 "Unknown command" / usage 안내가 출력된다
    return !(out.contains(QLatin1String("Unknown command")) || out.contains(QLatin1String("Error")) || out.contains(QLatin1String("Usage")));
}

#ifdef Q_OS_WIN
namespace {

    WORD androidKeyToVk(int code) {
        if (code >= 29 && code <= 54) return static_cast<WORD>('A' + (code - 29));      // A-Z
        if (code >= 7 && code <= 16) return static_cast<WORD>('0' + (code - 7));        // 0-9
        if (code >= 131 && code <= 142) return static_cast<WORD>(VK_F1 + (code - 131)); // F1-F12
        if (code >= 144 && code <= 153) return static_cast<WORD>(VK_NUMPAD0 + (code - 144));
        switch (code) {
        case 66: return VK_RETURN;
        case 62: return VK_SPACE;
        case 61: return VK_TAB;
        case 67: return VK_BACK;
        case 112: return VK_DELETE;
        case 111: return VK_ESCAPE;
        case 124: return VK_INSERT;
        case 122: return VK_HOME;
        case 123: return VK_END;
        case 92: return VK_PRIOR;
        case 93: return VK_NEXT;
        case 19: return VK_UP;
        case 20: return VK_DOWN;
        case 21: return VK_LEFT;
        case 22: return VK_RIGHT;
        case 68: return VK_OEM_3;      // `
        case 69: return VK_OEM_MINUS;  // -
        case 70: return VK_OEM_PLUS;   // =
        case 71: return VK_OEM_4;      // [
        case 72: return VK_OEM_6;      // ]
        case 73: return VK_OEM_5;      // backslash
        case 74: return VK_OEM_1;      // semicolon
        case 75: return VK_OEM_7;      // '
        case 55: return VK_OEM_COMMA;  // ,
        case 56: return VK_OEM_PERIOD; // .
        case 76: return VK_OEM_2;      // /
        case 115: return VK_CAPITAL;
        case 116: return VK_SCROLL;
        case 120: return VK_SNAPSHOT;
        case 121: return VK_PAUSE;
        case 143: return VK_NUMLOCK;
        case 154: return VK_DIVIDE;
        case 155: return VK_MULTIPLY;
        case 156: return VK_SUBTRACT;
        case 157: return VK_ADD;
        case 158: return VK_DECIMAL;
        case 160: return VK_RETURN;
        default: return 0;
        }
    }

    bool isExtendedVk(WORD vk) {
        switch (vk) {
        case VK_RMENU: case VK_RCONTROL:
        case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END:
        case VK_PRIOR: case VK_NEXT: case VK_LEFT: case VK_UP:
        case VK_RIGHT: case VK_DOWN: case VK_DIVIDE: case VK_NUMLOCK:
            return true;
        default:
            return false;
        }
    }

    QStringList playerProcessNames(const QString& playerKey) {
        if (playerKey == QLatin1String("bluestacks")) return { QStringLiteral("HD-Player.exe"), QStringLiteral("Bluestacks.exe") };
        if (playerKey == QLatin1String("ldplayer")) return { QStringLiteral("dnplayer.exe") };
        if (playerKey == QLatin1String("mumu")) return {
            QStringLiteral("MuMuPlayer.exe"), QStringLiteral("MuMuPlayer12.exe"),
            QStringLiteral("MuMuNxDevice.exe"), QStringLiteral("MuMuNxMain.exe"),
            QStringLiteral("NemuPlayer.exe")
        };
        if (playerKey == QLatin1String("nox")) return { QStringLiteral("Nox.exe") };
        if (playerKey == QLatin1String("memu")) return { QStringLiteral("MEmu.exe") };
        return {
            QStringLiteral("HD-Player.exe"), QStringLiteral("Bluestacks.exe"),
            QStringLiteral("dnplayer.exe"),
            QStringLiteral("MuMuPlayer.exe"), QStringLiteral("MuMuPlayer12.exe"),
            QStringLiteral("MuMuNxDevice.exe"), QStringLiteral("MuMuNxMain.exe"),
            QStringLiteral("NemuPlayer.exe"),
            QStringLiteral("Nox.exe"), QStringLiteral("MEmu.exe")
        };
    }

    int parseEndpointPort(const QString& endpoint) {
        const QString ep = endpoint.trimmed();
        if (ep.startsWith(QLatin1String("emulator-"))) {
            bool ok = false;
            const int base = ep.mid(9).toInt(&ok);
            return ok ? base + 1 : 0;   // emulator-5554 -> ADB port 5555
        }
        const int idx = ep.lastIndexOf(QLatin1Char(':'));
        if (idx >= 0) {
            bool ok = false;
            const int port = ep.mid(idx + 1).toInt(&ok);
            return ok ? port : 0;
        }
        return 0;
    }

    struct ProcInfo {
        DWORD pid = 0;
        DWORD parentPid = 0;
        QString exeName;
    };

    QHash<DWORD, ProcInfo> snapshotProcesses() {
        QHash<DWORD, ProcInfo> map;
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) return map;
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                ProcInfo info;
                info.pid = pe.th32ProcessID;
                info.parentPid = pe.th32ParentProcessID;
                info.exeName = QString::fromWCharArray(pe.szExeFile);
                map.insert(info.pid, info);
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
        return map;
    }

    QMap<int, DWORD> listeningPorts() {
        QMap<int, DWORD> pids;
        using GetExtTcpTableFn = DWORD(WINAPI*)(PVOID, PDWORD, BOOL, ULONG, TCP_TABLE_CLASS, ULONG);
        HMODULE mod = LoadLibraryW(L"iphlpapi.dll");
        if (!mod) return pids;
        auto fn = reinterpret_cast<GetExtTcpTableFn>(GetProcAddress(mod, "GetExtendedTcpTable"));
        if (!fn) {
            FreeLibrary(mod);
            return pids;
        }

        DWORD size = 0;
        if (fn(nullptr, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) == ERROR_INSUFFICIENT_BUFFER && size > 0) {
            std::vector<BYTE> buf(size);
            if (fn(buf.data(), &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) == NO_ERROR) {
                auto* table = reinterpret_cast<MIB_TCPTABLE_OWNER_PID*>(buf.data());
                for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                    const auto& row = table->table[i];
                    const int localPort = ntohs(static_cast<u_short>(row.dwLocalPort));
                    if (row.dwState == MIB_TCP_STATE_LISTEN && row.dwOwningPid &&
                        (row.dwLocalAddr == 0 || ntohl(row.dwLocalAddr) == INADDR_LOOPBACK))
                        pids.insert(localPort, row.dwOwningPid);
                }
            }
        }
        FreeLibrary(mod);
        return pids;
    }

    HWND findLargestWindowForPids(const QSet<DWORD>& pids) {
        if (pids.isEmpty()) return nullptr;
        struct SearchCtx {
            const QSet<DWORD>* pids;
            HWND best = nullptr;
            LONG bestArea = 0;
        } ctx{ &pids };

        EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
            auto* c = reinterpret_cast<SearchCtx*>(lp);
            if (!IsWindowVisible(hwnd)) return TRUE;
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            if (!c->pids->contains(pid)) return TRUE;
            RECT rc{};
            if (GetWindowRect(hwnd, &rc)) {
                const LONG w = rc.right - rc.left;
                const LONG h = rc.bottom - rc.top;
                if (w < 200 || h < 200) return TRUE;
                const LONG area = w * h;
                if (area > c->bestArea) {
                    c->bestArea = area;
                    c->best = hwnd;
                }
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&ctx));

        return ctx.best;
    }

    QString windowTitleOf(HWND hwnd) {
        if (!hwnd || !IsWindow(hwnd)) return QString();
        const int len = GetWindowTextLengthW(hwnd);
        if (len <= 0) return QString();
        std::vector<wchar_t> buf(static_cast<size_t>(len) + 1, L'\0');
        GetWindowTextW(hwnd, buf.data(), len + 1);
        return QString::fromWCharArray(buf.data()).trimmed();
    }

    HWND findPlayerWindowByNameList(const QHash<DWORD, ProcInfo>& procs, const QStringList& targets) {
        QSet<DWORD> targetPids;
        for (auto it = procs.constBegin(); it != procs.constEnd(); ++it) {
            for (const QString& t : targets) {
                if (it.value().exeName.compare(t, Qt::CaseInsensitive) == 0) {
                    targetPids.insert(it.key());
                    break;
                }
            }
        }
        return findLargestWindowForPids(targetPids);
    }

    HWND findPlayerWindow(const QString& playerKey, const QString& targetProcName, DWORD targetPid, HWND cachedHwnd) {
        if (cachedHwnd && IsWindow(cachedHwnd) && IsWindowVisible(cachedHwnd)) {
            DWORD wpid = 0;
            GetWindowThreadProcessId(cachedHwnd, &wpid);
            if (targetPid == 0 || wpid == targetPid) return cachedHwnd;
        }
        if (targetPid != 0) {
            HWND h = findLargestWindowForPids(QSet<DWORD>{targetPid});
            if (h) return h;
        }
        const QHash<DWORD, ProcInfo> procs = snapshotProcesses();
        if (!targetProcName.isEmpty()) {
            HWND h = findPlayerWindowByNameList(procs, QStringList{targetProcName});
            if (h) return h;
        }
        HWND h = findPlayerWindowByNameList(procs, playerProcessNames(playerKey));
        if (!h && playerKey != QLatin1String("auto")) {
            h = findPlayerWindowByNameList(procs, playerProcessNames(QStringLiteral("auto")));
        }
        return h;
    }

    bool sendScanKeyInput(WORD vk, bool up) {
        INPUT in{};
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = 0;
        in.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
        if (in.ki.wScan == 0) return false;
        in.ki.dwFlags = KEYEVENTF_SCANCODE
                      | (isExtendedVk(vk) ? KEYEVENTF_EXTENDEDKEY : 0)
                      | (up ? KEYEVENTF_KEYUP : 0);
        return SendInput(1, &in, sizeof(INPUT)) == 1;
    }

    bool forceForegroundWindow(HWND hwnd) {
        if (!hwnd || !IsWindow(hwnd)) return false;
        if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);

        HWND fg = GetForegroundWindow();
        if (fg == hwnd) return true;

        const DWORD targetTid = GetWindowThreadProcessId(hwnd, nullptr);
        const DWORD fgTid = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
        const DWORD curTid = GetCurrentThreadId();

        bool attachedFg = false;
        bool attachedTarget = false;
        if (fgTid && fgTid != curTid) attachedFg = AttachThreadInput(curTid, fgTid, TRUE);
        if (targetTid && targetTid != curTid) attachedTarget = AttachThreadInput(curTid, targetTid, TRUE);

        BringWindowToTop(hwnd);
        SetForegroundWindow(hwnd);
        SetActiveWindow(hwnd);

        if (attachedTarget) AttachThreadInput(curTid, targetTid, FALSE);
        if (attachedFg) AttachThreadInput(curTid, fgTid, FALSE);

        for (int i = 0; i < 10; ++i) {
            if (GetForegroundWindow() == hwnd) return true;
            Sleep(15);
        }
        return GetForegroundWindow() == hwnd;
    }

} // namespace
#endif

int AdbBackend::androidKeyForVirtualKey(int vk) {
#ifdef Q_OS_WIN
    for (int code = 1; code <= 160; ++code)
        if (vk && androidKeyToVk(code) == vk) return code;
#endif
    return 0;
}

QByteArray AdbBackend::displayState() {
    return deviceExec(QStringLiteral("shell"),
        QStringLiteral("wm size; dumpsys input | grep -m 1 SurfaceOrientation"), 3000).trimmed();
}

QStringList AdbBackend::activeEndpoints(const QString& key) {
    QStringList result;
    if (key == "custom") return result;
#ifdef Q_OS_WIN
    const auto ports = listeningPorts();
    const auto processes = snapshotProcesses();
    QSet<int> blueStacksPorts;
    if (key == "auto" || key == "bluestacks") {
        // 설치 경로가 기본값이 아닌 경우에도 각 인스턴스의 ADB 포트를 읽는다.
        QSettings registry(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\BlueStacks_nxt"), QSettings::NativeFormat);
        const QString engine = registry.value("DataDir").toString();
        QDir root(QDir::cleanPath(engine));
        if (engine.isEmpty()) root = QDir(qEnvironmentVariable("ProgramData") + "/BlueStacks_nxt");
        else if (root.dirName().compare("Engine", Qt::CaseInsensitive) == 0) root.cdUp();
        QFile conf(root.filePath("bluestacks.conf"));
        if (conf.open(QIODevice::ReadOnly)) {
            while (!conf.atEnd()) {
                const auto line = conf.readLine().trimmed();
                const int eq = line.indexOf('=');
                if (eq > 0 && line.startsWith("bst.instance.") && line.left(eq).endsWith(".adb_port"))
                    blueStacksPorts.insert(line.mid(eq + 1).replace("\"", "").toInt());
            }
        }
    }
    for (auto it = ports.cbegin(); it != ports.cend(); ++it) {
        const int port = it.key();
        const QString name = processes.value(it.value()).exeName.toLower();
        if (key != "auto" && !playerProcessNames(key).contains(name, Qt::CaseInsensitive) &&
            !(key == "bluestacks" && blueStacksPorts.contains(port))) continue;
        const bool known = blueStacksPorts.contains(port) ||
            ((name == "hd-player.exe" || name == "dnplayer.exe") && port >= 5555 && port < 6000 && port % 2) ||
            (name.startsWith("mumu") && port >= 16384 && port < 20000 && (port - 16384) % 32 == 0) ||
            (name == "nox.exe" && port >= 62001 && port < 63000) ||
            (name == "memu.exe" && port >= 21503 && port < 22000 && (port - 21503) % 10 == 0);
        if (known) result << QStringLiteral("127.0.0.1:%1").arg(port);
    }
#endif
    return result;
}

bool AdbBackend::detectPlayerProcess(const QString& endpoint) {
#ifdef Q_OS_WIN
    QString ep = endpoint.trimmed();
    if (ep.isEmpty()) {
        QMutexLocker lock(&mutex_);
        ep = serial_;
    }
    const QHash<DWORD, ProcInfo> procs = snapshotProcesses();
    HWND foundHwnd = nullptr;

    // 1. 연결된 ADB 포트로부터 실제 프로세스(PID) 및 상위 프로세스 체인의 창 탐색
    const int port = parseEndpointPort(ep);
    if (port > 0) {
        const DWORD p = listeningPorts().value(port);
        if (p != 0) {
            // 직접 창이 있는지 확인
            foundHwnd = findLargestWindowForPids(QSet<DWORD>{p});
            // 백엔드(Headless/VM) 프로세스일 수 있으므로 부모 체인으로 올라가며 창 탐색
            DWORD cur = p;
            for (int depth = 0; !foundHwnd && depth < 6 && procs.contains(cur); ++depth) {
                const DWORD parent = procs.value(cur).parentPid;
                if (parent == 0 || parent == cur || !procs.contains(parent)) break;
                const QString pExe = procs.value(parent).exeName.toLower();
                if (pExe == QLatin1String("explorer.exe") || pExe == QLatin1String("services.exe") ||
                    pExe == QLatin1String("svchost.exe") || pExe == QLatin1String("wininit.exe")) {
                    break;
                }
                foundHwnd = findLargestWindowForPids(QSet<DWORD>{parent});
                if (foundHwnd) break;
                cur = parent;
            }
        }
    }

    // 2. 포트로 창을 못 찾은 경우 알려진 앱플레이어 프로세스 이름으로 탐색
    if (!foundHwnd) {
        foundHwnd = findPlayerWindowByNameList(procs, playerProcessNames(playerKey));
    }
    if (!foundHwnd && playerKey != QLatin1String("auto")) {
        foundHwnd = findPlayerWindowByNameList(procs, playerProcessNames(QStringLiteral("auto")));
    }

    QMutexLocker lock(&mutex_);
    if (foundHwnd) {
        DWORD wpid = 0;
        GetWindowThreadProcessId(foundHwnd, &wpid);
        targetPid_ = static_cast<quint32>(wpid);
        targetProcessName_ = procs.contains(wpid) ? procs.value(wpid).exeName : QString();
        targetWindowTitle_ = windowTitleOf(foundHwnd);
        targetHwnd_ = reinterpret_cast<quintptr>(foundHwnd);
        return true;
    }
    targetPid_ = 0;
    targetProcessName_.clear();
    targetWindowTitle_.clear();
    targetHwnd_ = 0;
    return false;
#else
    Q_UNUSED(endpoint);
    return false;
#endif
}

bool AdbBackend::sendHostKeyInput(int androidKeycode, bool ctrl, bool alt, bool shift, int holdMs, QString* failReason) {
    auto fail = [&](const QString& msg) {
        if (failReason) *failReason = msg;
        return false;
    };
#ifdef Q_OS_WIN
    const WORD vk = androidKeyToVk(androidKeycode);
    if (vk == 0) return fail(KR("매핑되지 않은 키코드(%1)").arg(androidKeycode));

    QString savedProc;
    DWORD savedPid = 0;
    HWND savedHwnd = nullptr;
    {
        QMutexLocker lock(&mutex_);
        savedProc = targetProcessName_;
        savedPid = static_cast<DWORD>(targetPid_);
        savedHwnd = reinterpret_cast<HWND>(targetHwnd_);
    }
    HWND hwnd = findPlayerWindow(playerKey, savedProc, savedPid, savedHwnd);
    if (!hwnd) {
        return fail(KR("앱플레이어 창을 찾지 못함 (player=%1, proc=%2)").arg(playerKey, savedProc.isEmpty() ? KR("미감지") : savedProc));
    }
    {
        DWORD wpid = 0;
        GetWindowThreadProcessId(hwnd, &wpid);
        QMutexLocker lock(&mutex_);
        targetHwnd_ = reinterpret_cast<quintptr>(hwnd);
        if (targetPid_ == 0 && wpid != 0) targetPid_ = static_cast<quint32>(wpid);
    }

    HWND prevFg = GetForegroundWindow();
    const bool switched = (prevFg != hwnd);
    if (switched) {
        if (!forceForegroundWindow(hwnd)) {
            return fail(KR("창 포커스 전환 실패 (GetLastError=%1, 관리자 권한 확인)").arg(GetLastError()));
        }
        Sleep(60);   // WM_SETFOCUS 반영 대기
    }

    // 앱플레이어 단축키 인식을 위해 조합키를 하드웨어 스캔코드로 순차 Press/Release
    bool ok = true;
    DWORD lastErr = 0;
    auto press = [&](WORD key, int delayMs) {
        if (!sendScanKeyInput(key, false)) { ok = false; lastErr = GetLastError(); }
        while (delayMs > 0 && !QThread::currentThread()->isInterruptionRequested()) {
            Sleep(qMin(30, delayMs));
            delayMs -= 30;
        }
    };
    auto release = [&](WORD key, int delayMs) {
        if (!sendScanKeyInput(key, true)) { ok = false; lastErr = GetLastError(); }
        Sleep(delayMs);
    };

    if (ctrl)  press(VK_LCONTROL, 35);
    if (alt)   press(VK_LMENU, 35);
    if (shift) press(VK_LSHIFT, 35);

    press(vk, qMax(0, holdMs));
    release(vk, 35);

    if (shift) release(VK_LSHIFT, 25);
    if (alt)   release(VK_LMENU, 25);
    if (ctrl)  release(VK_LCONTROL, 25);

    if (switched && prevFg && IsWindow(prevFg)) {
        Sleep(25);
        forceForegroundWindow(prevFg);
    }
    if (!ok) return fail(KR("SendInput 실패 (GetLastError=%1, 관리자 권한 확인)").arg(lastErr));
    return true;
#else
    Q_UNUSED(androidKeycode);
    Q_UNUSED(ctrl);
    Q_UNUSED(alt);
    Q_UNUSED(shift);
    return fail(KR("Windows 전용 기능"));
#endif
}

void AdbBackend::text(const QString& value) {
    QString escaped = value;
    escaped.replace(QLatin1Char(' '), QStringLiteral("%s"));
    shell(QStringLiteral("input text ") + escaped);
}
