#include "AdbBackend.h"

#include "Common.h"
#include "ImageIO.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSet>
#include <QStandardPaths>
#include <QTcpSocket>
#include <opencv2/imgcodecs.hpp>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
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

QSet<QString> processNamesFor(const QString& key) {
    if (key == QLatin1String("mumu"))
        return {QStringLiteral("mumunxmain.exe"), QStringLiteral("mumuplayer.exe"), QStringLiteral("nemuplayer.exe"),
                QStringLiteral("mumumanager.exe")};
    if (key == QLatin1String("ldplayer"))
        return {QStringLiteral("dnplayer.exe"), QStringLiteral("ldplayer.exe"), QStringLiteral("ldconsole.exe"),
                QStringLiteral("ldmultiplayer.exe")};
    if (key == QLatin1String("bluestacks"))
        return {QStringLiteral("hd-player.exe"), QStringLiteral("hd-agent.exe"), QStringLiteral("bluestacks.exe"),
                QStringLiteral("bluestacksservices.exe")};
    if (key == QLatin1String("nox"))
        return {QStringLiteral("nox.exe"), QStringLiteral("noxvmhandle.exe"), QStringLiteral("noxconsole.exe")};
    if (key == QLatin1String("memu"))
        return {QStringLiteral("memu.exe"), QStringLiteral("memuconsole.exe"), QStringLiteral("memuhyperv.exe")};
    return {};
}

const QStringList kPlayerKeysWithProcess = {QStringLiteral("mumu"), QStringLiteral("ldplayer"),
                                            QStringLiteral("bluestacks"), QStringLiteral("nox"), QStringLiteral("memu")};

const QStringList kAdbFileNames = {QStringLiteral("adb.exe"), QStringLiteral("hd-adb.exe"), QStringLiteral("nox_adb.exe"),
                                   QStringLiteral("adb")};

QString normPath(const QString& p) {
    return QDir::toNativeSeparators(QFileInfo(p).absoluteFilePath()).toLower();
}

// ---------------------------------------------------------------- ADB 소켓 프로토콜
class AdbConn {
public:
    AdbConn(const QString& host, int port) {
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
            if (sock.bytesAvailable() == 0) {
                const int remain = qMax(1, timeoutMs - static_cast<int>(t.elapsed()));
                if (!sock.waitForReadyRead(remain) && sock.bytesAvailable() == 0)
                    throw AdbError(KR("ADB 서버 응답이 없거나 연결이 끊어졌습니다."));
            }
            buf += sock.read(n - buf.size());
        }
        return buf;
    }

    void sendRequest(const QString& cmd) {
        const QByteArray req = cmd.toUtf8();
        const QByteArray head = QByteArray::number(req.size(), 16).rightJustified(4, '0');
        sock.write(head + req);
        if (!sock.waitForBytesWritten(5000)) throw AdbError(KR("ADB 서버로 요청을 보내지 못했습니다."));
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
            if (sock.bytesAvailable() > 0) {
                all += sock.readAll();
                continue;
            }
            if (sock.state() != QAbstractSocket::ConnectedState) break;
            const int remain = timeoutMs - static_cast<int>(t.elapsed());
            if (remain <= 0) throw AdbError(KR("ADB 응답 시간이 초과되었습니다."));
            if (!sock.waitForReadyRead(remain)) {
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
    const QString oldPath = adbPath;
    playerKey = isKnownPlayer(key) ? key : QStringLiteral("auto");
    if (manualAdbPath.isEmpty()) resolveAdbPath(true);
    if (adbPath != oldPath) {
        QMutexLocker lock(&mutex_);
        serverStarted_ = false;
        serial_.clear();
    }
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

QString AdbBackend::appRoot() const { return QCoreApplication::applicationDirPath(); }

QStringList AdbBackend::bundledAdbCandidates() const {
    const QDir root(appRoot());
    const QStringList rel = {QStringLiteral("tools/adb/adb.exe"), QStringLiteral("tools/platform-tools/adb.exe"),
                             QStringLiteral("adb/adb.exe"), QStringLiteral("adb.exe")};
    QStringList out;
    for (const QString& r : rel) {
        const QString p = root.filePath(r);
        if (QFileInfo(p).isFile()) out << p;
    }
    return out;
}

QList<QPair<QString, QString>> AdbBackend::powershellProcessPaths() const {
    QList<QPair<QString, QString>> result;
#ifdef Q_OS_WIN
    const QString ps = QStandardPaths::findExecutable(QStringLiteral("powershell"));
    if (ps.isEmpty()) return result;
    QProcess proc;
    proc.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) { args->flags |= CREATE_NO_WINDOW; });
    const QString cmd = QStringLiteral(
        "Get-CimInstance Win32_Process | Where-Object {$_.ExecutablePath -ne $null} | "
        "Select-Object Name,ExecutablePath | ConvertTo-Json -Compress");
    proc.start(ps, {QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
                    QStringLiteral("-Command"), cmd});
    if (!proc.waitForFinished(5000)) {
        proc.kill();
        return result;
    }
    const QByteArray out = proc.readAllStandardOutput().trimmed();
    if (out.isEmpty()) return result;
    const QJsonDocument doc = QJsonDocument::fromJson(out);
    QJsonArray arr;
    if (doc.isArray()) arr = doc.array();
    else if (doc.isObject()) arr.append(doc.object());
    for (const QJsonValue& v : arr) {
        const QJsonObject o = v.toObject();
        const QString name = o.value(QStringLiteral("Name")).toString();
        const QString path = o.value(QStringLiteral("ExecutablePath")).toString();
        if (!name.isEmpty() && !path.isEmpty()) result.append({name, path});
    }
#endif
    return result;
}

QStringList AdbBackend::runningPlayerDirs(const QString& key) const {
    const auto rows = powershellProcessPaths();
    QStringList keys;
    if (key != QLatin1String("auto") && key != QLatin1String("custom")) keys << key;
    else keys = kPlayerKeysWithProcess;
    QSet<QString> wanted;
    for (const QString& k : keys) wanted.unite(processNamesFor(k));

    QStringList result;
    QSet<QString> seen;
    for (const auto& row : rows) {
        if (!wanted.contains(row.first.toLower())) continue;
        const QDir folder = QFileInfo(row.second).absoluteDir();
        QDir parent = folder;
        const bool hasParent = parent.cdUp();
        QStringList candidates = {folder.absolutePath()};
        if (hasParent) candidates << parent.absolutePath();
        for (const QString& c : candidates) {
            const QString norm = normPath(c);
            if (!seen.contains(norm) && QFileInfo::exists(c)) {
                seen.insert(norm);
                result << c;
            }
        }
    }
    return result;
}

QStringList AdbBackend::commonInstallDirs(const QString& key) const {
    QStringList result;
#ifdef Q_OS_WIN
    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    QStringList roots = {env.value(QStringLiteral("PROGRAMFILES"), QStringLiteral("C:\\Program Files")),
                         env.value(QStringLiteral("PROGRAMFILES(X86)"), QStringLiteral("C:\\Program Files (x86)")),
                         env.value(QStringLiteral("LOCALAPPDATA"))};
    auto namesFor = [](const QString& k) -> QStringList {
        if (k == QLatin1String("mumu"))
            return {QStringLiteral("Netease\\MuMuPlayerGlobal-12.0"), QStringLiteral("Netease\\MuMuPlayer-12.0"),
                    QStringLiteral("MuMuPlayerGlobal"), QStringLiteral("MuMuPlayer")};
        if (k == QLatin1String("ldplayer")) return {QStringLiteral("LDPlayer"), QStringLiteral("LDPlayer9"), QStringLiteral("dnplayerext2")};
        if (k == QLatin1String("bluestacks")) return {QStringLiteral("BlueStacks_nxt"), QStringLiteral("BlueStacks")};
        if (k == QLatin1String("nox")) return {QStringLiteral("Nox"), QStringLiteral("Bignox\\BigNoxVM\\RT")};
        if (k == QLatin1String("memu")) return {QStringLiteral("Microvirt\\MEmu"), QStringLiteral("Microvirt")};
        return {};
    };
    QStringList keys;
    if (key != QLatin1String("auto") && key != QLatin1String("custom")) keys << key;
    else keys = kPlayerKeysWithProcess;
    QSet<QString> seen;
    for (const QString& k : keys) {
        for (const QString& root : roots) {
            if (root.isEmpty()) continue;
            for (const QString& rel : namesFor(k)) {
                const QString p = QDir(root).filePath(rel);
                const QString norm = normPath(p);
                if (!seen.contains(norm) && QFileInfo::exists(p)) {
                    seen.insert(norm);
                    result << p;
                }
            }
        }
    }
#else
    Q_UNUSED(key);
#endif
    return result;
}

QStringList AdbBackend::searchAdbUnder(const QString& root, int maxDepth) const {
    QStringList found;
    const QFileInfo rootInfo(root);
    if (!rootInfo.exists() || !rootInfo.isDir()) return found;
    static const QSet<QString> skipDirs = {QStringLiteral("vms"), QStringLiteral("vm"), QStringLiteral("data"),
                                           QStringLiteral("userdata"), QStringLiteral("cache"), QStringLiteral("logs"),
                                           QStringLiteral("log"), QStringLiteral("temp"), QStringLiteral("tmp")};
    QSet<QString> names;
    for (const QString& n : kAdbFileNames) names.insert(n.toLower());

    // 깊이 제한 BFS (드라이브 전체 스캔 방지)
    QList<QPair<QString, int>> queue;
    queue.append({rootInfo.absoluteFilePath(), 0});
    while (!queue.isEmpty()) {
        const auto [dirPath, depth] = queue.takeFirst();
        const QDir dir(dirPath);
        const QFileInfoList files = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
        for (const QFileInfo& fi : files)
            if (names.contains(fi.fileName().toLower())) found << fi.absoluteFilePath();
        if (depth + 1 >= maxDepth) continue;
        const QFileInfoList subs = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QFileInfo& sd : subs)
            if (!skipDirs.contains(sd.fileName().toLower())) queue.append({sd.absoluteFilePath(), depth + 1});
    }
    return found;
}

QList<QPair<QString, QString>> AdbBackend::findAdbCandidates(const QString& playerKeyIn) {
    const QString key = playerKeyIn.isEmpty() ? playerKey : playerKeyIn;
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
    for (const QString& folder : runningPlayerDirs(key))
        for (const QString& p : searchAdbUnder(folder)) add(p, KR("실행 중 앱플레이어: ") + folder);
    for (const QString& folder : commonInstallDirs(key))
        for (const QString& p : searchAdbUnder(folder)) add(p, KR("설치 폴더: ") + folder);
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
    const auto candidates = findAdbCandidates(playerKey);
    if (!candidates.isEmpty()) {
        adbPath = candidates.first().first;
        adbSource = candidates.first().second;
    } else {
        adbPath.clear();
        adbSource = KR("찾지 못함");
    }
    return adbPath;
}

QString AdbBackend::adbStatus() const {
    if (!adbPath.isEmpty()) return adbSource + QStringLiteral(": ") + adbPath;
    return KR("ADB를 찾지 못함");
}

// ---------------------------------------------------------------- 서버 / 통신
void AdbBackend::startServer() {
    const QString path = resolveAdbPath();
    if (path.isEmpty()) {
        throw AdbError(KR("adb.exe를 찾지 못했습니다.\n\n"
                          "앱플레이어를 실행한 뒤 새로고침하거나, [ADB 설정]에서 adb.exe를 직접 지정하세요.\n"
                          "프로그램과 함께 배포하려면 tools\\adb\\ 폴더에 platform-tools의 adb.exe와 관련 DLL을 넣을 수 있습니다."));
    }
    QProcess proc;
#ifdef Q_OS_WIN
    proc.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) { args->flags |= CREATE_NO_WINDOW; });
#endif
    proc.start(path, {QStringLiteral("start-server")});
    if (!proc.waitForFinished(15000)) proc.kill();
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
        if (!parts.isEmpty()) out << parts.first().trimmed();
    }
    return out;
}

QString AdbBackend::connectDevice(const QString& endpointIn) {
    const QString endpoint = endpointIn.trimmed();
    if (endpoint.isEmpty()) throw AdbError(KR("연결할 ADB 디바이스/endpoint를 입력하세요."));

    if (endpoint.contains(QLatin1Char(':')) && !endpoint.startsWith(QLatin1String("emulator-"))) {
        const int idx = endpoint.lastIndexOf(QLatin1Char(':'));
        bool ok = false;
        endpoint.mid(idx + 1).toInt(&ok);
        if (ok) hostQuery(QStringLiteral("host:connect:") + endpoint);
    }
    const QStringList devices = listDevices();
    if (!devices.contains(endpoint)) throw AdbError(KR("ADB 디바이스 연결 실패: ") + endpoint);
    QMutexLocker lock(&mutex_);
    serial_ = endpoint;
    return serial_;
}

void AdbBackend::disconnectDevice() {
    QMutexLocker lock(&mutex_);
    serial_.clear();
}

bool AdbBackend::hasDevice() const {
    QMutexLocker lock(&mutex_);
    return !serial_.isEmpty();
}

QString AdbBackend::deviceSerial() const {
    QMutexLocker lock(&mutex_);
    return serial_;
}

cv::Mat AdbBackend::screencap() {
    const QByteArray raw = deviceExec(QStringLiteral("exec"), QStringLiteral("screencap -p"), 15000);
    if (raw.isEmpty()) throw AdbError(KR("화면 캡처 데이터를 받지 못했습니다."));
    std::vector<uchar> buf(raw.begin(), raw.end());
    cv::Mat image = cv::imdecode(buf, cv::IMREAD_COLOR);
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

void AdbBackend::text(const QString& value) {
    QString escaped = value;
    escaped.replace(QLatin1Char(' '), QStringLiteral("%s"));
    shell(QStringLiteral("input text ") + escaped);
}
