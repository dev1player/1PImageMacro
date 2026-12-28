#include "Engine.h"

#include "Common.h"
#include "ImageIO.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonValue>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

namespace {
qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }
bool sameKey(const QString& a, const QString& b) { return a.trimmed().compare(b.trimmed(), Qt::CaseInsensitive) == 0; }
}  // namespace

MacroEngineThread::MacroEngineThread(AdbBackend* backend, const QList<MacroItem>& sequence, const QList<MacroItem>& always,
                                     int scanDelayMs, int startStep, QObject* parent, int repeatCount)
    : QThread(parent), repeatCount_(qMax(1, repeatCount)), backend_(backend), sequence_(sequence), always_(always), scanDelayMs_(qMax(40, scanDelayMs)) {
    const int startIdx = qMax(0, startStep - 1);
    seqIndex_ = startIdx;
    sequenceHalted_ = !sequence_.isEmpty() && startIdx >= sequence_.size();
}

void MacroEngineThread::requestStop() {
    stopRequested_ = true;
    requestInterruption();
}

void MacroEngineThread::setPaused(bool paused) {
    paused_ = paused;
    emit stateChanged(paused ? QStringLiteral("paused") : QStringLiteral("running"));
}

bool MacroEngineThread::waitWhilePaused() {
    while (paused_ && !stopRequested_) QThread::msleep(30);
    return !stopRequested_ && !roundEnded_;
}

void MacroEngineThread::sleepInterruptible(int ms) {
    QElapsedTimer timer;
    timer.start();
    while (!stopRequested_) {
        const int remaining = ms - static_cast<int>(timer.elapsed());
        if (remaining <= 0) return;
        if (paused_) {
            if (!waitWhilePaused()) return;
            ms = remaining;
            timer.restart();
        } else {
            QThread::msleep(qMin(30, remaining));
        }
    }
}

// ---------------------------------------------------------------- 템플릿 매칭
MatchResult MacroEngineThread::matchTemplateFor(const cv::Mat& screen, const MacroItem& item, bool showSearch) {
    MatchResult r;
    if (item.itemType == QLatin1String("empty")) {
        if (showSearch) emit recognitionArea({}, {}, {});
        r.found = true;
        r.similarity = 1.0;
        return r;
    }
    const cv::Mat tpl = templateCache_.value(item.imagePath);
    if (screen.empty()) return r;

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
    const QSize resolution(screen.cols, screen.rows);
    const QRect area(x0, y0, search.cols, search.rows);
    if (showSearch) emit recognitionArea(resolution, area, {});
    if (tpl.empty() || tpl.rows > search.rows || tpl.cols > search.cols) return r;

    cv::Mat result;
    cv::matchTemplate(search, tpl, result, cv::TM_CCOEFF_NORMED);
    double maxVal = 0.0;
    cv::Point maxLoc;
    cv::minMaxLoc(result, nullptr, &maxVal, nullptr, &maxLoc);
    r.center = QPoint(x0 + maxLoc.x + tpl.cols / 2, y0 + maxLoc.y + tpl.rows / 2);
    r.similarity = maxVal;
    r.found = maxVal >= item.threshold;
    if (r.found) emit recognitionArea(resolution, area, QRect(x0 + maxLoc.x, y0 + maxLoc.y, tpl.cols, tpl.rows));
    return r;
}

// ---------------------------------------------------------------- 단일 활성 / 전체 순환 이동 로직
bool MacroEngineThread::hasActiveAlways() const {
    for (const MacroItem& item : always_)
        if (item.enabled && item.folderEnabled) return true;
    return false;
}

int MacroEngineThread::nextEnabledSequenceIndex() const {
    if (sequence_.isEmpty() || sequenceHalted_) return -1;
    if (seqIndex_ < 0 || seqIndex_ >= sequence_.size()) return -1;
    for (int idx = seqIndex_; idx < sequence_.size(); ++idx) {
        const MacroItem& item = sequence_[idx];
        if (item.enabled && item.folderEnabled) return idx;
    }
    return -1;
}

int MacroEngineThread::nearestEnabledBelow(int currentIdx) const {
    for (int idx = currentIdx + 1; idx < sequence_.size(); ++idx) {
        const MacroItem& item = sequence_[idx];
        if (item.enabled && item.folderEnabled) return idx;
    }
    return -1;
}

int MacroEngineThread::resolveSequenceTarget(const QString& target) const {
    const QString key = target.trimmed();
    if (key.isEmpty()) return -1;
    for (int idx = 0; idx < sequence_.size(); ++idx) {
        const MacroItem& item = sequence_[idx];
        if (sameKey(item.name, key)) return idx;
    }
    return -1;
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
    const QString mode = item.afterRun.trimmed();
    if (mode == QLatin1String("enable_target_image") || mode == QLatin1String("disable_target_image"))
        setTargetsEnabledByNames(item.targetItemsList(), mode == QLatin1String("enable_target_image"));
}

void MacroEngineThread::moveToNext(int idx) {
    const int nextIdx = nearestEnabledBelow(idx);
    if (nextIdx < 0) {
        sequenceHalted_ = true;
        emit log(KR("[SINGLE] 다음 활성 단계 없음: ") + sequence_[idx].name);
        return;
    }
    seqIndex_ = nextIdx;
    sequenceHalted_ = false;
    emit log(KR("[SINGLE] 다음 단계로 이동: ") + sequence_[nextIdx].name);
}

bool MacroEngineThread::moveToTargetImage(const QString& targetItem) {
    const int targetIdx = resolveSequenceTarget(targetItem);
    if (targetIdx < 0) {
        invalidTarget_ = sequenceHalted_ = true;
        emit log(KR("[SINGLE] 대상 이미지를 찾지 못함: ") + (targetItem.isEmpty() ? KR("(미지정)") : targetItem));
        return false;
    }
    const MacroItem& target = sequence_[targetIdx];
    if (!target.enabled || !target.folderEnabled) {
        invalidTarget_ = sequenceHalted_ = true;
        emit log(KR("[SINGLE] 대상 이미지가 비활성화 상태임: ") + target.name);
        return false;
    }
    seqIndex_ = targetIdx;
    sequenceHalted_ = false;
    emit log(KR("[SINGLE] 대상 이미지로 이동: ") + target.name);
    return true;
}

void MacroEngineThread::applyProcessing(int idx, const MacroItem& item, const QString& modeIn, const QString& targetItem) {
    Q_UNUSED(item);
    if (modeIn == QLatin1String("target_image")) {
        moveToTargetImage(targetItem);
        return;
    }
    moveToNext(idx);
}

void MacroEngineThread::applyAfterRun(int idx, const MacroItem& item) {
    applyProcessing(idx, item, item.afterRun, item.targetItem);
}

void MacroEngineThread::applyFailureRun(int idx, const MacroItem& item) {
    applyProcessing(idx, item, item.failureAfterRun, item.failureTargetItem);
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

void MacroEngineThread::handleSequenceMiss(int idx, const MacroItem& item, double similarity) {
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
    if (maxRetries != -1 || retryNo == 1 || retryNo % 10 == 0) {
        emit log(QStringLiteral("[SINGLE] ") + item.name + KR(" 인식 실패 / 유사도 ") + sim + QStringLiteral(" / ") +
                 QString::number(intervalMs) + KR("ms 후 재시도 ") + QString::number(retryNo) + QLatin1Char('/') + limitText);
    }
}

// ---------------------------------------------------------------- 액션 실행
void MacroEngineThread::executeAction(const MacroAction& action, const std::optional<QPoint>& center) {
    const QString& kind = action.type;
    const QJsonObject& p = action.params;
    auto num = [&](const char* key, int def) { return p.value(QLatin1String(key)).toInt(def); };

    if (kind == QLatin1String("stop_macro")) {
        emit log(KR("[ACTION] 매크로 종료 액션 실행"));
        roundEnded_ = true;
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
    } else if (kind == QLatin1String("keyevent")) {   // 앱플레이어 키입력 (동작 / 키 입력 / 유지시간)
        const QString shortcut = p.value(QStringLiteral("shortcut")).toString().trimmed();
        const int holdMs = qMax(0, num("hold_ms", 60));
        if (!shortcut.isEmpty()) {
            const int scKeycode = num("shortcut_keycode", 0);
            const bool scCtrl = p.value(QStringLiteral("shortcut_ctrl")).toBool();
            const bool scAlt = p.value(QStringLiteral("shortcut_alt")).toBool();
            const bool scShift = p.value(QStringLiteral("shortcut_shift")).toBool();
            if (scKeycode <= 0) {
                emit log(KR("[WARN] 지원하지 않는 키라 건너뜁니다: ") + shortcut);
                return;
            }
            QString failReason;
            if (backend_->sendHostKeyInput(scKeycode, scCtrl, scAlt, scShift, holdMs, &failReason)) {
                emit log(KR("[ACTION] 앱플레이어 키입력: %1 (%2ms)").arg(shortcut).arg(holdMs));
                return;
            }
            emit log(KR("[WARN] 호스트 키 전송 실패(%1): %2").arg(shortcut, failReason));
            QList<int> codes;
            if (scCtrl) codes << kKeyCodeCtrl;
            if (scAlt) codes << kKeyCodeAlt;
            if (scShift) codes << kKeyCodeShift;
            if (codes.isEmpty()) {
                backend_->keyevent(scKeycode);
                emit log(KR("[ACTION] 앱플레이어 입력 (단축키/ADB): ") + shortcut);
            } else {
                codes << scKeycode;
                if (backend_->keyCombination(codes)) emit log(KR("[ACTION] 앱플레이어 입력 (단축키/ADB): ") + shortcut);
                else emit log(KR("[WARN] 앱플레이어 창을 찾지 못했고 ADB 조합 키도 지원되지 않습니다: ") + shortcut);
            }
            return;
        }
        const int keycode = num("keycode", 0);
        if (keycode <= 0) {
            emit log(KR("[ACTION] 앱플레이어 입력: 없음 (건너뜀)"));
            return;
        }
        QString keyName = p.value(QStringLiteral("key_name")).toString();
        if (keyName.isEmpty()) keyName = keyNameForCode(keycode);
        backend_->keyevent(keycode);
        emit log(KR("[ACTION] 앱플레이어 입력: ") + keyName);
    }
    else if (kind == QLatin1String("key_input")) {   // 키 입력 (Ctrl / Alt / Shift 조합 가능)
        const int keycode = num("keycode", 0);
        const QString name = keyInputName(p);
        if (keycode <= 0) {
            emit log(KR("[WARN] 키가 지정되지 않아 건너뜁니다."));
            return;
        }
        const bool ctrl = p.value(QStringLiteral("ctrl")).toBool();
        const bool alt = p.value(QStringLiteral("alt")).toBool();
        const bool shift = p.value(QStringLiteral("shift")).toBool();

        // 앱플레이어 자체 단축키 및 게임 키매핑 대응을 위해 Windows 창으로 먼저 전송
        if (backend_->sendHostKeyInput(keycode, ctrl, alt, shift, qMax(0, num("hold_ms", 60)))) {
            emit log(KR("[ACTION] 키 입력 (앱플레이어): ") + name);
            return;
        }

        // 앱플레이어 창을 찾지 못한 경우(실제 기기 등) 기존 ADB 방식으로 대체
        QList<int> codes;
        if (ctrl) codes << kKeyCodeCtrl;
        if (alt) codes << kKeyCodeAlt;
        if (shift) codes << kKeyCodeShift;
        if (codes.isEmpty()) {
            backend_->keyevent(keycode);
            emit log(KR("[ACTION] 키 입력: ") + name);
        }
        else {
            codes << keycode;
            if (backend_->keyCombination(codes)) emit log(KR("[ACTION] 키 입력: ") + name);
            else emit log(KR("[WARN] 이 기기는 조합 키(Ctrl/Alt/Shift) 입력을 지원하지 않아 건너뜁니다 (Android 12 이상 필요): ") + name);
        }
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
        if (!waitWhilePaused()) break;
        executeAction(action, center);
    }
    return !stopRequested_ && !roundEnded_;
}

// ---------------------------------------------------------------- 메인 루프
void MacroEngineThread::run() {
    emit stateChanged(QStringLiteral("running"));
    emit log(KR("[INFO] 매크로 실행 시작"));
    if (sequenceHalted_ && !sequence_.isEmpty()) emit log(KR("[INFO] 시작 단계가 단일 활성 리스트 범위를 벗어났습니다."));
    templateCache_.clear();
    lastNotifiedStepId_.clear();
    try {
        // 실행 중에는 동일한 이미지 파일을 다시 조회하지 않는다.
        for (const auto* list : {&sequence_, &always_}) {
            for (const MacroItem& item : *list) {
                if (!waitWhilePaused()) break;
                if (item.itemType != QLatin1String("image") || templateCache_.contains(item.imagePath)) continue;
                const cv::Mat tpl = imreadUnicode(item.imagePath, cv::IMREAD_COLOR);
                templateCache_.insert(item.imagePath, tpl);
                if (tpl.empty()) emit log(KR("[WARN] 이미지 읽기 실패: ") + item.imagePath);
            }
        }
        const auto initialSequence = sequence_;
        const auto initialAlways = always_;
        auto restoreList = [this](const QString& kind, QList<MacroItem>& items, const QList<MacroItem>& initial) {
            for (int i = 0; i < initial.size(); ++i) {
                const auto& before = initial.at(i);
                const auto& current = items.at(i);
                if (before.enabled != current.enabled)
                    emit targetEnabledChanged(kind, QStringLiteral("item"), before.name, before.enabled);
                if (before.folderEnabled != current.folderEnabled)
                    emit targetEnabledChanged(kind, QStringLiteral("folder"), before.folder, before.folderEnabled);
            }
            items = initial;
        };
        const int start = seqIndex_;
        for (int pass = 1; pass <= repeatCount_ && !stopRequested_; ++pass) {
            if (pass > 1) {
                restoreList(QStringLiteral("sequence"), sequence_, initialSequence);
                restoreList(QStringLiteral("always"), always_, initialAlways);
                seqIndex_ = start;
                sequenceHalted_ = start >= sequence_.size();
                roundEnded_ = false;
                resetRetryState();
                lastNotifiedStepId_.clear();
                sleepInterruptible(scanDelayMs_);
            }
            if (!waitWhilePaused() || (!hasActiveAlways() && nextEnabledSequenceIndex() < 0)) break;
            emit log(KR("[INFO] 매크로 %1 / %2회 실행").arg(pass).arg(repeatCount_));
            runOnce();
            emit recognitionArea({}, {}, {});
            if (invalidTarget_) break;
        }
    } catch (const AdbError& exc) {
        if (!stopRequested_) emit log(QStringLiteral("[ERROR] ") + exc.message);
    } catch (const cv::Exception& exc) {
        emit log(KR("[ERROR] 실행 중 예외: ") + QString::fromUtf8(exc.what()));
    } catch (const std::exception& exc) {
        emit log(KR("[ERROR] 실행 중 예외: ") + QString::fromUtf8(exc.what()));
    }
    emit recognitionArea({}, {}, {});
    emit stateChanged(QStringLiteral("stopped"));
    emit log(KR("[INFO] 매크로 실행 종료"));
}

void MacroEngineThread::runOnce() {
    bool cycleVisible = false;
    while (waitWhilePaused()) {
        if (!hasActiveAlways() && nextEnabledSequenceIndex() < 0) {
            break;
        }

        cv::Mat screen;
        auto ensureScreen = [&]() -> const cv::Mat& {
            if (screen.empty()) screen = backend_->screencap();
            return screen;
        };

        // 1. 전체 순환 리스트: 단일 작업 재시도 대기와 무관하게 매 루프 검사
        bool cycleHit = false;
        for (int i = 0; i < always_.size(); ++i) {
            if (!waitWhilePaused()) break;
            MacroItem& item = always_[i];
            if (!item.enabled || !item.folderEnabled) continue;
            if (item.itemType != QLatin1String("empty")) ensureScreen();
            const MatchResult m = matchTemplateFor(screen, item, false);
            if (m.found) {
                if (m.center) cycleHit = true;
                if (executeItem(QStringLiteral("always"), item, m.similarity, m.center)) {
                    screen.release();   // 액션 실행 후 화면이 바뀌었으므로 다음 순환 항목 검사 시 재캡처
                    applyAlwaysAfterRun(always_[i]);
                }
            }
        }
        if (!waitWhilePaused()) break;

        if (cycleVisible && !cycleHit) emit recognitionArea({}, {}, {});
        cycleVisible = cycleHit;

        // 전체 순환에서 활성 상태가 바뀔 수 있으므로 단일 단계를 다시 결정한다.
        const int idx = nextEnabledSequenceIndex();
        if (idx < 0) {
            sleepInterruptible(scanDelayMs_);
            continue;
        }
        seqIndex_ = idx;
        MacroItem& item = sequence_[idx];
        if (item.id != lastNotifiedStepId_) {
            lastNotifiedStepId_ = item.id;
            emit currentStepChanged(item.id);
        }
        if (!retryReady(item)) {
            sleepInterruptible(scanDelayMs_);
            continue;
        }
        if (item.itemType != QLatin1String("empty")) ensureScreen();
        cycleVisible = false;
        const MatchResult m = matchTemplateFor(screen, item, true);
        if (m.found && executeItem(QStringLiteral("sequence"), item, m.similarity, m.center)) {
            resetRetryState();
            applyAfterRun(idx, sequence_[idx]);
        } else if (!m.found) {
            handleSequenceMiss(idx, sequence_[idx], m.similarity);
        }
        if (!roundEnded_) sleepInterruptible(scanDelayMs_);
    }
}
