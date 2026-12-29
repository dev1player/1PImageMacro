#pragma once
#include <QList>
#include <QMutex>
#include <QPair>
#include <QString>
#include <QStringList>
#include <stdexcept>
#include <opencv2/core.hpp>

class AdbError : public std::runtime_error {
public:
    explicit AdbError(const QString& m) : std::runtime_error(m.toStdString()), message(m) {}
    QString message;
};

// ADB 백엔드.
//  - adb.exe 는 "서버 시작(start-server)" 에만 사용하고,
//  - 이후 통신은 ADB 서버(127.0.0.1:5037)와 QTcpSocket 으로 직접 주고받습니다 (프로세스 생성 비용 없음).
// 자동 모드의 ADB 탐색 순서:
//   1) 직접 지정  2) 프로그램 옆 tools/adb/adb.exe  3) PATH
class AdbBackend {
public:
    explicit AdbBackend(const QString& adbPath = QString(), const QString& host = QStringLiteral("127.0.0.1"), int port = 5037);

    static QList<QPair<QString, QString>> playerChoices();   // (key, label)
    static QString playerLabel(const QString& key);
    static bool isKnownPlayer(const QString& key);
    static QStringList activeEndpoints(const QString& playerKey);
    static QStringList suggestedEndpoints(const QString& playerKey);

    // ----- ADB 탐색 -----
    void setPlayer(const QString& playerKey);
    void setManualAdbPath(const QString& path);   // 빈 문자열 = 자동 모드
    QList<QPair<QString, QString>> findAdbCandidates() const;   // (path, source)
    QString resolveAdbPath(bool force = false);
    QString adbStatus() const;

    // ----- 통신 -----
    QStringList listDevices();
    QString autoConnect();
    quintptr playerWindow() const;
    QString connectDevice(const QString& endpoint);   // 연결된 serial 반환
    void disconnectDevice();
    bool hasDevice() const;
    QString deviceSerial() const;
    QString targetProcessName() const;
    quint32 targetPid() const;
    QString targetWindowTitle() const;
    bool detectPlayerProcess(const QString& endpoint = QString());

    cv::Mat screencap();
    QByteArray displayState();
    static int androidKeyForVirtualKey(int vk);
    void tap(int x, int y);
    void hold(int x, int y, int durationMs);
    void swipe(int x1, int y1, int x2, int y2, int durationMs = 300);
    void keyevent(int keycode);
    bool keyCombination(const QList<int>& keycodes);   // Ctrl/Alt/Shift + 키. false = 기기가 지원하지 않음(Android 12 미만)
    bool sendHostKeyInput(int androidKeycode, bool ctrl, bool alt, bool shift, int holdMs = 60, QString* failReason = nullptr);   // Windows 앱플레이어 창 직접 입력
    void text(const QString& value);

    QString manualAdbPath;
    QString adbPath;
    QString adbSource = QStringLiteral("미검색");
    QString playerKey = QStringLiteral("auto");

private:
    QString useDevice(const QString& serial);
    QStringList bundledAdbCandidates() const;

    void startServer();
    QByteArray hostQuery(const QString& command);
    QByteArray deviceExec(const QString& kind, const QString& command, int timeoutMs);
    void shell(const QString& command);

    QString host_;
    int port_;
    enum class CaptureMode { ProbePng, ProbeRaw, Png, Raw };
    CaptureMode captureMode_ = CaptureMode::ProbePng;
    qint64 pngTimeNs_ = 0;
    bool serverStarted_ = false;
    QString serial_;
    QString targetProcessName_;
    quint32 targetPid_ = 0;
    QString targetWindowTitle_;
    quintptr targetHwnd_ = 0;
    mutable QMutex mutex_;
};
