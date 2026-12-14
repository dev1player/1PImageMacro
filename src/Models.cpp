#include "Models.h"

#include <QSet>
#include <QUuid>

// ---------------------------------------------------------------- MacroAction
QJsonObject MacroAction::toJson() const {
    QJsonObject o;
    o.insert(QStringLiteral("type"), type);
    o.insert(QStringLiteral("params"), params);
    return o;
}

MacroAction MacroAction::fromJson(const QJsonObject& d) {
    MacroAction a;
    a.type = d.value(QStringLiteral("type")).toString(QStringLiteral("wait"));
    a.params = d.value(QStringLiteral("params")).toObject();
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
