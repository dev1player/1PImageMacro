#pragma once
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPointer>
#include <QPersistentModelIndex>
#include <QSet>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QSize>
#include <QSpinBox>
#include <QSplitter>
#include <QTimer>
#include <optional>
#include <memory>
class MacroRecorder;

#include "ActionListWidget.h"
#include "AdbBackend.h"
#include "Dialogs.h"
#include "Engine.h"
#include "MacroTreeWidget.h"
#include "Models.h"
#include "SettingsDialog.h"

namespace Ui {
class MainWindow;
}

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow();
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent* event) override;
    bool eventFilter(QObject* obj, QEvent* event) override;

private:
    struct CurrentMacro {
        std::optional<MacroItem> macro;
        MacroTreeWidget* list = nullptr;
    };
    struct RoiParse {
        enum Kind { Empty, Invalid, Valid } kind = Empty;
        QRect rect;
    };

    // ----- UI 구성 -----
    void buildUi();
    void connectSignals();
    void resizeToMinimum();
    void setMiniMode(bool mini);
    QByteArray fullGeometry_;
    QSize fullMinimum_;
    bool mini_ = false;

    // ----- 설정 / 장치 -----
    void loadAppSettings();
    void loadShortcuts();
    void saveShortcuts();
    void applyShortcuts();
    void showSettings();
    void updateConnectButtonState(bool connected);
    void showPlayerAdbSettings();
    QString selectedPlayerKey() const;
    bool establishConnection();
    void saveConnectionSettings(const QString& player, const QString& endpoint);
    void connectDevice();

    // ----- 프로젝트 파일 -----
    bool chooseProjectFile();
    bool ensureProjectFolder();
    void newMacro();
    static QString safeFileStem(const QString& name);
    QString uniquePathInProject(const QString& filename) const;
    QString copyImageIntoProject(const QString& sourcePath);
    void localizeAllImages();
    QJsonObject projectJsonForSave();
    MacroProject buildProject();
    bool writeProjectFile(const QJsonObject& data);
    bool saveProject(bool silent = false);
    bool confirmProjectChange();
    void markSaved();
    void loadProject();

    // ----- 리스트 / 속성 -----
    int startStep() const;
    void normalizeStartStepInput();
    void onSelectionChanged(MacroTreeWidget* source);
    CurrentMacro currentMacroAndList() const;
    bool isMacroNameAvailable(MacroTreeWidget* sourceList, QTreeWidgetItem* excludeItem, const QString& name) const;
    void normalizeAllNames();
    void refreshTargetItemOptions();
    void configureAfterRunCombo(bool isSequence);
    void addSelectedAlwaysTarget();
    void onAfterRunChanged();
    void updateAfterRunControls();
    void captureIntoList(MacroTreeWidget* target);
    void addEmpty(MacroTreeWidget* target);
    void addFolder(MacroTreeWidget* target);
    static QString roiToText(const std::optional<QRect>& roi);
    RoiParse parseRoiText(const QString& text, bool showError);
    void loadProperties();
    void setPropertyEnabled(bool enabled, bool image = true, bool sequence = false);
    static QString formatDecimal(double value);
    void scheduleSaveProperties();
    void flushPendingPropertySave();
    void saveThresholdText();
    void saveRoiText();
    void saveProperties();
    void inputRoiNumbers();
    void selectRoi();

    // ----- 액션 -----
    void renderActions(const QList<MacroAction>& actions);
    QString actionSummary(const MacroAction& action) const;
    QList<TargetOption> actionTargetOptions() const;
    void addAction();
    void editAction();
    void copyAction();
    std::optional<MacroAction> actionFromClipboard() const;
    void pasteActionShortcut();
    void pasteAction();
    void deleteAction();
    void applyActionOrder();

    // ----- 실행 -----
    void toggleRecording();
    void appendRecording(MacroAction action, int wait, const QImage& image, QRect roi, QSize resolution);
    qint64 recordNumber_ = 0;
    void finishRecording();
    std::unique_ptr<MacroRecorder> recorder_;
    QTreeWidgetItem* recordedItem_ = nullptr;
    QString recordingError_;
    void startMacro();
    void togglePause();
    void stopMacro();
    void onEngineState(const QString& state);
    void onTargetEnabledChanged(const QString& listKind, const QString& targetType, const QString& targetName, bool enabled);
    void onCurrentStepChanged(const QString& itemId);
    void showLog();
    void showHelp();
    void writeLog(const QString& text);
    void markDirty();

    static QString exceptionText(const std::exception& exc);

    Ui::MainWindow* ui_ = nullptr;   // MainWindow.ui (Qt Designer)
    AdbBackend backend_;
    QSettings settings_;
    QPointer<MacroEngineThread> engine_;
    QString projectPath_, projectFolder_;
    QSize projectResolution_;
    std::optional<MacroAction> copiedAction_;
    QString playerKey_ = QStringLiteral("auto");
    QString deviceEndpoint_;
    bool dirty_ = false;
    bool closing_ = false;
    QSet<QString> localImages_;
    QPersistentModelIndex propertyIndex_;
    MacroTreeWidget* propertyTree_ = nullptr;
    bool updatingProperties_ = false;
    bool synchronizingSelection_ = false;
    bool savingProperties_ = false;   // saveProperties 중에는 패널을 다시 로드하지 않는다
    QTimer* propertySaveTimer_ = nullptr;
    LogWindow* logWindow_ = nullptr;

    QWidget* form_ = nullptr;
    QPushButton *connectBtn_, *playerSettingsBtn_, *newBtn_, *saveBtn_, *loadBtn_, *logBtn_, *helpBtn_;
    QPushButton *startBtn_, *pauseBtn_, *stopBtn_, *captureBtn_;
    QLabel* startStepLabel_;
    QLineEdit* startStepEdit_;
    QSplitter* bodySplitter_;
    MacroTreeWidget *sequenceList_, *alwaysList_;
    QPushButton *seqAddEmpty_, *seqAddFolder_, *alwaysAddEmpty_, *alwaysAddFolder_;
    QLabel* selectionLabel_;
    QPushButton *actionAdd_, *actionEdit_, *actionCopy_, *actionDel_;
    ActionListWidget* actionList_;
    QGroupBox *successGroup_, *retryGroup_, *searchGroup_;
    QLabel *afterRunLabel_, *targetItemLabel_, *failureAfterRunLabel_, *failureTargetItemLabel_;
    QLabel *retryIntervalLabel_, *maxRetriesLabel_, *thresholdLabel_, *roiLabel_;
    QComboBox *afterRunCombo_, *targetItemCombo_, *failureAfterRunCombo_, *failureTargetItemCombo_;
    QSpinBox *retryIntervalSpin_, *maxRetriesSpin_;
    QLineEdit *thresholdEdit_, *roiEdit_, *targetItemText_;
    QPushButton *roiInputBtn_, *roiSelectBtn_, *targetAddBtn_;
    QComboBox* targetSearchCombo_;
    QShortcut* actionPasteShortcut_ = nullptr;
    QList<ShortcutEntry> shortcuts_;
    QList<QShortcut*> activeShortcuts_;
};
