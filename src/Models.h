#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMetaType>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>
#include <optional>

// 매크로 액션 1개 (type + params). .imacro(JSON) 포맷과 호환됩니다.
struct MacroAction {
    QString type = QStringLiteral("wait");
    QJsonObject params;

    MacroAction() = default;
    MacroAction(const QString& t, const QJsonObject& p = QJsonObject()) : type(t), params(p) {}
    QJsonObject toJson() const;
    static MacroAction fromJson(const QJsonObject& d);
};

// ---- 키 정의 (Android KEYCODE) ----
struct KeyDef {
    QString name;    // 화면 표시 이름
    int code = 0;    // Android KEYCODE_*
    int qtKey = 0;   // 키보드로 눌러서 입력할 때 대응하는 Qt::Key (없으면 0)
};
const QList<KeyDef>& systemKeyList();     // 앱플레이어 입력: 뒤로가기 / 홈 / 최근 앱 / 볼륨 ...
const QList<KeyDef>& keyboardKeyList();   // 키 입력: 문자 / 숫자 / F키 / 방향키 / 숫자패드 ...
QString keyNameForCode(int code);
QString keyInputName(const QJsonObject& params);   // 예: "Ctrl + Shift + A"
constexpr int kKeyCodeCtrl = 113;    // KEYCODE_CTRL_LEFT
constexpr int kKeyCodeAlt = 57;      // KEYCODE_ALT_LEFT
constexpr int kKeyCodeShift = 59;    // KEYCODE_SHIFT_LEFT

struct MacroItem {
    QString name;
    QString itemType = QStringLiteral("image");  // image | empty
    QString imagePath;
    bool enabled = true;
    double threshold = 0.85;
    std::optional<QRect> roi;                    // x, y, w, h / 없음 = 전체 화면
    QList<MacroAction> actions;
    QString afterRun = QStringLiteral("next_step");   // 성공 후 처리
    QString targetItem;                               // 단일 대상 또는 쉼표(,) 구분 다중 대상
    QString failureAfterRun = QStringLiteral("next_step");
    QString failureTargetItem;
    int retryIntervalMs = 1000;
    int maxRetries = -1;
    QString folder;
    bool folderEnabled = true;
    QString id;

    MacroItem();
    QStringList targetItemsList() const;
    QJsonObject toJson() const;
    static MacroItem fromJson(const QJsonObject& d);
    static QString newId();
};
Q_DECLARE_METATYPE(MacroItem)
Q_DECLARE_METATYPE(MacroAction)

struct MacroProject {
    QString name = QStringLiteral("새 프로젝트");
    QList<MacroItem> sequence;
    QList<MacroItem> always;
    QString adbEndpoint = QStringLiteral("127.0.0.1:5555");
    QString playerType = QStringLiteral("auto");
    int scanDelayMs = 250;
    int startStep = 1;
    int repeatCount = 1;
    QSize captureResolution;
    QJsonArray sequenceLayout;
    QJsonArray alwaysLayout;

    QJsonObject toJson() const;
    static MacroProject fromJson(const QJsonObject& d);
};
