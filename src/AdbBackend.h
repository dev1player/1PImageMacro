#pragma once
#include <QMutex>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QList>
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
//   1) 프로그램 옆 tools/adb/adb.exe  2) 실행 중인 앱플레이어 폴더  3) 일반 설치 폴더  4) PATH
class AdbBackend {
public:
    explicit AdbBackend(const QString& adbPath = QString(), const QString& host = QStringLiteral("127.0.0.1"), int port = 5037);

    static QList<QPair<QString, QString>> playerChoices();   // (key, label)
    static QString playerLabel(const QString& key);
    static bool isKnownPlayer(const QString& key);
    static QStringList suggestedEndpoints(const QString& playerKey);

    // ----- ADB 탐색 -----
    void setPlayer(const QString& playerKey);
    void setManualAdbPath(const QString& path);   // 빈 문자열 = 자동 모드
    QList<QPair<QString, QString>> findAdbCandidates(const QString& playerKey = QString());   // (path, source)
    QString resolveAdbPath(bool force = false);
    QString adbStatus() const;

    // ----- 통신 -----
    QStringList listDevices();
    QString connectDevice(const QString& endpoint);   // 연결된 serial 반환
    void disconnectDevice();
    bool hasDevice() const;
    QString deviceSerial() const;

    cv::Mat screencap();
    void tap(int x, int y);
    void hold(int x, int y, int durationMs);
    void swipe(int x1, int y1, int x2, int y2, int durationMs = 300);
    void keyevent(int keycode);
    void text(const QString& value);

    QString manualAdbPath;
    QString adbPath;
    QString adbSource = QStringLiteral("미검색");
    QString playerKey = QStringLiteral("auto");

private:
    QString appRoot() const;
    QStringList bundledAdbCandidates() const;
    QList<QPair<QString, QString>> powershellProcessPaths() const;   // (name, path)
    QStringList runningPlayerDirs(const QString& key) const;
    QStringList commonInstallDirs(const QString& key) const;
    QStringList searchAdbUnder(const QString& root, int maxDepth = 4) const;

    void startServer();
    QByteArray hostQuery(const QString& command);
    QByteArray deviceExec(const QString& kind, const QString& command, int timeoutMs);
    void shell(const QString& command);

    QString host_;
    int port_;
    bool serverStarted_ = false;
    QString serial_;
    mutable QMutex mutex_;
};
