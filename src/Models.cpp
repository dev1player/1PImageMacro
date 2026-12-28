#include "Models.h"

#include "Common.h"

#include <QSet>
#include <QUuid>

// ---------------------------------------------------------------- MacroAction
QJsonObject MacroAction::toJson() const {
    QJsonObject o;
    o.insert(QStringLiteral("type"), type);
    o.insert(QStringLiteral("params"), params);
    return o;
}

// ---------------------------------------------------------------- 키 정의
const QList<KeyDef>& systemKeyList() {
    static const QList<KeyDef> keys = {
        {KR("뒤로가기"), 4, 0},   {KR("홈"), 3, 0},          {KR("최근 앱"), 187, 0}, {KR("메뉴"), 82, 0},
        {KR("볼륨 +"), 24, 0},    {KR("볼륨 -"), 25, 0},     {KR("음소거"), 164, 0},  {KR("전원"), 26, 0},
        {KR("화면 켜기"), 224, 0}, {KR("화면 끄기"), 223, 0}, {KR("알림창"), 83, 0},
    };
    return keys;
}

const QList<KeyDef>& keyboardKeyList() {
    static const QList<KeyDef> keys = [] {
        QList<KeyDef> k;
        for (int i = 0; i < 26; ++i) k.append({QString(QLatin1Char(static_cast<char>('A' + i))), 29 + i, static_cast<int>(Qt::Key_A) + i});
        for (int i = 0; i < 10; ++i) k.append({QString::number(i), 7 + i, static_cast<int>(Qt::Key_0) + i});
        for (int i = 1; i <= 12; ++i) k.append({QStringLiteral("F%1").arg(i), 130 + i, static_cast<int>(Qt::Key_F1) + i - 1});
        const KeyDef others[] = {
            {QStringLiteral("Enter"), 66, Qt::Key_Return},       {QStringLiteral("Space"), 62, Qt::Key_Space},
            {QStringLiteral("Tab"), 61, Qt::Key_Tab},            {QStringLiteral("Backspace"), 67, Qt::Key_Backspace},
            {QStringLiteral("Delete"), 112, Qt::Key_Delete},     {QStringLiteral("Esc"), 111, Qt::Key_Escape},
            {QStringLiteral("Insert"), 124, Qt::Key_Insert},     {QStringLiteral("Home"), 122, Qt::Key_Home},
            {QStringLiteral("End"), 123, Qt::Key_End},           {QStringLiteral("Page Up"), 92, Qt::Key_PageUp},
            {QStringLiteral("Page Down"), 93, Qt::Key_PageDown}, {KR("↑ 위"), 19, Qt::Key_Up},
            {KR("↓ 아래"), 20, Qt::Key_Down},                     {KR("← 왼쪽"), 21, Qt::Key_Left},
            {KR("→ 오른쪽"), 22, Qt::Key_Right},                  {KR("방향키 확인"), 23, 0},
            {QStringLiteral("`"), 68, Qt::Key_QuoteLeft},        {QStringLiteral("-"), 69, Qt::Key_Minus},
            {QStringLiteral("="), 70, Qt::Key_Equal},            {QStringLiteral("["), 71, Qt::Key_BracketLeft},
            {QStringLiteral("]"), 72, Qt::Key_BracketRight},     {QStringLiteral("\\"), 73, Qt::Key_Backslash},
            {QStringLiteral(";"), 74, Qt::Key_Semicolon},        {QStringLiteral("'"), 75, Qt::Key_Apostrophe},
            {QStringLiteral(","), 55, Qt::Key_Comma},            {QStringLiteral("."), 56, Qt::Key_Period},
            {QStringLiteral("/"), 76, Qt::Key_Slash},            {QStringLiteral("Caps Lock"), 115, Qt::Key_CapsLock},
            {QStringLiteral("Scroll Lock"), 116, Qt::Key_ScrollLock}, {QStringLiteral("Print Screen"), 120, Qt::Key_Print},
            {QStringLiteral("Pause"), 121, Qt::Key_Pause},       {QStringLiteral("Num Lock"), 143, Qt::Key_NumLock},
        };
        for (const KeyDef& d : others) k.append(d);
        for (int i = 0; i < 10; ++i) k.append({QStringLiteral("Num %1").arg(i), 144 + i, 0});
        const KeyDef numpad[] = {
            {QStringLiteral("Num /"), 154, 0}, {QStringLiteral("Num *"), 155, 0}, {QStringLiteral("Num -"), 156, 0},
            {QStringLiteral("Num +"), 157, 0}, {QStringLiteral("Num ."), 158, 0}, {QStringLiteral("Num ,"), 159, 0},
            {QStringLiteral("Num Enter"), 160, Qt::Key_Enter}, {QStringLiteral("Num ="), 161, 0},
        };
        for (const KeyDef& d : numpad) k.append(d);
        return k;
    }();
    return keys;
}

QString keyNameForCode(int code) {
    for (const KeyDef& k : systemKeyList())
        if (k.code == code) return k.name;
    for (const KeyDef& k : keyboardKeyList())
        if (k.code == code) return k.name;
    return KR("키 %1").arg(code);
}

QString keyInputName(const QJsonObject& p) {
    QStringList parts;
    if (p.value(QStringLiteral("ctrl")).toBool()) parts << QStringLiteral("Ctrl");
    if (p.value(QStringLiteral("alt")).toBool()) parts << QStringLiteral("Alt");
    if (p.value(QStringLiteral("shift")).toBool()) parts << QStringLiteral("Shift");
    parts << keyNameForCode(p.value(QStringLiteral("keycode")).toInt(0));
    return parts.join(QStringLiteral(" + "));
}

// ---------------------------------------------------------------- MacroAction
MacroAction MacroAction::fromJson(const QJsonObject& d) {
    MacroAction a;
    a.type = d.value(QStringLiteral("type")).toString(QStringLiteral("wait"));
    a.params = d.value(QStringLiteral("params")).toObject();

    // 기존 "키 입력(key_input)" 액션을 "앱플레이어 키입력(keyevent)"으로 자동 통합한다.
    if (a.type == QLatin1String("key_input")) {
        const int code = a.params.value(QStringLiteral("keycode")).toInt(0);
        const bool ctrl = a.params.value(QStringLiteral("ctrl")).toBool();
        const bool alt = a.params.value(QStringLiteral("alt")).toBool();
        const bool shift = a.params.value(QStringLiteral("shift")).toBool();
        const int holdMs = a.params.value(QStringLiteral("hold_ms")).toInt(60);
        const QString shortcut = keyInputName(a.params);
        a.type = QStringLiteral("keyevent");
        QJsonObject np;
        np.insert(QStringLiteral("keycode"), 0);
        np.insert(QStringLiteral("key_name"), KR("없음"));
        np.insert(QStringLiteral("hold_ms"), qMax(0, holdMs));
        if (code > 0) {
            np.insert(QStringLiteral("shortcut"), shortcut);
            np.insert(QStringLiteral("shortcut_ctrl"), ctrl);
            np.insert(QStringLiteral("shortcut_alt"), alt);
            np.insert(QStringLiteral("shortcut_shift"), shift);
            np.insert(QStringLiteral("shortcut_keycode"), code);
        }
        a.params = np;
    }
    return a;
}

// ---------------------------------------------------------------- MacroItem
namespace {

const QSet<QString>& validProcessing() {
    static const QSet<QString> s = {
        QStringLiteral("none"), QStringLiteral("next_step"), QStringLiteral("target_image"),
        QStringLiteral("disable_target_image"), QStringLiteral("enable_target_image")};
    return s;
}

QString processingFromJson(const QJsonObject& d, const QString& key, const QString& def) {
    const QString value = d.value(key).isUndefined() ? def : d.value(key).toString(def).trimmed();
    return validProcessing().contains(value) ? value : def;
}

}  // namespace

QString MacroItem::newId() {
    return QUuid::createUuid().toString(QUuid::Id128);
}

MacroItem::MacroItem() : id(newId()) {}

QStringList MacroItem::targetItemsList() const {
    QStringList out;
    for (const QString& part : targetItem.split(QLatin1Char(','))) {
        const QString t = part.trimmed();
        if (!t.isEmpty()) out << t;
    }
    return out;
}

QJsonObject MacroItem::toJson() const {
    QJsonObject o;
    o.insert(QStringLiteral("id"), id);
    o.insert(QStringLiteral("name"), name);
    o.insert(QStringLiteral("item_type"), itemType);
    o.insert(QStringLiteral("image_path"), imagePath);
    o.insert(QStringLiteral("enabled"), enabled);
    o.insert(QStringLiteral("threshold"), threshold);
    if (roi.has_value()) {
        QJsonArray r;
        r << roi->x() << roi->y() << roi->width() << roi->height();
        o.insert(QStringLiteral("roi"), r);
    } else {
        o.insert(QStringLiteral("roi"), QJsonValue::Null);
    }
    QJsonArray acts;
    for (const MacroAction& a : actions) acts.append(a.toJson());
    o.insert(QStringLiteral("actions"), acts);
    o.insert(QStringLiteral("after_run"), afterRun);
    o.insert(QStringLiteral("target_item"), targetItem);
    o.insert(QStringLiteral("failure_after_run"), failureAfterRun);
    o.insert(QStringLiteral("failure_target_item"), failureTargetItem);
    o.insert(QStringLiteral("retry_interval_ms"), retryIntervalMs);
    o.insert(QStringLiteral("max_retries"), maxRetries);
    o.insert(QStringLiteral("folder"), folder);
    o.insert(QStringLiteral("folder_enabled"), folderEnabled);
    return o;
}

MacroItem MacroItem::fromJson(const QJsonObject& d) {
    MacroItem m;
    const QString id = d.value(QStringLiteral("id")).toString();
    m.id = id.isEmpty() ? newId() : id;
    m.name = d.value(QStringLiteral("name")).toString(QStringLiteral("빈 작업"));
    m.itemType = d.value(QStringLiteral("item_type")).toString(QStringLiteral("image"));
    m.imagePath = d.value(QStringLiteral("image_path")).toString();
    m.enabled = d.value(QStringLiteral("enabled")).toBool(true);
    m.threshold = d.value(QStringLiteral("threshold")).toDouble(0.85);

    const QJsonValue roi = d.value(QStringLiteral("roi"));
    if (roi.isArray() && roi.toArray().size() == 4) {
        const QJsonArray r = roi.toArray();
        m.roi = QRect(r[0].toInt(), r[1].toInt(), r[2].toInt(), r[3].toInt());
    }
    for (const QJsonValue& a : d.value(QStringLiteral("actions")).toArray())
        m.actions.append(MacroAction::fromJson(a.toObject()));

    m.afterRun = processingFromJson(d, QStringLiteral("after_run"), QStringLiteral("next_step"));
    m.targetItem = d.value(QStringLiteral("target_item")).toString().trimmed();
    m.failureAfterRun = processingFromJson(d, QStringLiteral("failure_after_run"), QStringLiteral("next_step"));
    m.failureTargetItem = d.value(QStringLiteral("failure_target_item")).toString().trimmed();
    m.retryIntervalMs = qMax(0, d.value(QStringLiteral("retry_interval_ms")).toInt(1000));
    m.maxRetries = qMax(-1, d.value(QStringLiteral("max_retries")).toInt(-1));
    m.folder = d.value(QStringLiteral("folder")).toString();
    m.folderEnabled = d.value(QStringLiteral("folder_enabled")).toBool(true);
    return m;
}

// ---------------------------------------------------------------- MacroProject
QJsonObject MacroProject::toJson() const {
    QJsonObject o;
    o.insert(QStringLiteral("version"), 1);
    o.insert(QStringLiteral("name"), name);
    o.insert(QStringLiteral("adb_endpoint"), adbEndpoint);
    o.insert(QStringLiteral("player_type"), playerType);
    o.insert(QStringLiteral("scan_delay_ms"), scanDelayMs);
    o.insert(QStringLiteral("start_step"), qMax(1, startStep));
    o.insert(QStringLiteral("repeat_count"), qMax(1, repeatCount));
    if (captureResolution.isValid() && captureResolution.width() > 0 && captureResolution.height() > 0) {
        QJsonArray res;
        res << captureResolution.width() << captureResolution.height();
        o.insert(QStringLiteral("capture_resolution"), res);
    }
    QJsonArray seq, alw;
    for (const MacroItem& m : sequence) seq.append(m.toJson());
    for (const MacroItem& m : always) alw.append(m.toJson());
    o.insert(QStringLiteral("sequence"), seq);
    o.insert(QStringLiteral("always"), alw);
    o.insert(QStringLiteral("sequence_layout"), sequenceLayout);
    o.insert(QStringLiteral("always_layout"), alwaysLayout);
    return o;
}

MacroProject MacroProject::fromJson(const QJsonObject& d) {
    MacroProject p;
    p.name = d.value(QStringLiteral("name")).toString(QStringLiteral("프로젝트"));
    p.adbEndpoint = d.value(QStringLiteral("adb_endpoint")).toString(QStringLiteral("127.0.0.1:5555"));
    p.playerType = d.value(QStringLiteral("player_type")).toString(QStringLiteral("auto"));
    p.scanDelayMs = d.value(QStringLiteral("scan_delay_ms")).toInt(250);
    p.startStep = qMax(1, d.value(QStringLiteral("start_step")).toInt(1));
    p.repeatCount = qBound(1, d.value(QStringLiteral("repeat_count")).toInt(1), 999999);
    const QJsonValue resVal = d.value(QStringLiteral("capture_resolution"));
    if (resVal.isArray() && resVal.toArray().size() == 2) {
        const QJsonArray r = resVal.toArray();
        const int w = r[0].toInt(), h = r[1].toInt();
        if (w > 0 && h > 0) p.captureResolution = QSize(w, h);
    }
    for (const QJsonValue& v : d.value(QStringLiteral("sequence")).toArray())
        p.sequence.append(MacroItem::fromJson(v.toObject()));
    for (const QJsonValue& v : d.value(QStringLiteral("always")).toArray())
        p.always.append(MacroItem::fromJson(v.toObject()));
    p.sequenceLayout = d.value(QStringLiteral("sequence_layout")).toArray();
    p.alwaysLayout = d.value(QStringLiteral("always_layout")).toArray();
    return p;
}
