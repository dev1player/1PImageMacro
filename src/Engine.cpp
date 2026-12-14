#include "Engine.h"

#include "Common.h"
#include "ImageIO.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonValue>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

namespace {
qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }
bool sameKey(const QString& a, const QString& b) { return a.trimmed().compare(b.trimmed(), Qt::CaseInsensitive) == 0; }
}  // namespace

MacroEngineThread::MacroEngineThread(AdbBackend* backend, const QList<MacroItem>& sequence, const QList<MacroItem>& always,
                                     int scanDelayMs, int startStep, QObject* parent)
    : QThread(parent), backend_(backend), sequence_(sequence), always_(always), scanDelayMs_(qMax(40, scanDelayMs)) {
    const int startIdx = qMax(0, startStep - 1);
    seqIndex_ = startIdx;
    sequenceHalted_ = !sequence_.isEmpty() && startIdx >= sequence_.size();
}

void MacroEngineThread::requestStop() { stopRequested_ = true; }

void MacroEngineThread::setPaused(bool paused) {
    paused_ = paused;
    emit stateChanged(paused ? QStringLiteral("paused") : QStringLiteral("running"));
}

void MacroEngineThread::sleepInterruptible(int ms) {
    QElapsedTimer t;
    t.start();
    while (!stopRequested_ && t.elapsed() < ms) QThread::msleep(static_cast<unsigned long>(qMin<qint64>(30, ms - t.elapsed())));
}

// ---------------------------------------------------------------- 템플릿 매칭
MatchResult MacroEngineThread::matchTemplateFor(const cv::Mat& screen, const MacroItem& item) {
    MatchResult r;
    if (item.itemType == QLatin1String("empty")) {
        r.found = true;
        r.similarity = 1.0;
        return r;
    }
    if (item.imagePath.isEmpty() || !QFileInfo::exists(item.imagePath)) return r;

    cv::Mat tpl;
    auto it = templateCache_.find(item.imagePath);
    if (it != templateCache_.end()) {
        tpl = it.value();
    } else {
        tpl = imreadUnicode(item.imagePath, cv::IMREAD_COLOR);
        if (!tpl.empty()) templateCache_.insert(item.imagePath, tpl);
    }
    if (tpl.empty()) return r;

    int x0 = 0, y0 = 0;
    cv::Mat search = screen;
    if (item.roi.has_value()) {
        int x = item.roi->x(), y = item.roi->y(), w = item.roi->width(), h = item.roi->height();
        x = qMax(0, qMin(x, screen.cols - 1));
        y = qMax(0, qMin(y, screen.rows - 1));
        w = qMax(1, qMin(w, screen.cols - x));
        h = qMax(1, qMin(h, screen.rows - y));
        search = screen(cv::Rect(x, y, w, h));
        x0 = x;
        y0 = y;
    }
    if (tpl.rows > search.rows || tpl.cols > search.cols) return r;

    cv::Mat result;
    cv::matchTemplate(search, tpl, result, cv::TM_CCOEFF_NORMED);
    double maxVal = 0.0;
    cv::Point maxLoc;
    cv::minMaxLoc(result, nullptr, &maxVal, nullptr, &maxLoc);
    r.center = QPoint(x0 + maxLoc.x + tpl.cols / 2, y0 + maxLoc.y + tpl.rows / 2);
    r.similarity = maxVal;
    r.found = maxVal >= item.threshold;
    return r;
}

// ---------------------------------------------------------------- 단일 활성 리스트 이동 로직
int MacroEngineThread::nextEnabledSequenceIndex() const {
    if (sequence_.isEmpty() || sequenceHalted_) return -1;
    if (seqIndex_ < 0 || seqIndex_ >= sequence_.size()) return -1;
    for (int idx = seqIndex_; idx < sequence_.size(); ++idx) {
        const MacroItem& item = sequence_[idx];
        if (item.enabled && item.folderEnabled) return idx;
    }
    return -1;
}

int MacroEngineThread::nearestEnabledBelow(int currentIdx, bool imageOnly) const {
    for (int idx = currentIdx + 1; idx < sequence_.size(); ++idx) {
        const MacroItem& item = sequence_[idx];
        if (!item.enabled || !item.folderEnabled) continue;
        if (imageOnly && item.itemType != QLatin1String("image")) continue;
        return idx;
    }
    return -1;
}

int MacroEngineThread::resolveSequenceTarget(const QString& target) const {
    const QString key = target.trimmed();
    if (key.isEmpty()) return -1;
    for (int idx = 0; idx < sequence_.size(); ++idx) {
        const MacroItem& item = sequence_[idx];
        if (item.itemType == QLatin1String("image") && sameKey(item.name, key)) return idx;
    }
    return -1;
}

void MacroEngineThread::setSequenceItemEnabled(MacroItem& item, bool enabled) {
    item.enabled = enabled;
    emit targetEnabledChanged(QStringLiteral("sequence"), QStringLiteral("item"), item.name, enabled);
}

void MacroEngineThread::setTargetsEnabledByNames(const QStringList& targetNames, bool enabled) {
    const QString stateText = enabled ? KR("활성화") : KR("비활성화");
    if (targetNames.isEmpty()) {
        emit log(KR("[CYCLE] 대상 이미지가 지정되지 않음 (") + stateText + QLatin1Char(')'));
        return;
    }
    for (const QString& rawName : targetNames) {
        const QString key = rawName.trimmed();
        if (key.isEmpty()) continue;
        bool matched = false;
        struct Group { QString kind; QList<MacroItem>* items; };
        const Group groups[2] = {{QStringLiteral("always"), &always_}, {QStringLiteral("sequence"), &sequence_}};
        for (const Group& g : groups) {
            int folderChanged = 0;
            for (MacroItem& t : *g.items) {
                if (sameKey(t.folder, key)) {
                    t.folderEnabled = enabled;
                    ++folderChanged;
                }
            }
            if (folderChanged) {
                matched = true;
                emit targetEnabledChanged(g.kind, QStringLiteral("folder"), rawName, enabled);
            }
            for (MacroItem& t : *g.items) {
                if (sameKey(t.name, key)) {
                    t.enabled = enabled;
                    matched = true;
                    emit targetEnabledChanged(g.kind, QStringLiteral("item"), t.name, enabled);
                }
            }
        }
        if (matched) emit log(KR("[CYCLE] 대상 이미지 ") + stateText + QStringLiteral(": ") + rawName);
        else emit log(KR("[CYCLE] 대상 이미지를 찾지 못함: ") + rawName + QStringLiteral(" (") + stateText + QLatin1Char(')'));
    }
}

void MacroEngineThread::applyAlwaysAfterRun(const MacroItem& item) {
    const QString mode = item.afterRun.trimmed().isEmpty() ? QStringLiteral("none") : item.afterRun.trimmed();
    if (mode == QLatin1String("enable_target_image") || mode == QLatin1String("disable_target_image"))
        setTargetsEnabledByNames(item.targetItemsList(), mode == QLatin1String("enable_target_image"));
}

void MacroEngineThread::moveToNext(int idx, bool imageOnly) {
    const int nextIdx = nearestEnabledBelow(idx, imageOnly);
    if (nextIdx < 0) {
        sequenceHalted_ = true;
        const QString label = imageOnly ? KR("다음 활성 이미지") : KR("다음 활성 단계");
        emit log(QStringLiteral("[SINGLE] ") + label + KR(" 없음: ") + sequence_[idx].name);
        return;
    }
    seqIndex_ = nextIdx;
    sequenceHalted_ = false;
    const QString label = imageOnly ? KR("다음 이미지") : KR("다음 단계");
    emit log(QStringLiteral("[SINGLE] ") + label + KR("로 이동: ") + sequence_[nextIdx].name);
}

bool MacroEngineThread::moveToTargetImage(const QString& targetItem) {
    const int targetIdx = resolveSequenceTarget(targetItem);
    if (targetIdx < 0) {
        sequenceHalted_ = true;
        emit log(KR("[SINGLE] 대상 이미지를 찾지 못함: ") + (targetItem.isEmpty() ? KR("(미지정)") : targetItem));
        return false;
    }
    const MacroItem& target = sequence_[targetIdx];
    if (!target.enabled || !target.folderEnabled) {
        sequenceHalted_ = true;
        emit log(KR("[SINGLE] 대상 이미지가 비활성화 상태임: ") + target.name);
        return false;
    }
    seqIndex_ = targetIdx;
    sequenceHalted_ = false;
    emit log(KR("[SINGLE] 대상 이미지로 이동: ") + target.name);
    return true;
}

void MacroEngineThread::applyProcessing(int idx, MacroItem& item, const QString& modeIn, const QString& targetItem,
                                        const QString& label) {
    const QString mode = modeIn.isEmpty() ? QStringLiteral("next_step") : modeIn;
    if (mode == QLatin1String("none")) {
        seqIndex_ = idx;
        sequenceHalted_ = false;
        emit log(QStringLiteral("[SINGLE] ") + label + KR(" 없음: ") + item.name);
        return;
    }
    if (mode == QLatin1String("next_step") || mode == QLatin1String("next")) {
        moveToNext(idx);
        return;
    }
    if (mode == QLatin1String("disable_next_step") || mode == QLatin1String("disable_next")) {
        setSequenceItemEnabled(item, false);
        moveToNext(idx);
        return;
    }
    if (mode == QLatin1String("target_image") || mode == QLatin1String("activate_target")) {
        moveToTargetImage(targetItem);
        return;
    }
    if (mode == QLatin1String("disable_target_image") || mode == QLatin1String("disable_next_image")) {
        setSequenceItemEnabled(item, false);
        moveToTargetImage(targetItem);
        return;
    }
    moveToNext(idx);
}

void MacroEngineThread::applyAfterRun(int idx, MacroItem& item) {
    applyProcessing(idx, item, item.afterRun, item.targetItem, KR("성공 후 처리"));
}

void MacroEngineThread::applyFailureRun(int idx, MacroItem& item) {
    applyProcessing(idx, item, item.failureAfterRun, item.failureTargetItem, KR("재시도 실패 후"));
}

// ---------------------------------------------------------------- 재시도
void MacroEngineThread::resetRetryState() {
    retryItemId_.clear();
    retryFailureCount_ = 0;
    retryDueAtMs_ = 0;
}

void MacroEngineThread::prepareRetryState(const MacroItem& item) {
    if (retryItemId_ != item.id) {
        retryItemId_ = item.id;
        retryFailureCount_ = 0;
        retryDueAtMs_ = 0;
    }
}

bool MacroEngineThread::retryReady(const MacroItem& item) {
    prepareRetryState(item);
    return nowMs() >= retryDueAtMs_;
}

void MacroEngineThread::handleSequenceMiss(int idx, MacroItem& item, double similarity) {
    prepareRetryState(item);
    ++retryFailureCount_;
    const int retriesUsed = qMax(0, retryFailureCount_ - 1);
    const int maxRetries = qMax(-1, item.maxRetries);
    const QString sim = QString::number(similarity, 'f', 3);

    if (maxRetries >= 0 && retriesUsed >= maxRetries) {
        emit log(QStringLiteral("[SINGLE] ") + item.name + KR(" 인식 실패 / 유사도 ") + sim + KR(" / 최대 재시도 ") +
                 QString::number(maxRetries) + KR("회 도달"));
        resetRetryState();
        applyFailureRun(idx, item);
        return;
    }
    const int retryNo = retriesUsed + 1;
    const int intervalMs = qMax(0, item.retryIntervalMs);
    retryDueAtMs_ = nowMs() + intervalMs;
    const QString limitText = maxRetries == -1 ? KR("계속 시도") : QString::number(maxRetries);
    emit log(QStringLiteral("[SINGLE] ") + item.name + KR(" 인식 실패 / 유사도 ") + sim + QStringLiteral(" / ") +
             QString::number(intervalMs) + KR("ms 후 재시도 ") + QString::number(retryNo) + QLatin1Char('/') + limitText);
}

// ---------------------------------------------------------------- 액션 실행
void MacroEngineThread::executeAction(const MacroAction& action, const std::optional<QPoint>& center) {
    const QString& kind = action.type;
    const QJsonObject& p = action.params;
    auto num = [&](const char* key, int def) { return p.value(QLatin1String(key)).toInt(def); };

    if (kind == QLatin1String("stop_macro")) {
        emit log(KR("[ACTION] 매크로 종료 액션 실행"));
        stopRequested_ = true;
    } else if (kind == QLatin1String("click_center")) {
        if (!center.has_value()) {
            emit log(KR("[ACTION] 이미지 중심 좌표가 없어 클릭을 건너뜁니다."));
            return;
        }
        backend_->tap(center->x(), center->y());
        emit log(KR("[ACTION] 이미지 중심 클릭 (%1, %2)").arg(center->x()).arg(center->y()));
    } else if (kind == QLatin1String("click_xy")) {
        const int x = num("x", 0), y = num("y", 0);
        backend_->tap(x, y);
        emit log(KR("[ACTION] 좌표 클릭 (%1, %2)").arg(x).arg(y));
    } else if (kind == QLatin1String("hold")) {
        const int x = num("x", 0), y = num("y", 0), ms = num("duration_ms", 1000);
        backend_->hold(x, y, ms);
        emit log(KR("[ACTION] 홀드 (%1, %2) / %3ms").arg(x).arg(y).arg(ms));
    } else if (kind == QLatin1String("swipe") || kind == QLatin1String("drag")) {
        const int x1 = num("x1", 0), y1 = num("y1", 0), x2 = num("x2", 0), y2 = num("y2", 0), ms = num("duration_ms", 300);
        backend_->swipe(x1, y1, x2, y2, ms);
        emit log(KR("[ACTION] %1 (%2,%3) → (%4,%5) / %6ms").arg(kind).arg(x1).arg(y1).arg(x2).arg(y2).arg(ms));
    } else if (kind == QLatin1String("wait")) {
        const int ms = num("duration_ms", 500);
        emit log(KR("[ACTION] 대기 %1ms").arg(ms));
        sleepInterruptible(qMax(0, ms));
    } else if (kind == QLatin1String("keyevent")) {
        const int keycode = num("keycode", 4);
        QString keyName = p.value(QStringLiteral("key_name")).toString();
        if (keyName.isEmpty()) keyName = KR("키 %1").arg(keycode);
        backend_->keyevent(keycode);
        emit log(KR("[ACTION] 키 입력: ") + keyName);
    } else if (kind == QLatin1String("text")) {
        const QString value = p.value(QStringLiteral("text")).toString();
        backend_->text(value);
        emit log(KR("[ACTION] 텍스트 입력: ") + value);
    } else if (kind == QLatin1String("enable_target") || kind == QLatin1String("disable_target")) {
        const bool enabled = kind == QLatin1String("enable_target");
        struct Entry { QString name, type, listKind; };
        QList<Entry> entries;
        const QJsonValue rawTargets = p.value(QStringLiteral("targets"));
        if (rawTargets.isArray() && !rawTargets.toArray().isEmpty()) {
            for (const QJsonValue& v : rawTargets.toArray()) {
                if (!v.isObject()) continue;
                const QJsonObject e = v.toObject();
                const QString tName = e.value(QStringLiteral("target_name")).toString().trimmed();
                if (tName.isEmpty()) continue;
                QString tType = e.value(QStringLiteral("target_type")).toString().trimmed();
                if (tType.isEmpty()) tType = QStringLiteral("item");
                entries.append({tName, tType, e.value(QStringLiteral("list_kind")).toString().trimmed()});
            }
        }
        if (entries.isEmpty()) {
            const QString rawNames = p.value(QStringLiteral("target_name")).toString().trimmed();
            QString defType = p.value(QStringLiteral("target_type")).toString().trimmed();
            if (defType.isEmpty()) defType = QStringLiteral("item");
            const QString defList = p.value(QStringLiteral("list_kind")).toString().trimmed();
            for (const QString& part : rawNames.split(QLatin1Char(','))) {
                const QString tName = part.trimmed();
                if (!tName.isEmpty()) entries.append({tName, defType, defList});
            }
        }
        const QString state = enabled ? KR("활성화") : KR("비활성화");
        if (entries.isEmpty()) {
            emit log(KR("[ACTION] 대상이 지정되지 않음 (") + state + QLatin1Char(')'));
            return;
        }
        for (const Entry& entry : entries) {
            int changed = 0;
            struct Group { QString kind; QList<MacroItem>* items; };
            QList<Group> groups;
            if (entry.listKind == QLatin1String("sequence")) groups.append({QStringLiteral("sequence"), &sequence_});
            else if (entry.listKind == QLatin1String("always")) groups.append({QStringLiteral("always"), &always_});
            else groups = {{QStringLiteral("sequence"), &sequence_}, {QStringLiteral("always"), &always_}};

            if (entry.type == QLatin1String("folder")) {
                for (const Group& g : groups) {
                    int groupChanged = 0;
                    for (MacroItem& item : *g.items) {
                        if (sameKey(item.folder, entry.name)) {
                            item.folderEnabled = enabled;
                            ++changed;
                            ++groupChanged;
                        }
                    }
                    if (groupChanged) emit targetEnabledChanged(g.kind, QStringLiteral("folder"), entry.name, enabled);
                }
            } else {
                for (const Group& g : groups) {
                    for (MacroItem& item : *g.items) {
                        if (sameKey(item.name, entry.name)) {
                            item.enabled = enabled;
                            ++changed;
                            emit targetEnabledChanged(g.kind, QStringLiteral("item"), item.name, enabled);
                        }
                    }
                }
            }
            if (changed) emit log(QStringLiteral("[ACTION] ") + entry.name + QLatin1Char(' ') + state);
            else emit log(KR("[ACTION] 대상 없음: ") + entry.name + QStringLiteral(" (") + state + QLatin1Char(')'));
        }
    }
}

bool MacroEngineThread::executeItem(const QString& listName, const MacroItem& item, double similarity,
                                    const std::optional<QPoint>& center) {
    emit itemHit(listName, item.id, similarity);
    const QString listLabel = listName == QLatin1String("sequence") ? QStringLiteral("SINGLE")
                              : listName == QLatin1String("always") ? QStringLiteral("CYCLE")
                                                                    : listName.toUpper();
    if (item.itemType == QLatin1String("empty"))
        emit log(QLatin1Char('[') + listLabel + KR("] 빈 작업 실행: ") + item.name);
    else
        emit log(QLatin1Char('[') + listLabel + QStringLiteral("] ") + item.name + KR(" 발견 / 유사도 ") +
                 QString::number(similarity, 'f', 3));
    for (const MacroAction& action : item.actions) {
        if (stopRequested_) break;
        executeAction(action, center);
    }
    return !stopRequested_;
}

// ---------------------------------------------------------------- 메인 루프
void MacroEngineThread::run() {
    emit stateChanged(QStringLiteral("running"));
    emit log(KR("[INFO] 매크로 실행 시작"));
    if (sequenceHalted_ && !sequence_.isEmpty()) emit log(KR("[INFO] 시작 단계가 단일 활성 리스트 범위를 벗어났습니다."));
    templateCache_.clear();
    try {
        while (!stopRequested_) {
            if (paused_) {
                QThread::msleep(100);
                continue;
            }
            cv::Mat screen = backend_->screencap();

            bool handledAlways = false;
            for (int i = 0; i < always_.size(); ++i) {
                if (stopRequested_) break;
                MacroItem& item = always_[i];
                if (!item.enabled || !item.folderEnabled) continue;
                if (handledAlways) screen = backend_->screencap();
                const MatchResult m = matchTemplateFor(screen, item);
                if (m.found) {
                    if (executeItem(QStringLiteral("always"), item, m.similarity, m.center)) {
                        handledAlways = true;
                        applyAlwaysAfterRun(always_[i]);
                    }
                }
            }
            if (stopRequested_) break;
            if (handledAlways) {
                sleepInterruptible(scanDelayMs_);
                continue;
            }

            const int idx = nextEnabledSequenceIndex();
            if (idx < 0) {
                sleepInterruptible(scanDelayMs_);
                continue;
            }
            seqIndex_ = idx;
            MacroItem& item = sequence_[idx];
            emit currentStepChanged(item.id);
            if (!retryReady(item)) {
                sleepInterruptible(scanDelayMs_);
                continue;
            }
            const MatchResult m = matchTemplateFor(screen, item);
            if (m.found && executeItem(QStringLiteral("sequence"), item, m.similarity, m.center)) {
                resetRetryState();
                applyAfterRun(idx, sequence_[idx]);
            } else if (!m.found) {
                handleSequenceMiss(idx, sequence_[idx], m.similarity);
            }
            sleepInterruptible(scanDelayMs_);
        }
    } catch (const AdbError& exc) {
        emit log(QStringLiteral("[ERROR] ") + exc.message);
    } catch (const cv::Exception& exc) {
        emit log(KR("[ERROR] 실행 중 예외: ") + QString::fromUtf8(exc.what()));
    } catch (const std::exception& exc) {
        emit log(KR("[ERROR] 실행 중 예외: ") + QString::fromUtf8(exc.what()));
    }
    emit stateChanged(QStringLiteral("stopped"));
    emit log(KR("[INFO] 매크로 실행 종료"));
}
