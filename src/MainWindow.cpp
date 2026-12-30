#include "MainWindow.h"

#include "Common.h"
#include "MacroRecorder.h"
#include "ImageIO.h"
#include "RecognitionOverlay.h"
#include "Theme.h"
#include "ui_MainWindow.h"

#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QCompleter>
#include <QDateTime>
#include <QDir>
#include <QDoubleValidator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QIntValidator>
#include <QJsonDocument>
#include <QMessageBox>
#include <QPixmap>
#include <QRegularExpression>
#include <QSet>
#include <QSaveFile>
#include <QStatusBar>
#include <QStyle>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>
#include <opencv2/core.hpp>

namespace {
const QString kActionClipboardPrefix = QStringLiteral("1P_Image_Macro_ACTION:");
const QString kMainGeometry = QStringLiteral("window/mainGeometry");
const QString kLastConnection = QStringLiteral("player/lastSuccessfulConnection");

void configureCompleter(QComboBox* combo) {
    if (QCompleter* c = combo->completer()) {
        c->setCaseSensitivity(Qt::CaseInsensitive);
        c->setFilterMode(Qt::MatchContains);
        c->setCompletionMode(QCompleter::PopupCompletion);
    }
}

bool sameKey(const QString& a, const QString& b) { return a.trimmed().compare(b.trimmed(), Qt::CaseInsensitive) == 0; }
}  // namespace

QString MainWindow::exceptionText(const std::exception& exc) {
    if (const auto* e = dynamic_cast<const AdbError*>(&exc)) return e->message;
    return QString::fromUtf8(exc.what());
}

// ================================================================ 생성
MainWindow::MainWindow() : settings_(QStringLiteral("1PImageMacro"), QStringLiteral("1P Image Macro")) {
    setWindowTitle(QStringLiteral("1P Image Macro"));
    logWindow_ = new LogWindow(this);
    propertySaveTimer_ = new QTimer(this);
    propertySaveTimer_->setSingleShot(true);
    propertySaveTimer_->setInterval(150);
    connect(propertySaveTimer_, &QTimer::timeout, this, &MainWindow::saveProperties);

    buildUi();
    loadAppSettings();
    if (deviceEndpoint_.isEmpty()) {
        const QStringList presets = AdbBackend::suggestedEndpoints(selectedPlayerKey());
        if (!presets.isEmpty()) deviceEndpoint_ = presets.first();
    }
    if (!restoreGeometry(settings_.value(kMainGeometry).toByteArray())) resizeToMinimum();
}

MainWindow::~MainWindow() { delete ui_; }

void MainWindow::resizeToMinimum() {
    const QSize hint = minimumSizeHint();
    const QSize formMin = form_ ? form_->minimumSize() : QSize(800, 650);
    resize(qMax(hint.width(), formMin.width()), qMax(hint.height(), formMin.height()));
}

// 화면의 배치/크기/문구는 MainWindow.ui (Qt Designer)에서 편집합니다.
// 여기서는 위젯 포인터 연결과, Designer 로 표현할 수 없는 동작 설정만 합니다.
void MainWindow::buildUi() {
    ui_ = new Ui::MainWindow;
    ui_->setupUi(this);

    // ----- 위젯 포인터 연결 (objectName 은 .ui 와 동일) -----
    form_ = ui_->ImageMacroMainForm;
    connectBtn_ = ui_->connectButton;
    playerSettingsBtn_ = ui_->playerSettingsButton;
    newBtn_ = ui_->newButton;
    saveBtn_ = ui_->saveButton;
    loadBtn_ = ui_->loadButton;
    logBtn_ = ui_->logButton;
    helpBtn_ = ui_->helpButton;
    captureBtn_ = ui_->captureButton;
    startStepLabel_ = ui_->startStepLabel;
    startStepEdit_ = ui_->startStepEdit;
    startBtn_ = ui_->startButton;
    pauseBtn_ = ui_->pauseButton;
    stopBtn_ = ui_->stopButton;
    bodySplitter_ = ui_->bodySplitter;
    sequenceList_ = ui_->sequenceList;
    alwaysList_ = ui_->alwaysList;
    seqAddEmpty_ = ui_->seqAddEmptyButton;
    seqAddFolder_ = ui_->seqAddFolderButton;
    alwaysAddEmpty_ = ui_->alwaysAddEmptyButton;
    alwaysAddFolder_ = ui_->alwaysAddFolderButton;
    selectionLabel_ = ui_->selectionLabel;
    actionAdd_ = ui_->actionAddButton;
    actionEdit_ = ui_->actionEditButton;
    actionCopy_ = ui_->actionCopyButton;
    actionDel_ = ui_->actionDeleteButton;
    actionList_ = ui_->actionList;
    successGroup_ = ui_->successGroup;
    retryGroup_ = ui_->retryGroup;
    searchGroup_ = ui_->searchGroup;
    afterRunLabel_ = ui_->afterRunLabel;
    targetItemLabel_ = ui_->targetItemLabel;
    failureAfterRunLabel_ = ui_->failureAfterRunLabel;
    failureTargetItemLabel_ = ui_->failureTargetItemLabel;
    retryIntervalLabel_ = ui_->retryIntervalLabel;
    maxRetriesLabel_ = ui_->maxRetriesLabel;
    thresholdLabel_ = ui_->thresholdLabel;
    roiLabel_ = ui_->roiLabel;
    afterRunCombo_ = ui_->afterRunCombo;
    targetItemCombo_ = ui_->targetItemCombo;
    failureAfterRunCombo_ = ui_->failureAfterRunCombo;
    failureTargetItemCombo_ = ui_->failureTargetItemCombo;
    retryIntervalSpin_ = ui_->retryIntervalSpin;
    maxRetriesSpin_ = ui_->maxRetriesSpin;
    thresholdEdit_ = ui_->thresholdEdit;
    roiEdit_ = ui_->roiEdit;
    targetItemText_ = ui_->targetItemText;
    roiInputBtn_ = ui_->roiInputButton;
    roiSelectBtn_ = ui_->roiSelectButton;
    targetAddBtn_ = ui_->targetAddButton;
    targetSearchCombo_ = ui_->targetSearchCombo;

    playerSettingsBtn_->setFixedWidth(playerSettingsBtn_->sizeHint().width());
    ui_->repeatSpin->setFixedSize(startStepEdit_->size());
    ui_->repeatSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    ui_->repeatSpin->setStyleSheet(QStringLiteral("QSpinBox { padding: 3px 1px; }"));
    ui_->repeatSpin->setAlignment(Qt::AlignCenter);
    ui_->restoreButton->setFixedHeight(stopBtn_->height());
    ui_->restoreButton->hide();
    ui_->runStatus->setSizeGripEnabled(false);
    ui_->runStatus->setFixedHeight(stopBtn_->height());
    ui_->runStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    ui_->bottomActionLayout->setStretchFactor(ui_->runStatus, 1);
    connect(ui_->miniButton, &QPushButton::clicked, this, [this] { setMiniMode(true); });
    connect(ui_->restoreButton, &QPushButton::clicked, this, [this] { setMiniMode(false); });
    connect(ui_->settingsButton, &QPushButton::clicked, this, &MainWindow::showSettings);
    connect(ui_->repeatSpin, &QSpinBox::valueChanged, this, &MainWindow::markDirty);

    // ----- 리스트 종류 / 이름 중복 검사 -----
    sequenceList_->listKind = QStringLiteral("sequence");
    alwaysList_->listKind = QStringLiteral("always");
    auto nameCallback = [this](MacroTreeWidget* src, QTreeWidgetItem* ex, const QString& name) { return isMacroNameAvailable(src, ex, name); };
    sequenceList_->nameAvailableCallback = nameCallback;
    alwaysList_->nameAvailableCallback = nameCallback;

    // ----- 분할 비율 (Designer 에서는 지정 불가) -----
    bodySplitter_->setSizes({300, 440});
    bodySplitter_->setStretchFactor(0, 0);
    bodySplitter_->setStretchFactor(1, 1);

    // ----- 입력 검증 / 이벤트 필터 -----
    auto* thresholdValidator = new QDoubleValidator(0.5, 1.0, 6, this);
    thresholdValidator->setNotation(QDoubleValidator::StandardNotation);
    thresholdEdit_->setValidator(thresholdValidator);
    startStepEdit_->setValidator(new QIntValidator(1, 999999, this));
    qApp->installEventFilter(this);

    // ----- 콤보박스: 글자 잘림 방지 + 자동완성 -----
    for (QComboBox* combo : {afterRunCombo_, targetItemCombo_, failureAfterRunCombo_, failureTargetItemCombo_})
        combo->view()->setTextElideMode(Qt::ElideNone);
    for (QLabel* lbl : {afterRunLabel_, targetItemLabel_, failureAfterRunLabel_, failureTargetItemLabel_, retryIntervalLabel_, maxRetriesLabel_})
        lbl->setMinimumWidth(lbl->fontMetrics().horizontalAdvance(lbl->text()) + 12);
    for (QComboBox* combo : {targetItemCombo_, failureTargetItemCombo_, targetSearchCombo_}) configureCompleter(combo);
    if (targetSearchCombo_->lineEdit()) targetSearchCombo_->lineEdit()->setPlaceholderText(KR("대상 이미지 검색 및 선택"));

    // 전체 순환 리스트 선택 시에만 보이는 위젯
    targetItemText_->setVisible(false);
    targetSearchCombo_->setVisible(false);
    targetAddBtn_->setVisible(false);

    // ----- 콤보박스 항목 -----
    configureAfterRunCombo(true);
    failureAfterRunCombo_->addItem(KR("다음 단계로 이동"), QStringLiteral("next_step"));
    failureAfterRunCombo_->addItem(KR("대상 항목으로 이동"), QStringLiteral("target_image"));
    failureAfterRunCombo_->setCurrentIndex(failureAfterRunCombo_->findData(QStringLiteral("next_step")));

    actionPasteShortcut_ = new QShortcut(QKeySequence::Paste, this);
    actionPasteShortcut_->setContext(Qt::WindowShortcut);

    connectSignals();
    loadShortcuts();
    applyShortcuts();
    pauseBtn_->setEnabled(false);
    stopBtn_->setEnabled(false);
    updateAfterRunControls();
}

void MainWindow::setMiniMode(bool mini) {
    if (mini_ == mini) return;
    mini_ = mini;
    if (mini) {
        fullGeometry_ = saveGeometry();
        fullMinimum_ = form_->minimumSize();
        if (isMaximized()) showNormal();
        form_->setMinimumSize(0, 0);
    } else {
        setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
        setMinimumSize(0, 0);
        form_->setMinimumSize(fullMinimum_);
    }
    for (int i = 0; i < ui_->topConnectionLayout->count(); ++i)
        if (auto* w = ui_->topConnectionLayout->itemAt(i)->widget()) w->setVisible(!mini);
    ui_->topConnectionStretch->changeSize(40, mini ? 0 : 20, QSizePolicy::Expanding, QSizePolicy::Minimum);
    ui_->topConnectionLayout->setContentsMargins(0, 0, 0, mini ? 0 : 10);
    ui_->rootLayout->setContentsMargins(mini ? QMargins(6, 3, 6, 10) : QMargins(16, 14, 16, 10));
    ui_->rootLayout->setSpacing(mini ? 0 : 5);
    bodySplitter_->setVisible(!mini);
    captureBtn_->setVisible(!mini);
    ui_->recordButton->setVisible(!mini);
    pauseBtn_->setVisible(!mini);
    ui_->restoreButton->setVisible(mini);
    ui_->runStatus->setVisible(!mini);
    actionPasteShortcut_->setEnabled(!mini && !engine_);
    form_->layout()->activate();
    layout()->activate();
    if (mini) setFixedSize(form_->sizeHint());
    else restoreGeometry(fullGeometry_);
}

void MainWindow::connectSignals() {
    connect(connectBtn_, &QPushButton::clicked, this, &MainWindow::connectDevice);
    connect(playerSettingsBtn_, &QPushButton::clicked, this, &MainWindow::showPlayerAdbSettings);
    connect(startBtn_, &QPushButton::clicked, this, &MainWindow::startMacro);
    connect(pauseBtn_, &QPushButton::clicked, this, &MainWindow::togglePause);
    connect(stopBtn_, &QPushButton::clicked, this, &MainWindow::stopMacro);
    connect(captureBtn_, &QPushButton::clicked, this, [this] { captureIntoList(sequenceList_); });
    connect(ui_->recordButton, &QPushButton::clicked, this, &MainWindow::toggleRecording);
    connect(newBtn_, &QPushButton::clicked, this, &MainWindow::newMacro);
    connect(saveBtn_, &QPushButton::clicked, this, [this] { saveProject(false); });
    connect(loadBtn_, &QPushButton::clicked, this, &MainWindow::loadProject);
    connect(logBtn_, &QPushButton::clicked, this, &MainWindow::showLog);
    connect(helpBtn_, &QPushButton::clicked, this, &MainWindow::showHelp);
    connect(startStepEdit_, &QLineEdit::editingFinished, this, &MainWindow::normalizeStartStepInput);
    connect(startStepEdit_, &QLineEdit::textEdited, this, [this](const QString&) { markDirty(); });

    connect(seqAddEmpty_, &QPushButton::clicked, this, [this] { addEmpty(sequenceList_); });
    connect(seqAddFolder_, &QPushButton::clicked, this, [this] { addFolder(sequenceList_); });
    connect(alwaysAddEmpty_, &QPushButton::clicked, this, [this] { addEmpty(alwaysList_); });
    connect(alwaysAddFolder_, &QPushButton::clicked, this, [this] { addFolder(alwaysList_); });

    for (MacroTreeWidget* lst : {sequenceList_, alwaysList_}) {
        connect(lst, &MacroTreeWidget::currentMacroChanged, this, [this, lst] { onSelectionChanged(lst); });
        connect(lst, &MacroTreeWidget::macrosChanged, this, &MainWindow::markDirty);
        connect(lst, &MacroTreeWidget::macrosChanged, this, &MainWindow::refreshTargetItemOptions);
    }

    connect(actionAdd_, &QPushButton::clicked, this, &MainWindow::addAction);
    connect(actionEdit_, &QPushButton::clicked, this, [this] { editAction(); });
    connect(actionCopy_, &QPushButton::clicked, this, &MainWindow::copyAction);
    connect(actionDel_, &QPushButton::clicked, this, &MainWindow::deleteAction);
    connect(actionList_, &ActionListWidget::editRequested, this, [this] { editAction(); });
    connect(actionList_, &ActionListWidget::copyRequested, this, &MainWindow::copyAction);
    connect(actionList_, &ActionListWidget::pasteRequested, this, &MainWindow::pasteAction);
    connect(actionList_, &ActionListWidget::deleteRequested, this, &MainWindow::deleteAction);
    connect(actionList_, &ActionListWidget::orderChanged, this, &MainWindow::applyActionOrder);
    connect(actionPasteShortcut_, &QShortcut::activated, this, &MainWindow::pasteActionShortcut);

    connect(retryIntervalSpin_, &QSpinBox::valueChanged, this, [this](int) { saveProperties(); });
    connect(maxRetriesSpin_, &QSpinBox::valueChanged, this, [this](int) { saveProperties(); });
    connect(thresholdEdit_, &QLineEdit::textEdited, this, [this](const QString&) { scheduleSaveProperties(); });
    connect(thresholdEdit_, &QLineEdit::editingFinished, this, &MainWindow::saveThresholdText);
    connect(afterRunCombo_, &QComboBox::currentIndexChanged, this, [this](int) { onAfterRunChanged(); });
    connect(failureAfterRunCombo_, &QComboBox::currentIndexChanged, this, [this](int) { onAfterRunChanged(); });
    connect(targetItemCombo_, &QComboBox::currentIndexChanged, this, [this](int) { saveProperties(); });
    connect(failureTargetItemCombo_, &QComboBox::currentIndexChanged, this, [this](int) { saveProperties(); });
    if (targetItemCombo_->lineEdit()) connect(targetItemCombo_->lineEdit(), &QLineEdit::editingFinished, this, [this] { saveProperties(); });
    if (failureTargetItemCombo_->lineEdit()) connect(failureTargetItemCombo_->lineEdit(), &QLineEdit::editingFinished, this, [this] { saveProperties(); });
    connect(targetItemText_, &QLineEdit::editingFinished, this, &MainWindow::flushPendingPropertySave);
    connect(targetItemText_, &QLineEdit::textEdited, this, [this](const QString&) { scheduleSaveProperties(); });
    connect(targetAddBtn_, &QPushButton::clicked, this, &MainWindow::addSelectedAlwaysTarget);
    connect(roiEdit_, &QLineEdit::textEdited, this, [this](const QString&) { scheduleSaveProperties(); });
    connect(roiEdit_, &QLineEdit::editingFinished, this, &MainWindow::saveRoiText);
    connect(roiInputBtn_, &QPushButton::clicked, this, &MainWindow::inputRoiNumbers);
    connect(roiSelectBtn_, &QPushButton::clicked, this, &MainWindow::selectRoi);
}

bool MainWindow::eventFilter(QObject* obj, QEvent* event) {
    if (event->type() == QEvent::ToolTip) return true;
    if (obj == maxRetriesSpin_ && event->type() == QEvent::FocusIn) QTimer::singleShot(0, maxRetriesSpin_, &QSpinBox::selectAll);
    return QMainWindow::eventFilter(obj, event);
}

void MainWindow::configureAfterRunCombo(bool isSequence) {
    const QSignalBlocker blocker(afterRunCombo_);
    afterRunCombo_->clear();
    if (isSequence) {
        afterRunCombo_->addItem(KR("다음 단계로 이동"), QStringLiteral("next_step"));
        afterRunCombo_->addItem(KR("대상 항목으로 이동"), QStringLiteral("target_image"));
    } else {
        afterRunCombo_->addItem(KR("아무것도 안함"), QStringLiteral("none"));
        afterRunCombo_->addItem(KR("대상 이미지 활성화"), QStringLiteral("enable_target_image"));
        afterRunCombo_->addItem(KR("대상 이미지 비활성화"), QStringLiteral("disable_target_image"));
    }
}

void MainWindow::addSelectedAlwaysTarget() {
    const QString raw = targetSearchCombo_->currentText().trimmed();
    if (raw.isEmpty()) return;
    QString canonical = raw;
    for (int i = 0; i < targetSearchCombo_->count(); ++i) {
        const QString t = targetSearchCombo_->itemText(i).trimmed();
        if (!t.isEmpty() && sameKey(t, raw)) {
            canonical = t;
            break;
        }
    }
    QStringList items;
    for (const QString& part : targetItemText_->text().split(QLatin1Char(',')))
        if (!part.trimmed().isEmpty()) items << part.trimmed();
    bool exists = false;
    for (const QString& e : items)
        if (sameKey(e, canonical)) exists = true;
    if (!exists) {
        items << canonical;
        targetItemText_->setText(items.join(QStringLiteral(", ")));
        saveProperties();
    }
    const QSignalBlocker blocker(targetSearchCombo_);
    targetSearchCombo_->setCurrentIndex(0);
    targetSearchCombo_->setCurrentText(QString());
}

int MainWindow::startStep() const {
    bool ok = false;
    const int v = startStepEdit_->text().trimmed().toInt(&ok);
    return ok ? qMax(1, v) : 1;
}

void MainWindow::normalizeStartStepInput() {
    const int value = startStep();
    if (startStepEdit_->text().trimmed() != QString::number(value)) startStepEdit_->setText(QString::number(value));
}

MainWindow::CurrentMacro MainWindow::currentMacroAndList() const {
    if (sequenceList_->currentItem()) return {sequenceList_->currentMacro(), sequenceList_};
    if (alwaysList_->currentItem()) return {alwaysList_->currentMacro(), alwaysList_};
    return {std::nullopt, nullptr};
}

void MainWindow::onSelectionChanged(MacroTreeWidget* source) {
    if (synchronizingSelection_ || savingProperties_) return;
    flushPendingPropertySave();
    synchronizingSelection_ = true;

    if (source->currentItem()) {
        MacroTreeWidget* other = source == sequenceList_ ? alwaysList_ : sequenceList_;
        if (other->currentItem()) {
            const QSignalBlocker sourceBlocker(source);
            const QSignalBlocker otherBlocker(other);
            other->clearSelection();
            other->setCurrentItem(nullptr);
        }
    }

    loadProperties();
    synchronizingSelection_ = false;
}

bool MainWindow::isMacroNameAvailable(MacroTreeWidget* sourceList, QTreeWidgetItem* excludeItem, const QString& name) const {
    const QString key = name.trimmed();
    if (key.isEmpty()) return false;
    QString excludeId;
    if (excludeItem && !MacroTreeWidget::isFolder(excludeItem)) excludeId = MacroTreeWidget::itemMacro(excludeItem).id;
    Q_UNUSED(sourceList);

    auto isSame = [&](QTreeWidgetItem* it) {
        if (it == excludeItem) return true;
        if (excludeId.isEmpty()) return false;
        if (!it->data(MacroTreeWidget::NAME_COL, ROLE_DATA).isValid()) return false;
        return MacroTreeWidget::itemMacro(it).id == excludeId;
    };
    for (MacroTreeWidget* lst : {sequenceList_, alwaysList_}) {
        for (int i = 0; i < lst->topLevelItemCount(); ++i) {
            QTreeWidgetItem* top = lst->topLevelItem(i);
            if (!isSame(top) && sameKey(top->text(MacroTreeWidget::NAME_COL), key)) return false;
            if (MacroTreeWidget::isFolder(top)) {
                for (int j = 0; j < top->childCount(); ++j) {
                    QTreeWidgetItem* child = top->child(j);
                    if (isSame(child)) continue;
                    if (sameKey(child->text(MacroTreeWidget::NAME_COL), key)) return false;
                }
            }
        }
    }
    return true;
}

void MainWindow::normalizeAllNames() {
    QSet<QString> used;
    for (MacroTreeWidget* tree : {sequenceList_, alwaysList_}) {
        const QSignalBlocker blocker(tree);
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            QTreeWidgetItem* top = tree->topLevelItem(i);
            QList<QTreeWidgetItem*> visual = {top};
            if (MacroTreeWidget::isFolder(top))
                for (int j = 0; j < top->childCount(); ++j) visual << top->child(j);
            for (QTreeWidgetItem* item : visual) {
                QString base = item->text(MacroTreeWidget::NAME_COL).trimmed();
                if (base.isEmpty()) base = MacroTreeWidget::isFolder(item) ? KR("폴더") : KR("빈 작업");
                QString candidate = base;
                int n = 2;
                while (used.contains(candidate.toLower())) candidate = QStringLiteral("%1_%2").arg(base).arg(n++);
                used.insert(candidate.toLower());
                item->setText(MacroTreeWidget::NAME_COL, candidate);
                if (!MacroTreeWidget::isFolder(item) && item->data(MacroTreeWidget::NAME_COL, ROLE_DATA).isValid()) {
                    MacroItem m = MacroTreeWidget::itemMacro(item);
                    m.name = candidate;
                    MacroTreeWidget::setItemMacro(item, m);
                }
            }
        }
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            QTreeWidgetItem* folder = tree->topLevelItem(i);
            if (!MacroTreeWidget::isFolder(folder)) continue;
            const QString folderName = folder->text(MacroTreeWidget::NAME_COL);
            for (int j = 0; j < folder->childCount(); ++j) {
                QTreeWidgetItem* child = folder->child(j);
                if (!child->data(MacroTreeWidget::NAME_COL, ROLE_DATA).isValid()) continue;
                MacroItem m = MacroTreeWidget::itemMacro(child);
                m.folder = folderName;
                MacroTreeWidget::setItemMacro(child, m);
            }
        }
        tree->renumberRows();
    }
}

void MainWindow::refreshTargetItemOptions() {
    if (!targetItemCombo_) return;
    // 단일 활성 리스트의 이동 대상 후보 (이미지 항목 + 빈 작업)
    QStringList seqValues;
    QSet<QString> seenSeq;
    for (const MacroItem& m : sequenceList_->macros()) {
        const QString v = m.name.trimmed();
        if (!v.isEmpty() && !seenSeq.contains(v.toLower())) {
            seenSeq.insert(v.toLower());
            seqValues << v;
        }
    }
    auto syncCombo = [](QComboBox* combo, const QStringList& values, const QString& placeholder) {
        QStringList existing;
        for (int i = 1; i < combo->count(); ++i) existing << combo->itemText(i);
        const bool same = combo->count() >= 1 && combo->itemText(0).isEmpty() && existing == values;
        if (!same) {
            const QString current = combo->currentText().trimmed();
            const QSignalBlocker blocker(combo);
            combo->clear();
            combo->addItem(QString());
            combo->addItems(values);
            combo->setCurrentText(current);
        }
        if (combo->lineEdit()) combo->lineEdit()->setPlaceholderText(placeholder);
        configureCompleter(combo);
    };
    for (QComboBox* combo : {targetItemCombo_, failureTargetItemCombo_})
        syncCombo(combo, seqValues, KR("단일 활성 리스트 항목 이름 검색"));
    // 전체 순환 리스트용 후보 (항목 + 폴더)
    QStringList alwaysValues;
    QSet<QString> seenAlways;
    for (const MacroItem& m : alwaysList_->macros()) {
        const QString v = m.name.trimmed();
        if (!v.isEmpty() && !seenAlways.contains(v.toLower())) {
            seenAlways.insert(v.toLower());
            alwaysValues << v;
        }
    }
    for (const QString& f : alwaysList_->folderNames()) {
        const QString v = f.trimmed();
        if (!v.isEmpty() && !seenAlways.contains(v.toLower())) {
            seenAlways.insert(v.toLower());
            alwaysValues << v;
        }
    }
    if (targetSearchCombo_) syncCombo(targetSearchCombo_, alwaysValues, KR("대상 이미지 검색 및 선택"));
}

void MainWindow::onAfterRunChanged() {
    if (updatingProperties_) return;
    updateAfterRunControls();
    saveProperties();
}

void MainWindow::updateAfterRunControls() {
    const CurrentMacro cur = currentMacroAndList();
    const bool isSeq = cur.macro.has_value() && cur.list == sequenceList_;
    const bool isAlways = cur.macro.has_value() && cur.list == alwaysList_;

    const QString afterMode = afterRunCombo_->currentData().toString();
    const bool successTargetMode = (isSeq && afterMode == QLatin1String("target_image")) ||
                                   (isAlways && (afterMode == QLatin1String("enable_target_image") || afterMode == QLatin1String("disable_target_image")));
    const bool failureTargetMode = isSeq && failureAfterRunCombo_->currentData().toString() == QLatin1String("target_image");

    targetItemCombo_->setVisible(!isAlways);
    targetItemCombo_->setEnabled(isSeq && successTargetMode);
    targetItemText_->setVisible(isAlways);
    targetItemText_->setEnabled(isAlways && successTargetMode);
    targetSearchCombo_->setVisible(isAlways);
    targetSearchCombo_->setEnabled(isAlways && successTargetMode);
    targetAddBtn_->setVisible(isAlways);
    targetAddBtn_->setEnabled(isAlways && successTargetMode);
    targetItemLabel_->setEnabled(successTargetMode);
    failureTargetItemCombo_->setEnabled(failureTargetMode);
    failureTargetItemLabel_->setEnabled(failureTargetMode);
}

// ================================================================ 설정 / 장치
void MainWindow::loadAppSettings() {
    playerKey_ = settings_.value(QStringLiteral("player/type"), QStringLiteral("auto")).toString();
    if (!AdbBackend::isKnownPlayer(playerKey_)) playerKey_ = QStringLiteral("auto");
    deviceEndpoint_ = settings_.value(QStringLiteral("player/endpoint"), QString()).toString();
    backend_.setPlayer(playerKey_);
    const QString mode = settings_.value(QStringLiteral("adb/mode"), QStringLiteral("auto")).toString();
    const QString path = settings_.value(QStringLiteral("adb/path"), QString()).toString();
    try {
        if (mode == QLatin1String("manual") && !path.isEmpty() && QFileInfo(path).isFile()) backend_.setManualAdbPath(path);
        else backend_.setManualAdbPath(QString());
    } catch (const std::exception&) {
        backend_.setManualAdbPath(QString());
    }
}


void MainWindow::updateConnectButtonState(bool connected) {
    if (!connectBtn_) return;
    if (connected) {
        connectBtn_->setStyleSheet(QStringLiteral(
            "QPushButton { background-color: #2e7d32; color: white; border: 1px solid #1b5e20; }"
            "QPushButton:hover { background-color: #388e3c; }"
            "QPushButton:pressed { background-color: #1b5e20; }"));
    } else {
        connectBtn_->setStyleSheet(QString());
    }
}

QString MainWindow::selectedPlayerKey() const { return playerKey_.isEmpty() ? QStringLiteral("auto") : playerKey_; }

void MainWindow::showPlayerAdbSettings() {
    backend_.setPlayer(selectedPlayerKey());
    PlayerAdbSettingsDialog dlg(&backend_, selectedPlayerKey(), deviceEndpoint_, this);
    if (dlg.exec() != QDialog::Accepted) return;
    const auto result = dlg.resultSettings();
    try {
        if (result.adbMode == QLatin1String("manual")) {
            backend_.setManualAdbPath(result.adbPath);
            settings_.setValue(QStringLiteral("adb/mode"), QStringLiteral("manual"));
            settings_.setValue(QStringLiteral("adb/path"), result.adbPath);
        } else {
            backend_.setManualAdbPath(QString());
            settings_.setValue(QStringLiteral("adb/mode"), QStringLiteral("auto"));
            settings_.remove(QStringLiteral("adb/path"));
        }
        saveConnectionSettings(result.playerKey, result.endpoint);
        backend_.setPlayer(playerKey_);
        backend_.disconnectDevice();
        updateConnectButtonState(false);
        writeLog(KR("[INFO] 앱플레이어 설정: %1 / %2 (%3)")
                     .arg(AdbBackend::playerLabel(playerKey_), deviceEndpoint_.isEmpty() ? KR("(미지정)") : deviceEndpoint_,
                          backend_.adbStatus()));
    } catch (const std::exception& exc) {
        QMessageBox::critical(this, KR("앱플레이어 설정"), exceptionText(exc));
    }
}

void MainWindow::saveConnectionSettings(const QString& player, const QString& endpoint) {
    const bool changed = playerKey_ != player || deviceEndpoint_ != endpoint;
    playerKey_ = player;
    deviceEndpoint_ = endpoint;
    settings_.setValue(QStringLiteral("player/type"), playerKey_);
    settings_.setValue(QStringLiteral("player/endpoint"), deviceEndpoint_);
    if (!changed || projectPath_.isEmpty()) return;

    // 편집 중인 매크로와 변경 표시를 유지하고 디스크의 연결 정보만 갱신한다.
    QFile file(projectPath_);
    if (!file.open(QIODevice::ReadOnly)) {
        writeLog(KR("[WARN] 매크로 연결 정보 자동 저장 실패: ") + file.errorString());
        return;
    }
    const auto doc = QJsonDocument::fromJson(file.readAll());
    if (file.error() != QFileDevice::NoError || !doc.isObject()) {
        writeLog(KR("[WARN] 매크로 파일을 읽지 못해 연결 정보를 저장하지 못했습니다."));
        return;
    }
    file.close();
    auto data = doc.object();
    data.insert(QStringLiteral("player_type"), playerKey_);
    data.insert(QStringLiteral("adb_endpoint"), deviceEndpoint_);
    writeProjectFile(data);
}

void MainWindow::connectDevice() {
    if (establishConnection())
        QMessageBox::information(this, KR("연결"), KR("앱플레이어에 연결되었습니다.\n%1").arg(deviceEndpoint_));
}

bool MainWindow::establishConnection() {
    QString endpoint = deviceEndpoint_.trimmed();
    const QString playerName = AdbBackend::playerLabel(selectedPlayerKey());
    const auto failureMessage = [&] {
        const QString last = settings_.value(kLastConnection, KR("기록 없음")).toString();
        QString message = KR("앱플레이어에 연결하지 못했습니다. 다른 앱플레이어를 선택해 주세요.\n\n");
        message += KR("연결 시도  ·  ") + playerName;
        if (!endpoint.isEmpty()) message += " / " + endpoint;
        if (!deviceEndpoint_.isEmpty() && deviceEndpoint_ != endpoint)
            message += KR("\n설정된 주소  ·  ") + deviceEndpoint_;
        return message + KR("\n마지막 연결 성공  ·  ") + last;
    };
    try {
        backend_.setPlayer(selectedPlayerKey());
        const QStringList active = AdbBackend::activeEndpoints(playerKey_);
        const bool automatic = playerKey_ == QLatin1String("auto");
        if (automatic) endpoint.clear();
        if (automatic && active.size() > 1) {
            endpoint = QInputDialog::getItem(this, KR("앱플레이어 연결"), KR("연결할 인스턴스를 선택하세요."),
                                             active, 0, false);
            if (endpoint.isEmpty()) return false;
        }
        auto connectSelected = [&] {
            if (automatic && endpoint.isEmpty()) {
                backend_.autoConnect();
                return;
            }
            if (endpoint.isEmpty()) {
                const auto candidates = active + backend_.listDevices() + AdbBackend::suggestedEndpoints(playerKey_);
                if (!candidates.isEmpty()) endpoint = candidates.first();
            }
            backend_.connectDevice(endpoint);
        };
        bool connected = false;
        try {
            connected = runAdbTask(this, KR("앱플레이어에 연결 중…"), connectSelected);
        } catch (const AdbError&) {
            QStringList alternatives = active;
            alternatives.removeAll(endpoint);
            if (endpoint.isEmpty() || alternatives.isEmpty()) throw;
            updateConnectButtonState(false);
            endpoint = QInputDialog::getItem(this, KR("앱플레이어 연결"),
                failureMessage(), alternatives, 0, false);
            if (!endpoint.isEmpty()) connected = runAdbTask(this, KR("앱플레이어에 연결 중…"), connectSelected);
        }
        if (!connected) {
            backend_.disconnectDevice();
            updateConnectButtonState(false);
            return false;
        }
        const QString serial = backend_.deviceSerial();
        saveConnectionSettings(playerKey_, serial);
        updateConnectButtonState(true);
        const QString procName = backend_.targetProcessName();
        QStringList details{playerName};
        const QString title = backend_.targetWindowTitle().simplified();
        if (!title.isEmpty()) details << title;
        if (!procName.isEmpty()) details << procName;
        details << serial << QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
        settings_.setValue(kLastConnection, details.join(QStringLiteral(" / ")));
        const quint32 procPid = backend_.targetPid();
        const QString procInfo = procName.isEmpty()
                                     ? KR("미감지 (실행 시 재탐색)")
                                     : QStringLiteral("%1 (PID %2)").arg(procName).arg(procPid);
        writeLog(KR("[INFO] %1 연결 완료: %2 / 프로세스: %3").arg(playerName, serial, procInfo));
        return true;
    } catch (const std::exception& exc) {
        backend_.disconnectDevice();
        updateConnectButtonState(false);
        QMessageBox prompt(QMessageBox::Warning, KR("앱플레이어 연결"), failureMessage(), QMessageBox::Cancel, this);
        prompt.setTextFormat(Qt::PlainText);
        prompt.setDetailedText(exceptionText(exc));
        prompt.button(QMessageBox::Cancel)->setText(KR("취소"));
        auto* settingsButton = prompt.addButton(KR("앱플레이어 설정"), QMessageBox::AcceptRole);
        prompt.exec();
        if (prompt.clickedButton() == settingsButton) showPlayerAdbSettings();
        return false;
    }
}

// ================================================================ 프로젝트 파일
bool MainWindow::chooseProjectFile() {
    QString startDir = !projectFolder_.isEmpty() ? projectFolder_ : settings_.value(QStringLiteral("project/last_folder"), QString()).toString();
    if (startDir.isEmpty()) startDir = QDir::currentPath();
    const QString defaultName = QDateTime::currentDateTime().toString(QStringLiteral("'macro_'yyyyMMdd_HHmmss'.imacro'"));
    QString path = QFileDialog::getSaveFileName(this, KR("새 매크로 파일 저장"), QDir(startDir).filePath(defaultName),
                                                QStringLiteral("Image Macro (*.imacro);;JSON (*.json)"));
    if (path.isEmpty()) return false;
    if (QFileInfo(path).suffix().isEmpty()) {
        path += QStringLiteral(".imacro");
        if (QFileInfo::exists(path) && QMessageBox::question(this, KR("파일 덮어쓰기"),
                KR("같은 이름의 파일이 있습니다. 덮어쓸까요?\n") + path,
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return false;
    }
    projectPath_ = QFileInfo(path).absoluteFilePath();
    projectFolder_ = QFileInfo(projectPath_).absolutePath();
    localImages_.clear();
    QDir().mkpath(projectFolder_);
    settings_.setValue(QStringLiteral("project/last_folder"), projectFolder_);
    return true;
}

bool MainWindow::ensureProjectFolder() {
    if (!projectPath_.isEmpty() && !projectFolder_.isEmpty() && QDir(projectFolder_).exists()) return true;
    return chooseProjectFile();
}

void MainWindow::newMacro() {
    if (engine_ && engine_->isRunning()) {
        QMessageBox::warning(this, KR("새 매크로"), KR("실행 중인 매크로를 먼저 정지하세요."));
        return;
    }
    if (!confirmProjectChange()) return;
    const QString previousPath = projectPath_, previousFolder = projectFolder_;
    if (!chooseProjectFile()) return;
    MacroProject project;
    project.name = QFileInfo(projectPath_).completeBaseName();
    project.playerType = selectedPlayerKey();
    project.adbEndpoint = deviceEndpoint_;
    if (!writeProjectFile(project.toJson())) {
        projectPath_ = previousPath;
        projectFolder_ = previousFolder;
        return;
    }
    propertySaveTimer_->stop();
    sequenceList_->clear();
    alwaysList_->clear();
    projectResolution_ = QSize();
    startStepEdit_->setText(QStringLiteral("1"));
    ui_->repeatSpin->setValue(1);
    loadProperties();
    markSaved();
    ui_->runStatus->showMessage(KR("새 매크로 파일: ") + projectPath_, 4000);
}

QString MainWindow::safeFileStem(const QString& name) {
    QString stem = QFileInfo(name.trimmed()).completeBaseName();
    stem.replace(QRegularExpression(QStringLiteral("[<>:\"/\\\\|?*]+")), QStringLiteral("_"));
    stem = stem.trimmed();
    while (stem.endsWith(QLatin1Char('.'))) stem.chop(1);
    return stem.isEmpty() ? QStringLiteral("img") : stem;
}

QString MainWindow::uniquePathInProject(const QString& filename) const {
    const QFileInfo base(filename);
    const QString stem = safeFileStem(base.fileName());
    QString suffix = base.suffix().toLower();
    suffix = suffix.isEmpty() ? QStringLiteral(".png") : QLatin1Char('.') + suffix;
    const QDir dir(projectFolder_);
    QString candidate = dir.filePath(stem + suffix);
    int index = 1;
    while (QFileInfo::exists(candidate)) candidate = dir.filePath(QStringLiteral("%1_%2%3").arg(stem).arg(index++).arg(suffix));
    return candidate;
}

QString MainWindow::copyImageIntoProject(const QString& sourcePath) {
    if (!ensureProjectFolder()) return QString();
    const QFileInfo src(sourcePath);
    if (!src.isFile()) return {};
    const QString srcAbs = src.canonicalFilePath().isEmpty() ? src.absoluteFilePath() : src.canonicalFilePath();
    const QString folderAbs = QFileInfo(projectFolder_).canonicalFilePath().isEmpty() ? QFileInfo(projectFolder_).absoluteFilePath()
                                                                                       : QFileInfo(projectFolder_).canonicalFilePath();
    const QString rel = QDir(folderAbs).relativeFilePath(srcAbs);
    if (!rel.startsWith(QLatin1String("..")) && !QDir::isAbsolutePath(rel)) return srcAbs;
    const QString dest = uniquePathInProject(src.fileName());
    if (!QFile::copy(srcAbs, dest)) return QString();
    return QFileInfo(dest).absoluteFilePath();
}

void MainWindow::localizeAllImages() {
    if (projectFolder_.isEmpty()) return;
    for (MacroTreeWidget* lst : {sequenceList_, alwaysList_}) {
        for (QTreeWidgetItem* item : lst->macroItems()) {
            if (!item->data(MacroTreeWidget::NAME_COL, ROLE_DATA).isValid()) continue;
            MacroItem m = MacroTreeWidget::itemMacro(item);
            if (m.itemType != QLatin1String("image") || m.imagePath.isEmpty()) continue;
            if (localImages_.contains(m.imagePath)) continue;
            const QString localized = copyImageIntoProject(m.imagePath);
            if (!localized.isEmpty()) localImages_.insert(localized);
            if (!localized.isEmpty() && localized != m.imagePath) {
                m.imagePath = localized;
                MacroTreeWidget::setItemMacro(item, m);
                lst->updateItemIcon(item, m);
            }
        }
    }
}

MacroProject MainWindow::buildProject() {
    flushPendingPropertySave();
    normalizeStartStepInput();
    MacroProject p;
    p.name = projectPath_.isEmpty() ? KR("프로젝트") : QFileInfo(projectPath_).completeBaseName();
    p.sequence = sequenceList_->macros();
    p.always = alwaysList_->macros();
    p.adbEndpoint = deviceEndpoint_.trimmed();
    p.playerType = selectedPlayerKey();
    p.scanDelayMs = 250;
    p.startStep = startStep();
    p.repeatCount = ui_->repeatSpin->value();
    p.captureResolution = projectResolution_;
    p.sequenceLayout = sequenceList_->layoutData();
    p.alwaysLayout = alwaysList_->layoutData();
    return p;
}

QJsonObject MainWindow::projectJsonForSave() {
    QJsonObject data = buildProject().toJson();
    if (projectFolder_.isEmpty()) return data;
    const QDir root(QFileInfo(projectFolder_).absoluteFilePath());
    for (const QString& group : {QStringLiteral("sequence"), QStringLiteral("always")}) {
        QJsonArray arr = data.value(group).toArray();
        for (int i = 0; i < arr.size(); ++i) {
            QJsonObject item = arr[i].toObject();
            const QString imagePath = item.value(QStringLiteral("image_path")).toString();
            if (imagePath.isEmpty()) continue;
            const QString rel = root.relativeFilePath(QFileInfo(imagePath).absoluteFilePath());
            if (!rel.startsWith(QLatin1String("..")) && !QDir::isAbsolutePath(rel)) item.insert(QStringLiteral("image_path"), rel);
            arr[i] = item;
        }
        data.insert(group, arr);
    }
    return data;
}

bool MainWindow::writeProjectFile(const QJsonObject& data) {
    QSaveFile file(projectPath_);
    const QByteArray json = QJsonDocument(data).toJson(QJsonDocument::Indented);
    if (!file.open(QIODevice::WriteOnly) || file.write(json) != json.size() || !file.commit()) {
        QMessageBox::critical(this, KR("저장 실패"), file.errorString());
        return false;
    }
    return true;
}

bool MainWindow::saveProject(bool silent) {
    flushPendingPropertySave();
    if (!ensureProjectFolder()) return false;
    localizeAllImages();
    if (!writeProjectFile(projectJsonForSave())) return false;
    settings_.setValue(QStringLiteral("project/last_folder"), projectFolder_);
    markSaved();
    if (!silent) ui_->runStatus->showMessage(KR("저장됨: ") + projectPath_, 3000);
    return true;
}

bool MainWindow::confirmProjectChange() {
    flushPendingPropertySave();
    if (!dirty_ || (sequenceList_->macroItems().isEmpty() && alwaysList_->macroItems().isEmpty())) return true;
    QMessageBox prompt(QMessageBox::Question, KR("변경 사항 저장"), KR("현재 매크로의 변경 사항을 저장할까요?"),
                       QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    prompt.button(QMessageBox::Save)->setText(KR("저장"));
    prompt.button(QMessageBox::Discard)->setText(KR("저장 안 함"));
    prompt.button(QMessageBox::Cancel)->setText(KR("취소"));
    prompt.setDefaultButton(QMessageBox::Save);
    const int answer = prompt.exec();
    return answer == QMessageBox::Discard || (answer == QMessageBox::Save && saveProject());
}

void MainWindow::loadProject() {
    if (!confirmProjectChange()) return;
    QString startDir = settings_.value(QStringLiteral("project/last_folder"), QString()).toString();
    if (startDir.isEmpty()) startDir = QDir::currentPath();
    const QString path = QFileDialog::getOpenFileName(this, KR("매크로 불러오기"), startDir,
                                                      QStringLiteral("Image Macro (*.imacro *.json);;Image Macro (*.imacro);;JSON (*.json)"));
    if (path.isEmpty()) return;

    MacroProject project;
    {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            QMessageBox::critical(this, KR("불러오기 실패"), f.errorString());
            return;
        }
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) {
            QMessageBox::critical(this, KR("불러오기 실패"), err.errorString());
            return;
        }
        project = MacroProject::fromJson(doc.object());
    }

    const QDir folder(QFileInfo(path).absolutePath());
    auto absolutize = [&](QList<MacroItem>& list) {
        for (MacroItem& m : list)
            if (m.itemType == QLatin1String("image") && !m.imagePath.isEmpty() && !QDir::isAbsolutePath(m.imagePath))
                m.imagePath = QDir::cleanPath(folder.absoluteFilePath(m.imagePath));
    };
    absolutize(project.sequence);
    absolutize(project.always);

    QHash<QString, QString> nameLookup;
    for (const MacroItem& m : project.sequence)
        if (!m.name.trimmed().isEmpty()) nameLookup.insert(m.name.trimmed().toLower(), m.name);
    auto normalizeTarget = [&](const QString& value) -> QString {
        const QString target = value.trimmed();
        if (target.isEmpty()) return QString();
        const QString key = target.toLower();
        return nameLookup.contains(key) ? nameLookup.value(key) : target;
    };
    for (MacroItem& m : project.sequence) {
        m.targetItem = normalizeTarget(m.targetItem);
        m.failureTargetItem = normalizeTarget(m.failureTargetItem);
    }

    propertySaveTimer_->stop();
    projectFolder_ = folder.absolutePath();
    projectPath_ = QFileInfo(path).absoluteFilePath();
    localImages_.clear();
    projectResolution_ = project.captureResolution;
    settings_.setValue(QStringLiteral("project/last_folder"), projectFolder_);

    sequenceList_->loadMacros(project.sequence, project.sequenceLayout);
    alwaysList_->loadMacros(project.always, project.alwaysLayout);
    normalizeAllNames();
    startStepEdit_->setText(QString::number(qMax(1, project.startStep)));
    ui_->repeatSpin->setValue(project.repeatCount);
    const QString previousPlayer = playerKey_;
    playerKey_ = AdbBackend::isKnownPlayer(project.playerType) ? project.playerType : QStringLiteral("auto");
    deviceEndpoint_ = project.adbEndpoint.trimmed();
    if (previousPlayer != playerKey_ || backend_.deviceSerial() != deviceEndpoint_) {
        backend_.disconnectDevice();
        updateConnectButtonState(false);
    }
    backend_.setPlayer(playerKey_);
    settings_.setValue(QStringLiteral("player/type"), playerKey_);
    settings_.setValue(QStringLiteral("player/endpoint"), deviceEndpoint_);
    loadProperties();
    markSaved();
    ui_->runStatus->showMessage(KR("불러옴: ") + projectPath_, 3000);
}

// ================================================================ 항목 추가
void MainWindow::captureIntoList(MacroTreeWidget* target) {
    cv::Mat screen;
    try {
        if (!runAdbTask(this, KR("화면 캡처 중…"), [&] { screen = backend_.screencap(); })) return;
    } catch (const std::exception& exc) {
        QMessageBox::warning(this, KR("화면 캡처"), KR("먼저 ADB 디바이스에 연결하세요.\n\n") + exceptionText(exc));
        return;
    }

    const QSize currentRes(screen.cols, screen.rows);
    bool updateResolution = !projectResolution_.isValid();
    if (!updateResolution && projectResolution_ != currentRes) {
        const auto ans = QMessageBox::question(
            this, KR("해상도 변경 감지"),
            KR("현재 화면 해상도(%1x%2)가 기존 프로젝트 해상도(%3x%4)와 다릅니다.\n"
               "새 해상도를 프로젝트 기준 해상도로 갱신할까요?")
                .arg(currentRes.width())
                .arg(currentRes.height())
                .arg(projectResolution_.width())
                .arg(projectResolution_.height()),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        updateResolution = ans == QMessageBox::Yes;
    }

    RegionDialog dialog(screen, KR("부분 이미지 캡처"), this, &settings_);
    if (dialog.exec() != QDialog::Accepted || !dialog.resultRect) return;
    cv::Rect cvRect(dialog.resultRect->x(), dialog.resultRect->y(), dialog.resultRect->width(), dialog.resultRect->height());
    cvRect &= cv::Rect(0, 0, screen.cols, screen.rows);
    if (cvRect.width <= 0 || cvRect.height <= 0) return;
    if (!ensureProjectFolder()) return;
    const cv::Mat crop = screen(cvRect);

    const QString defaultName = QDateTime::currentDateTime().toString(QStringLiteral("'img_'yyyyMMdd_HHmmss"));
    bool ok = false;
    const QString name = QInputDialog::getText(this, KR("캡처 이미지 이름"), KR("파일 이름\n저장 폴더: ") + projectFolder_,
                                               QLineEdit::Normal, defaultName, &ok);
    if (!ok) return;
    const QString stem = safeFileStem(name.isEmpty() ? defaultName : name);
    const QString path = uniquePathInProject(stem + QStringLiteral(".png"));
    if (!imwriteUnicode(path, crop)) {
        QMessageBox::critical(this, KR("이미지 저장 실패"), KR("이미지를 저장하지 못했습니다.\n") + path);
        return;
    }
    MacroItem macro;
    macro.name = QFileInfo(path).completeBaseName();
    macro.itemType = QStringLiteral("image");
    if (updateResolution) projectResolution_ = currentRes;
    macro.imagePath = QFileInfo(path).absoluteFilePath();
    localImages_.insert(macro.imagePath);
    macro.roi = QRect(cvRect.x, cvRect.y, cvRect.width, cvRect.height);
    macro.actions = {MacroAction(QStringLiteral("click_center")),
                     MacroAction(QStringLiteral("wait"), QJsonObject{{QStringLiteral("duration_ms"), 200}})};
    macro.afterRun = target == sequenceList_ ? QStringLiteral("next_step") : QStringLiteral("none");
    const QString folderName = target->currentFolderName();
    QTreeWidgetItem* item = target->addMacro(macro, &folderName);
    target->setCurrentItem(item);
    markDirty();
    if (!saveProject(true)) return;
    ui_->runStatus->showMessage(KR("캡처 저장: %1 / ROI=(%2, %3, %4, %5)").arg(path).arg(cvRect.x).arg(cvRect.y).arg(cvRect.width).arg(cvRect.height), 5000);
}

void MainWindow::addEmpty(MacroTreeWidget* target) {
    if (!ensureProjectFolder()) return;
    MacroItem macro;
    macro.name = KR("빈 작업");
    macro.itemType = QStringLiteral("empty");
    macro.actions = {MacroAction(QStringLiteral("wait"), QJsonObject{{QStringLiteral("duration_ms"), 500}})};
    macro.afterRun = target == sequenceList_ ? QStringLiteral("next_step") : QStringLiteral("none");
    const QString folderName = target->currentFolderName();
    QTreeWidgetItem* item = target->addMacro(macro, &folderName);
    target->setCurrentItem(item);
    markDirty();
    if (!saveProject(true)) return;
    ui_->runStatus->showMessage(KR("빈 작업 추가됨 — 이미지 확인 없이 500ms 대기 후 다음 액션/단계로 진행합니다."), 4000);
}

void MainWindow::addFolder(MacroTreeWidget* target) {
    if (!ensureProjectFolder()) return;
    const QString defaultName = target->uniqueFolderName(KR("새 폴더"));
    bool ok = false;
    QString name = QInputDialog::getText(this, KR("폴더 추가"), KR("폴더 이름"), QLineEdit::Normal, defaultName, &ok);
    if (!ok) return;
    name = name.trimmed();
    if (name.isEmpty()) name = defaultName;
    QTreeWidgetItem* item = target->addFolder(name, false);
    target->setCurrentItem(item);
    markDirty();
    if (!saveProject(true)) return;
    ui_->runStatus->showMessage(KR("폴더 추가됨: ") + item->text(MacroTreeWidget::NAME_COL), 3000);
}

// ================================================================ 속성 패널
QString MainWindow::roiToText(const std::optional<QRect>& roi) {
    if (!roi) return QString();
    return QStringLiteral("%1,%2,%3,%4").arg(roi->x()).arg(roi->y()).arg(roi->width()).arg(roi->height());
}

MainWindow::RoiParse MainWindow::parseRoiText(const QString& text, bool showError) {
    RoiParse r;
    const QString value = text.trimmed();
    if (value.isEmpty()) return r;   // Empty
    const QStringList parts = value.split(QLatin1Char(','));
    auto fail = [&](const QString& msg) {
        if (showError) QMessageBox::warning(this, KR("검색 범위"), msg);
        r.kind = RoiParse::Invalid;
        return r;
    };
    if (parts.size() != 4) return fail(KR("검색 범위는 X,Y,W,H 형식으로 입력하세요.\n예: 100,200,300,80"));
    int v[4];
    for (int i = 0; i < 4; ++i) {
        bool ok = false;
        v[i] = parts[i].trimmed().toInt(&ok);
        if (!ok) return fail(KR("검색 범위에는 숫자만 입력하세요."));
    }
    if (qMin(v[0], v[1]) < 0 || v[2] <= 0 || v[3] <= 0) return fail(KR("X/Y는 0 이상, W/H는 1 이상이어야 합니다."));
    r.kind = RoiParse::Valid;
    r.rect = QRect(v[0], v[1], v[2], v[3]);
    return r;
}

QString MainWindow::formatDecimal(double value) {
    QString text = QString::number(value, 'f', 6);
    while (text.endsWith(QLatin1Char('0'))) text.chop(1);
    if (text.endsWith(QLatin1Char('.'))) text.chop(1);
    return text.isEmpty() ? QStringLiteral("0") : text;
}

void MainWindow::scheduleSaveProperties() {
    if (updatingProperties_) return;
    propertySaveTimer_->start();
}

void MainWindow::flushPendingPropertySave() {
    if (propertySaveTimer_->isActive()) {
        propertySaveTimer_->stop();
        saveProperties();
    }
}

void MainWindow::loadProperties() {
    propertySaveTimer_->stop();
    const CurrentMacro cur = currentMacroAndList();
    propertyTree_ = cur.list;
    propertyIndex_ = cur.macro ? cur.list->currentIndex() : QModelIndex();
    updatingProperties_ = true;
    if (!cur.macro) {
        selectionLabel_->setText(KR("선택된 항목 없음"));
        actionList_->clear();
        configureAfterRunCombo(true);
        refreshTargetItemOptions();
        targetItemCombo_->setCurrentText(QString());
        targetItemText_->setText(QString());
        targetSearchCombo_->setCurrentText(QString());
        failureTargetItemCombo_->setCurrentText(QString());
        roiEdit_->setText(QString());
        setPropertyEnabled(false);
        updateAfterRunControls();
        updatingProperties_ = false;
        return;
    }
    MacroItem macro = *cur.macro;
    const bool isSeq = cur.list == sequenceList_;
    configureAfterRunCombo(isSeq);
    selectionLabel_->setText(macro.name);
    retryIntervalSpin_->setValue(qMax(0, macro.retryIntervalMs));
    maxRetriesSpin_->setValue(qMax(-1, macro.maxRetries));
    thresholdEdit_->setText(formatDecimal(macro.threshold));
    roiEdit_->setText(roiToText(macro.roi));

    if (isSeq) {
        int idx = afterRunCombo_->findData(macro.afterRun.isEmpty() ? QStringLiteral("next_step") : macro.afterRun);
        afterRunCombo_->setCurrentIndex(idx >= 0 ? idx : afterRunCombo_->findData(QStringLiteral("next_step")));
        int fidx = failureAfterRunCombo_->findData(macro.failureAfterRun.isEmpty() ? QStringLiteral("next_step") : macro.failureAfterRun);
        failureAfterRunCombo_->setCurrentIndex(fidx >= 0 ? fidx : failureAfterRunCombo_->findData(QStringLiteral("next_step")));
    } else {
        int idx = afterRunCombo_->findData(macro.afterRun.isEmpty() ? QStringLiteral("none") : macro.afterRun);
        afterRunCombo_->setCurrentIndex(idx >= 0 ? idx : afterRunCombo_->findData(QStringLiteral("none")));
        failureAfterRunCombo_->setCurrentIndex(failureAfterRunCombo_->findData(QStringLiteral("next_step")));
    }

    refreshTargetItemOptions();
    targetItemCombo_->setCurrentText(macro.targetItem);
    targetItemText_->setText(macro.targetItem);
    targetSearchCombo_->setCurrentText(QString());
    failureTargetItemCombo_->setCurrentText(isSeq ? macro.failureTargetItem : QString());
    renderActions(macro.actions);
    setPropertyEnabled(true, macro.itemType == QLatin1String("image"), isSeq);
    updateAfterRunControls();
    updatingProperties_ = false;
}

void MainWindow::setPropertyEnabled(bool enabled, bool image, bool sequence) {
    for (QPushButton* b : {actionAdd_, actionEdit_, actionCopy_, actionDel_}) b->setEnabled(enabled);
    afterRunCombo_->setEnabled(enabled);
    afterRunLabel_->setEnabled(enabled);

    const bool retryEnabled = enabled && image && sequence;
    retryGroup_->setEnabled(retryEnabled);
    for (QWidget* w : QList<QWidget*>{retryIntervalSpin_, retryIntervalLabel_, maxRetriesSpin_, maxRetriesLabel_, failureAfterRunCombo_,
                                      failureAfterRunLabel_, failureTargetItemCombo_, failureTargetItemLabel_})
        w->setEnabled(retryEnabled);
    for (QWidget* w : QList<QWidget*>{thresholdLabel_, thresholdEdit_, roiLabel_, roiEdit_, roiInputBtn_, roiSelectBtn_})
        w->setEnabled(enabled && image);
    updateAfterRunControls();
}

void MainWindow::saveThresholdText() {
    propertySaveTimer_->stop();
    if (updatingProperties_) return;
    const CurrentMacro cur = currentMacroAndList();
    if (!cur.macro) return;
    bool ok = false;
    double value = thresholdEdit_->text().trimmed().toDouble(&ok);
    if (!ok) value = cur.macro->threshold;
    if (value < 0.5 || value > 1.0) value = cur.macro->threshold;
    updatingProperties_ = true;
    thresholdEdit_->setText(formatDecimal(value));
    updatingProperties_ = false;
    saveProperties();
}

void MainWindow::saveRoiText() {
    propertySaveTimer_->stop();
    if (updatingProperties_) return;
    CurrentMacro cur = currentMacroAndList();
    if (!cur.macro || !cur.list || cur.macro->itemType != QLatin1String("image")) return;
    const RoiParse parsed = parseRoiText(roiEdit_->text(), true);
    if (parsed.kind == RoiParse::Invalid) {
        updatingProperties_ = true;
        roiEdit_->setText(roiToText(cur.macro->roi));
        updatingProperties_ = false;
        return;
    }
    if (parsed.kind == RoiParse::Valid) cur.macro->roi = parsed.rect;
    else cur.macro->roi.reset();
    savingProperties_ = true;
    cur.list->updateCurrentMacro(*cur.macro);
    savingProperties_ = false;
    markDirty();
}

void MainWindow::saveProperties() {
    propertySaveTimer_->stop();
    if (updatingProperties_) return;
    if (!propertyTree_ || !propertyIndex_.isValid()) return;
    auto* item = propertyTree_->itemFromIndex(propertyIndex_);
    CurrentMacro cur{propertyTree_->macroForItem(item), propertyTree_};
    if (!cur.macro) return;
    MacroItem& macro = *cur.macro;
    bool ok = false;
    const double threshold = thresholdEdit_->text().trimmed().toDouble(&ok);
    if (ok && threshold >= 0.5 && threshold <= 1.0) macro.threshold = threshold;
    if (macro.itemType == QLatin1String("image")) {
        macro.retryIntervalMs = qMax(0, retryIntervalSpin_->value());
        macro.maxRetries = qMax(-1, maxRetriesSpin_->value());
        const RoiParse parsed = parseRoiText(roiEdit_->text(), false);
        if (parsed.kind == RoiParse::Valid) macro.roi = parsed.rect;
        else if (parsed.kind == RoiParse::Empty) macro.roi.reset();
    }
    if (cur.list == sequenceList_) {
        const QString after = afterRunCombo_->currentData().toString();
        macro.afterRun = after.isEmpty() ? QStringLiteral("next_step") : after;
        macro.targetItem = macro.afterRun == QLatin1String("target_image") ? targetItemCombo_->currentText().trimmed() : QString();
        const QString fail = failureAfterRunCombo_->currentData().toString();
        macro.failureAfterRun = fail.isEmpty() ? QStringLiteral("next_step") : fail;
        macro.failureTargetItem = macro.failureAfterRun == QLatin1String("target_image") ? failureTargetItemCombo_->currentText().trimmed() : QString();
    } else {
        const QString after = afterRunCombo_->currentData().toString();
        macro.afterRun = after.isEmpty() ? QStringLiteral("none") : after;
        if (macro.afterRun == QLatin1String("enable_target_image") || macro.afterRun == QLatin1String("disable_target_image")) {
            QStringList parts;
            for (const QString& p : targetItemText_->text().split(QLatin1Char(',')))
                if (!p.trimmed().isEmpty()) parts << p.trimmed();
            macro.targetItem = parts.join(QStringLiteral(", "));
        } else {
            macro.targetItem.clear();
        }
        macro.failureAfterRun = QStringLiteral("none");
        macro.failureTargetItem.clear();
    }
    savingProperties_ = true;
    cur.list->updateMacro(item, macro);
    savingProperties_ = false;
    markDirty();
}

void MainWindow::inputRoiNumbers() {
    CurrentMacro cur = currentMacroAndList();
    if (!cur.macro || !cur.list || cur.macro->itemType != QLatin1String("image")) return;
    RoiNumberDialog dlg(cur.macro->roi, this);
    if (dlg.exec() == QDialog::Accepted && dlg.resultRoi) {
        cur.macro->roi = dlg.resultRoi;
        cur.list->updateCurrentMacro(*cur.macro);
        loadProperties();
        markDirty();
    }
}

void MainWindow::selectRoi() {
    CurrentMacro cur = currentMacroAndList();
    if (!cur.macro || !cur.list || cur.macro->itemType != QLatin1String("image")) return;
    cv::Mat screen;
    try {
        if (!runAdbTask(this, KR("화면 캡처 중…"), [&] { screen = backend_.screencap(); })) return;
    } catch (const std::exception& exc) {
        QMessageBox::warning(this, QStringLiteral("ROI"), KR("먼저 디바이스에 연결하세요.\n\n") + exceptionText(exc));
        return;
    }
    RegionDialog dlg(screen, KR("검색 범위(ROI) 선택"), this);
    if (dlg.exec() == QDialog::Accepted && dlg.resultRect) {
        cur.macro->roi = dlg.resultRect;
        cur.list->updateCurrentMacro(*cur.macro);
        loadProperties();
        markDirty();
    }
}

// ================================================================ 액션
void MainWindow::renderActions(const QList<MacroAction>& actions) {
    actionList_->setActions(actions, [this](const MacroAction& a) { return actionSummary(a); });
}

QString MainWindow::actionSummary(const MacroAction& action) const {
    const QJsonObject& p = action.params;
    auto n = [&](const char* key, int def) { return p.value(QLatin1String(key)).toInt(def); };
    const QString& t = action.type;
    if (t == QLatin1String("stop_macro")) return KR("현재 실행 전체 종료");
    if (t == QLatin1String("click_center")) return KR("감지 이미지 중심");
    if (t == QLatin1String("click_xy")) return QStringLiteral("(%1, %2)").arg(n("x", 0)).arg(n("y", 0));
    if (t == QLatin1String("hold")) return QStringLiteral("(%1, %2) / %3ms").arg(n("x", 0)).arg(n("y", 0)).arg(n("duration_ms", 1000));
    if (t == QLatin1String("swipe"))
        return QStringLiteral("(%1,%2) → (%3,%4) / %5ms").arg(n("x1", 0)).arg(n("y1", 0)).arg(n("x2", 0)).arg(n("y2", 0)).arg(n("duration_ms", 300));
    if (t == QLatin1String("wait")) return QStringLiteral("%1ms").arg(n("duration_ms", 500));
    if (t == QLatin1String("keyevent")) {
        const QString shortcut = p.value(QStringLiteral("shortcut")).toString().trimmed();
        if (!shortcut.isEmpty()) {
            const int holdMs = qMax(0, n("hold_ms", 60));
            return holdMs == 60 ? shortcut : QStringLiteral("%1 / %2ms").arg(shortcut).arg(holdMs);
        }
        const int code = n("keycode", 0);
        if (code <= 0) return KR("없음");
        const QString name = p.value(QStringLiteral("key_name")).toString();
        return name.isEmpty() ? keyNameForCode(code) : name;
    }
    if (t == QLatin1String("key_input")) return keyInputName(p);
    if (t == QLatin1String("text")) return p.value(QStringLiteral("text")).toString();
    if (t == QLatin1String("enable_target") || t == QLatin1String("disable_target")) {
        const QJsonValue targets = p.value(QStringLiteral("targets"));
        if (targets.isArray() && !targets.toArray().isEmpty()) {
            QStringList names;
            for (const QJsonValue& v : targets.toArray()) {
                if (!v.isObject()) continue;
                const QString nm = v.toObject().value(QStringLiteral("target_name")).toString().trimmed();
                if (!nm.isEmpty()) names << nm;
            }
            if (!names.isEmpty()) return names.join(QStringLiteral(", "));
        }
        return p.value(QStringLiteral("target_name")).toString();
    }
    return QString::fromUtf8(QJsonDocument(p).toJson(QJsonDocument::Compact));
}

QList<TargetOption> MainWindow::actionTargetOptions() const {
    QList<TargetOption> options;
    struct Src { QString kind; MacroTreeWidget* tree; };
    const Src srcs[2] = {{QStringLiteral("sequence"), sequenceList_}, {QStringLiteral("always"), alwaysList_}};
    for (const Src& s : srcs) {
        for (QTreeWidgetItem* item : s.tree->macroItems()) {
            const QString name = item->text(MacroTreeWidget::NAME_COL).trimmed();
            if (!name.isEmpty()) options.append({name, name, QStringLiteral("item"), s.kind});
        }
        for (const QString& folder : s.tree->folderNames())
            if (!folder.isEmpty()) options.append({folder, folder, QStringLiteral("folder"), s.kind});
    }
    return options;
}

void MainWindow::addAction() {
    CurrentMacro cur = currentMacroAndList();
    if (!cur.macro) return;
    ActionDialog dlg(std::nullopt, &backend_, actionTargetOptions(), this);
    if (dlg.exec() == QDialog::Accepted) {
        cur.macro->actions.append(dlg.getAction());
        cur.list->updateCurrentMacro(*cur.macro);
        loadProperties();
        actionList_->setCurrentRow(actionList_->count() - 1);
        markDirty();
    }
}

void MainWindow::editAction() {
    CurrentMacro cur = currentMacroAndList();
    const int row = actionList_->currentRow();
    if (!cur.macro || row < 0 || row >= cur.macro->actions.size()) return;
    ActionDialog dlg(cur.macro->actions[row], &backend_, actionTargetOptions(), this);
    if (dlg.exec() == QDialog::Accepted) {
        cur.macro->actions[row] = dlg.getAction();
        cur.list->updateCurrentMacro(*cur.macro);
        loadProperties();
        actionList_->setCurrentRow(row);
        markDirty();
    }
}

void MainWindow::copyAction() {
    const CurrentMacro cur = currentMacroAndList();
    const int row = actionList_->currentRow();
    if (!cur.macro || row < 0 || row >= cur.macro->actions.size()) return;
    copiedAction_ = cur.macro->actions[row];
    const QString payload = kActionClipboardPrefix + QString::fromUtf8(QJsonDocument(copiedAction_->toJson()).toJson(QJsonDocument::Compact));
    QApplication::clipboard()->setText(payload);
    ui_->runStatus->showMessage(KR("액션을 복사했습니다. 다른 이미지에서도 Ctrl+V로 붙여넣을 수 있습니다."), 3000);
}

std::optional<MacroAction> MainWindow::actionFromClipboard() const {
    const QString text = QApplication::clipboard()->text();
    if (text.startsWith(kActionClipboardPrefix)) {
        const QJsonDocument doc = QJsonDocument::fromJson(text.mid(kActionClipboardPrefix.size()).toUtf8());
        if (doc.isObject()) return MacroAction::fromJson(doc.object());
    }
    return copiedAction_;
}

void MainWindow::pasteActionShortcut() {
    QWidget* focus = QApplication::focusWidget();
    if (qobject_cast<QLineEdit*>(focus) || qobject_cast<QTextEdit*>(focus) || qobject_cast<QAbstractSpinBox*>(focus)) return;
    pasteAction();
}

void MainWindow::pasteAction() {
    CurrentMacro cur = currentMacroAndList();
    if (!cur.macro || !cur.list) return;
    const auto action = actionFromClipboard();
    if (!action) {
        ui_->runStatus->showMessage(KR("복사된 액션이 없습니다."), 2500);
        return;
    }
    const int row = actionList_->currentRow();
    const int insertAt = (row >= 0 && row < cur.macro->actions.size()) ? row + 1 : cur.macro->actions.size();
    cur.macro->actions.insert(insertAt, *action);
    cur.list->updateCurrentMacro(*cur.macro);
    loadProperties();
    actionList_->setCurrentRow(insertAt);
    markDirty();
    ui_->runStatus->showMessage(KR("액션을 붙여넣었습니다."), 2500);
}

void MainWindow::deleteAction() {
    CurrentMacro cur = currentMacroAndList();
    const int row = actionList_->currentRow();
    if (!cur.macro || row < 0 || row >= cur.macro->actions.size()) return;
    cur.macro->actions.removeAt(row);
    cur.list->updateCurrentMacro(*cur.macro);
    loadProperties();
    if (actionList_->count()) actionList_->setCurrentRow(qMin(row, actionList_->count() - 1));
    markDirty();
}

void MainWindow::applyActionOrder() {
    CurrentMacro cur = currentMacroAndList();
    if (!cur.macro || !cur.list) return;
    cur.macro->actions = actionList_->actions();
    cur.list->updateCurrentMacro(*cur.macro);
    renderActions(cur.macro->actions);
    markDirty();
}

// ================================================================ 실행
void MainWindow::toggleRecording() {
    if (recorder_) { finishRecording(); return; }
    if (engine_ || !ensureProjectFolder()) return;
    if (!backend_.hasDevice() && !establishConnection()) return;
    flushPendingPropertySave();
    QSize resolution;
    try {
        if (!runAdbTask(this, KR("기록 준비 중…"), [&] {
            const auto screen = backend_.screencap();
            resolution = QSize(screen.cols, screen.rows);
            backend_.detectPlayerProcess();
        })) return;
    } catch (const std::exception& exc) {
        QMessageBox::warning(this, KR("매크로 기록"), exceptionText(exc));
        return;
    }

    recordNumber_ = 0;
    for (auto* list : {sequenceList_, alwaysList_})
        for (const auto& name : list->macroNames() + list->folderNames())
            recordNumber_ = qMax(recordNumber_, qint64(name.toInt()));
    recordedItem_ = nullptr;
    recordingError_.clear();
    recorder_ = std::make_unique<MacroRecorder>(backend_, resolution);
    auto* session = recorder_.get();
    connect(session, &MacroRecorder::status, this, [this](const QString& message) {
        ui_->runStatus->showMessage(message);
    });
    connect(session, &MacroRecorder::failed, this, [this, guard = QPointer<MacroRecorder>(session)](const QString& message) {
        if (!guard) return;
        finishRecording();
        QMessageBox::warning(this, KR("기록 종료"), message);
    }, Qt::QueuedConnection);
    connect(session, &MacroRecorder::recorded, this, &MainWindow::appendRecording);
    if (!session->start()) {
        recorder_.reset();
        QMessageBox::warning(this, KR("매크로 기록"), KR("앱플레이어 창 또는 입력 장치를 확인하세요. 최소 해상도는 100×100입니다."));
        return;
    }
    for (auto* button : {newBtn_, loadBtn_, saveBtn_, connectBtn_, playerSettingsBtn_, captureBtn_,
                         startBtn_, ui_->miniButton}) button->setEnabled(false);
    bodySplitter_->setEnabled(false);
    actionPasteShortcut_->setEnabled(false);
    ui_->recordButton->setText(KR("■ 기록 종료"));
    ui_->recordButton->setStyleSheet(KR("background-color: #b42336; color: white;"));
}

void MainWindow::appendRecording(MacroAction action, int wait, const QImage& image, QRect roi, QSize resolution) {
    if (!recordingError_.isEmpty()) return;
    const bool create = !recordedItem_ || !image.isNull();
    MacroItem item;
    if (create) {
        item.name = QString::number(++recordNumber_);
        if (image.isNull()) {
            item.itemType = KR("empty");
        } else {
            item.roi = roi;
            item.imagePath = uniquePathInProject(item.name + KR(".png"));
            QSaveFile file(item.imagePath);
            if (!file.open(QIODevice::WriteOnly) || !image.save(&file, "PNG") || !file.commit()) {
                recordingError_ = KR("기록 이미지 저장 실패: ") + item.imagePath;
                QTimer::singleShot(0, recorder_.get(), [this] { finishRecording(); });
                return;
            }
            localImages_.insert(item.imagePath);
        }
    }
    if (recordedItem_) {
        auto previous = MacroTreeWidget::itemMacro(recordedItem_);
        previous.actions.last().params.insert(KR("duration_ms"), wait);
        if (create) sequenceList_->updateMacro(recordedItem_, previous);
        else item = previous;
    }
    item.actions.append(action);
    item.actions.append(MacroAction(KR("wait"), {{"duration_ms",200}}));
    if (create) {
        if (!image.isNull()) projectResolution_ = resolution;
        recordedItem_ = sequenceList_->addMacro(item);
        sequenceList_->scrollToItem(recordedItem_);
    } else {
        sequenceList_->updateMacro(recordedItem_, item);
        renderActions(item.actions);
    }
    markDirty();
}

void MainWindow::finishRecording() {
    if (!recorder_) return;
    recorder_->stop();
    recorder_.reset();
    ui_->recordButton->setText(KR("● 매크로 기록"));
    ui_->recordButton->setStyleSheet({});
    ui_->miniButton->setEnabled(true);
    onEngineState(KR("stopped"));
    ui_->runStatus->showMessage(KR("기록 종료"), 3000);
    if (recordedItem_) {
        recordedItem_ = nullptr;
        saveProject(true);
    }
    if (!recordingError_.isEmpty()) QMessageBox::warning(this, KR("기록 종료"), recordingError_);
}

void MainWindow::startMacro() {
    if (engine_ || recorder_) return;
    if (!backend_.hasDevice() && !establishConnection()) return;

    const MacroProject project = buildProject();

    // 캡처 당시 해상도와 현재 디바이스 해상도가 다르면 경고
    if (project.captureResolution.isValid() && project.captureResolution.width() > 0 && project.captureResolution.height() > 0) {
        try {
            cv::Mat probe;
            if (!runAdbTask(this, KR("해상도 확인 중…"), [&] { probe = backend_.screencap(); })) return;
            const QSize currentRes(probe.cols, probe.rows);
            if (currentRes.isValid() && currentRes != project.captureResolution) {
                const QString warnMsg = KR("현재 디바이스 해상도(%1x%2)가 캡처 당시 해상도(%3x%4)와 다릅니다.\n"
                                           "ROI(검색 범위)와 클릭 좌표가 어긋날 수 있습니다.\n\n"
                                           "그래도 실행할까요?")
                                            .arg(currentRes.width())
                                            .arg(currentRes.height())
                                            .arg(project.captureResolution.width())
                                            .arg(project.captureResolution.height());
                writeLog(KR("[WARN] 해상도 불일치: 현재 %1x%2 / 캡처 당시 %3x%4")
                             .arg(currentRes.width())
                             .arg(currentRes.height())
                             .arg(project.captureResolution.width())
                             .arg(project.captureResolution.height()));
                const auto answer = QMessageBox::warning(this, KR("해상도 불일치 경고"), warnMsg,
                                                         QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
                if (answer != QMessageBox::Yes) return;
            }
        } catch (const std::exception& exc) {
            QMessageBox::warning(this, KR("실행"), KR("화면 확인에 실패했습니다.\n\n") + exceptionText(exc));
            return;
        }
    }

    const int resolvedStartStep = sequenceList_->sequenceIndexForStep(project.startStep) + 1;
    writeLog(KR("[INFO] 단일 활성 리스트 %1단계부터 시작").arg(project.startStep));
    auto* eng = new MacroEngineThread(&backend_, project.sequence, project.always, project.scanDelayMs, resolvedStartStep, this, project.repeatCount);
    engine_ = eng;
    auto* overlay = new RecognitionOverlay(&backend_);
    connect(eng, &MacroEngineThread::recognitionArea, overlay, &RecognitionOverlay::display);
    connect(eng, &QThread::finished, overlay, &QObject::deleteLater);
    connect(eng, &MacroEngineThread::log, this, &MainWindow::writeLog);
    connect(eng, &QThread::finished, this, [this] {
        engine_ = nullptr;
        onEngineState(QStringLiteral("stopped"));
        if (closing_) {
            closing_ = false;
            close();
        }
    });
    connect(eng, &MacroEngineThread::targetEnabledChanged, this, &MainWindow::onTargetEnabledChanged);
    connect(eng, &MacroEngineThread::currentStepChanged, this, &MainWindow::onCurrentStepChanged);
    connect(eng, &QThread::finished, eng, &QObject::deleteLater);
    onEngineState(QStringLiteral("running"));
    eng->start();
}

void MainWindow::togglePause() {
    if (!engine_ || !engine_->isRunning()) return;
    const bool pause = pauseBtn_->text().startsWith(QStringLiteral("Ⅱ"));
    engine_->setPaused(pause);
    pauseBtn_->setText(pause ? KR("▶ 계속") : KR("Ⅱ 일시정지"));
}

void MainWindow::stopMacro() {
    if (engine_ && engine_->isRunning()) {
        engine_->requestStop();
        pauseBtn_->setEnabled(false);
        stopBtn_->setEnabled(false);
        ui_->runStatus->showMessage(KR("매크로 정지 중…"));
    }
}

void MainWindow::onEngineState(const QString& state) {
    const bool running = state == QLatin1String("running") || state == QLatin1String("paused");
    startBtn_->setProperty("running", running);
    startBtn_->style()->unpolish(startBtn_);
    startBtn_->style()->polish(startBtn_);
    startBtn_->update();
    bodySplitter_->setEnabled(!running);
    actionPasteShortcut_->setEnabled(!running && !mini_);
    ui_->repeatSpin->setEnabled(!running);
    startStepEdit_->setEnabled(!running);
    for (auto* button : {newBtn_, loadBtn_, saveBtn_, connectBtn_, playerSettingsBtn_, captureBtn_})
        button->setEnabled(!running);
    startBtn_->setEnabled(!running);
    ui_->recordButton->setEnabled(!running);
    pauseBtn_->setEnabled(running);
    stopBtn_->setEnabled(running);
    if (state == QLatin1String("stopped")) pauseBtn_->setText(KR("Ⅱ 일시정지"));
}

void MainWindow::onTargetEnabledChanged(const QString& listKind, const QString& targetType, const QString& targetName, bool enabled) {
    MacroTreeWidget* tree = listKind == QLatin1String("sequence") ? sequenceList_ : listKind == QLatin1String("always") ? alwaysList_ : nullptr;
    if (tree) tree->setTargetEnabled(targetType, targetName, enabled);
}

void MainWindow::onCurrentStepChanged(const QString& itemId) { sequenceList_->selectMacroById(itemId); }

void MainWindow::showLog() {
    logWindow_->show();
    logWindow_->raise();
    logWindow_->activateWindow();
}

void MainWindow::showHelp() {
    QFile f(QStringLiteral(":/help.txt"));
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, KR("사용법"), KR("사용법 파일을 읽지 못했습니다."));
        return;
    }
    QString text = QString::fromUtf8(f.readAll());
    if (text.startsWith(QChar(0xFEFF))) text.remove(0, 1);
    text = text.trimmed();
    QDialog dialog(this);
    dialog.setWindowTitle(KR("사용법"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* guide = new QTextEdit(&dialog);
    guide->setReadOnly(true);
    guide->setPlainText(text);
    guide->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    guide->document()->setDocumentMargin(14);
    layout->addWidget(guide);
    auto* close = new QPushButton(KR("닫기"), &dialog);
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    layout->addWidget(close, 0, Qt::AlignRight);
    dialog.setMaximumSize(size() * 0.9);
    dialog.resize((size() * 0.8).boundedTo(QSize(680, 600)));
    dialog.exec();
}

void MainWindow::writeLog(const QString& text) {
    logWindow_->append(text);
    const bool isRetryNotice = text.startsWith(QStringLiteral("[SINGLE] ")) && text.contains(KR("ms 후 재시도 "));
    if (isRetryNotice && text.endsWith(KR("/계속 시도"))) {
        ui_->runStatus->clearMessage();
        return;
    }
    ui_->runStatus->showMessage(text, 2500);
}

void MainWindow::markSaved() {
    dirty_ = false;
    setWindowTitle(QStringLiteral("1P Image Macro - ") + QFileInfo(projectPath_).fileName());
}

void MainWindow::markDirty() {
    dirty_ = true;
    if (!windowTitle().endsWith(QLatin1String(" *"))) setWindowTitle(windowTitle() + QStringLiteral(" *"));
}

void MainWindow::loadShortcuts() {
    shortcuts_ = defaultShortcuts();
    settings_.beginGroup(QStringLiteral("shortcuts"));
    for (auto& sc : shortcuts_) {
        const QString k1Key = sc.id + QStringLiteral("_1");
        const QString k2Key = sc.id + QStringLiteral("_2");
        if (settings_.contains(k1Key)) {
            sc.key1 = QKeySequence::fromString(settings_.value(k1Key).toString(), QKeySequence::PortableText);
        }
        if (settings_.contains(k2Key)) {
            sc.key2 = QKeySequence::fromString(settings_.value(k2Key).toString(), QKeySequence::PortableText);
        }
    }
    settings_.endGroup();
}

void MainWindow::saveShortcuts() {
    settings_.beginGroup(QStringLiteral("shortcuts"));
    for (const auto& sc : shortcuts_) {
        settings_.setValue(sc.id + QStringLiteral("_1"), sc.key1.toString(QKeySequence::PortableText));
        settings_.setValue(sc.id + QStringLiteral("_2"), sc.key2.toString(QKeySequence::PortableText));
    }
    settings_.endGroup();
    settings_.sync();
}

void MainWindow::applyShortcuts() {
    qDeleteAll(activeShortcuts_);
    activeShortcuts_.clear();

    auto bind = [this](const QKeySequence& seq, const std::function<void()>& handler) {
        if (seq.isEmpty()) return;
        auto* sc = new QShortcut(seq, this);
        sc->setContext(Qt::WindowShortcut);
        connect(sc, &QShortcut::activated, this, handler);
        activeShortcuts_.append(sc);
    };

    for (const auto& entry : shortcuts_) {
        std::function<void()> handler;
        if (entry.id == QLatin1String("start")) {
            handler = [this] { if (!engine_ && !recorder_) startMacro(); };
        } else if (entry.id == QLatin1String("pause")) {
            handler = [this] { if (engine_) togglePause(); };
        } else if (entry.id == QLatin1String("stop")) {
            handler = [this] { if (engine_) stopMacro(); };
        } else if (entry.id == QLatin1String("capture")) {
            handler = [this] { if (!engine_ && !recorder_) captureIntoList(sequenceList_); };
        } else if (entry.id == QLatin1String("record")) {
            handler = [this] { if (!engine_) toggleRecording(); };
        } else {
            continue;
        }
        bind(entry.key1, handler);
        bind(entry.key2, handler);
    }
}

void MainWindow::showSettings() {
    SettingsDialog dlg(shortcuts_, this);
    if (dlg.exec() == QDialog::Accepted) {
        shortcuts_ = dlg.shortcuts();
        saveShortcuts();
        applyShortcuts();
    }
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (recorder_) finishRecording();
    if (engine_) {
        closing_ = true;
        stopMacro();
        event->ignore();
        return;
    }
    if (!confirmProjectChange()) {
        event->ignore();
        return;
    }
    QMainWindow::closeEvent(event);
    if (event->isAccepted()) settings_.setValue(kMainGeometry, mini_ ? fullGeometry_ : saveGeometry());
}
