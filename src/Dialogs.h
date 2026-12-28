#pragma once
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <functional>
#include <optional>
#include <opencv2/core.hpp>

#include "AdbBackend.h"
#include "Models.h"

class QScrollArea;
class QSettings;

bool runAdbTask(QWidget* parent, const QString& message, const std::function<void()>& task);

// 처음 표시될 때 내용이 잘리지 않도록 크기를 내용에 맞춰 키우는 다이얼로그
class FitDialog : public QDialog {
    Q_OBJECT
public:
    using QDialog::QDialog;
protected:
    void showEvent(QShowEvent* event) override;
private:
    bool fitDone_ = false;
};

class LogWindow : public FitDialog {
    Q_OBJECT
public:
    explicit LogWindow(QWidget* parent = nullptr);
    void append(const QString& text);
private:
    QPlainTextEdit* edit_;
    QString lastMissItem_;
    int lastMissCount_ = 0;
};

class ImageViewer : public QDialog {
    Q_OBJECT
public:
    ImageViewer(const QString& path, QWidget* parent = nullptr);
};

class RegionLabel : public QLabel {
    Q_OBJECT
public:
    RegionLabel(const QPixmap& pixmap, const QSize& originalSize, QWidget* parent = nullptr);
    std::optional<QRect> originalRect() const;
signals:
    void selectionChanged();
protected:
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
private:
    QRect displayRect() const;
    QSize originalSize_;
    bool dragging_ = false;
    QPoint start_, end_;
};

class RegionDialog : public QDialog {
    Q_OBJECT
public:
    RegionDialog(const cv::Mat& image, const QString& title = QString(), QWidget* parent = nullptr,
                 QSettings* captureSettings = nullptr);
    std::optional<QRect> resultRect;
private:
    QSize setupCaptureWindow(const QSize& imageSize, QScrollArea* scroll, QSettings& settings);
    void onSelectionChanged();
    void acceptSelection();
    RegionLabel* regionLabel_;
    QLabel* info_;
};

class ScreenPointLabel : public QLabel {
    Q_OBJECT
public:
    ScreenPointLabel(const QPixmap& pixmap, const QSize& originalSize, int maxPoints = 1, QWidget* parent = nullptr);
    void setPoints(const QList<QPoint>& points);
    QList<QPoint> points;
signals:
    void pointsChanged();
protected:
    void mousePressEvent(QMouseEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
private:
    QPoint displayPoint(const QPoint& p) const;
    QSize originalSize_;
    int maxPoints_;
};

class PointPickerDialog : public QDialog {
    Q_OBJECT
public:
    PointPickerDialog(const cv::Mat& image, int pointCount = 1, const QList<QPoint>& initial = QList<QPoint>(),
                      QWidget* parent = nullptr);
    QList<QPoint> resultPoints;
private:
    void updateInfo();
    void acceptPoints();
    int pointCount_;
    ScreenPointLabel* pointLabel_;
    QLabel* info_;
};

class RoiNumberDialog : public FitDialog {
    Q_OBJECT
public:
    explicit RoiNumberDialog(const std::optional<QRect>& roi = std::nullopt, QWidget* parent = nullptr);
    std::optional<QRect> resultRoi;
private:
    void acceptValues();
    QList<QLineEdit*> edits_;
};

// 활성화/비활성화 액션의 대상 후보
struct TargetOption {
    QString display, name, type, listKind;
};

class ActionDialog : public FitDialog {
    Q_OBJECT
public:
    ActionDialog(const std::optional<MacroAction>& action, AdbBackend* backend, const QList<TargetOption>& targetOptions,
                 QWidget* parent = nullptr);
    MacroAction getAction() const;

private:
    QString currentKind() const;
    void setRowVisible(QWidget* field, bool visible);
    void updateVisibility();
    void updateCoordLabel();
    void addSelectedTarget();
    void resolveTargets(QList<QJsonObject>& resolved, QStringList& unknown) const;
    void pickCoordinates();
    void acceptAction();
    bool eventFilter(QObject* obj, QEvent* event) override;
    void selectSpinBoxNumber(QSpinBox* spin);

    AdbBackend* backend_;
    QList<TargetOption> targetOptions_;
    MacroAction action_;
    QList<QPoint> points_;

    QListWidget* kindList_;
    QGroupBox* detailGroup_;
    QFormLayout* form_;
    QLabel* centerInfoLabel_;
    QWidget* coordWidget_;
    QLabel* coordLabel_;
    QPushButton* coordPick_;
    QSpinBox* duration_;
    QComboBox* keyCombo_;                     // 앱플레이어 키입력: 동작
    QKeySequenceEdit* appPlayerShortcutEdit_; // 앱플레이어 키입력: 키 입력
    QSpinBox* holdDuration_;                  // 앱플레이어 키입력: 유지시간 (기본 60ms)
    QLabel* appPlayerShortcutHint_;
    QLineEdit* textInput_;
    QWidget* targetWidget_;
    QLineEdit* targetText_;
    QComboBox* targetCombo_;
    QPushButton* targetAddBtn_;
};

// 앱플레이어 및 ADB 통합 설정 창
class PlayerAdbSettingsDialog : public FitDialog {
    Q_OBJECT
public:
    struct Result {
        QString playerKey;
        QString endpoint;
        QString adbMode;   // auto | manual
        QString adbPath;
    };

    PlayerAdbSettingsDialog(AdbBackend* backend, const QString& playerKey, const QString& endpoint, QWidget* parent = nullptr);
    Result resultSettings() const;

private:
    QString selectedPlayerKey() const;
    void refreshDevices(bool silent, const QString* preserveEndpoint = nullptr);
    void browseAdb();
    void searchAdb();
    void applyCandidate();
    void updateAdbEnabled();
    void acceptSettings();

    AdbBackend* backend_;
    QComboBox* playerCombo_;
    QComboBox* deviceCombo_;
    QComboBox* modeCombo_;
    QLineEdit* pathEdit_;
    QPushButton* browseBtn_;
    QComboBox* candidatesCombo_;
};
