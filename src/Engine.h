#pragma once
#include <QHash>
#include <QList>
#include <QPoint>
#include <QThread>
#include <atomic>
#include <opencv2/core.hpp>
#include <optional>

#include "AdbBackend.h"
#include "Models.h"

struct MatchResult {
    bool found = false;
    double similarity = 0.0;
    std::optional<QPoint> center;
};

class MacroEngineThread : public QThread {
    Q_OBJECT
public:
    MacroEngineThread(AdbBackend* backend, const QList<MacroItem>& sequence, const QList<MacroItem>& always,
                      int scanDelayMs = 250, int startStep = 1, QObject* parent = nullptr);

    void requestStop();
    void setPaused(bool paused);

signals:
    void log(const QString& text);
    void stateChanged(const QString& state);                     // running | paused | stopped
    void itemHit(const QString& listName, const QString& itemId, double similarity);
    void targetEnabledChanged(const QString& listKind, const QString& targetType, const QString& targetName, bool enabled);
    void currentStepChanged(const QString& itemId);               // 현재 검사 중인 단일 활성 리스트 항목 id

protected:
    void run() override;

private:
    MatchResult matchTemplateFor(const cv::Mat& screen, const MacroItem& item);
    void sleepInterruptible(int ms);

    int nextEnabledSequenceIndex() const;                         // -1 = 없음
    int nearestEnabledBelow(int currentIdx, bool imageOnly = false) const;
    int resolveSequenceTarget(const QString& target) const;
    void setSequenceItemEnabled(MacroItem& item, bool enabled);
    void setTargetsEnabledByNames(const QStringList& names, bool enabled);
    void applyAlwaysAfterRun(const MacroItem& item);
    void moveToNext(int idx, bool imageOnly = false);
    bool moveToTargetImage(const QString& targetItem);
    void applyProcessing(int idx, MacroItem& item, const QString& mode, const QString& targetItem, const QString& label);
    void applyAfterRun(int idx, MacroItem& item);
    void applyFailureRun(int idx, MacroItem& item);

    void resetRetryState();
    void prepareRetryState(const MacroItem& item);
    bool retryReady(const MacroItem& item);
    void handleSequenceMiss(int idx, MacroItem& item, double similarity);

    void executeAction(const MacroAction& action, const std::optional<QPoint>& center);
    bool executeItem(const QString& listName, const MacroItem& item, double similarity, const std::optional<QPoint>& center);

    AdbBackend* backend_;
    QList<MacroItem> sequence_;
    QList<MacroItem> always_;
    int scanDelayMs_;
    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> paused_{false};
    int seqIndex_ = 0;
    bool sequenceHalted_ = false;
    QString retryItemId_;
    int retryFailureCount_ = 0;
    qint64 retryDueAtMs_ = 0;
    QHash<QString, cv::Mat> templateCache_;
};
