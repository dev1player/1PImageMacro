#include "SettingsDialog.h"

#include "Common.h"
#include "Theme.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {
constexpr int kLogicalW = 604;
constexpr int kLogicalH = 431;
constexpr int kSideW = 134;
constexpr int kFooterH = 52;
}

QList<ShortcutEntry> defaultShortcuts() {
    return {
        {QStringLiteral("start"),   KR("시작"),             QKeySequence(Qt::Key_F5),  QKeySequence()},
        {QStringLiteral("pause"),   KR("일시정지"),         QKeySequence(Qt::Key_F7),  QKeySequence()},
        {QStringLiteral("stop"),    KR("정지"),             QKeySequence(Qt::Key_F8),  QKeySequence()},
        {QStringLiteral("capture"), KR("이미지 캡처"),      QKeySequence(Qt::Key_F9),  QKeySequence()},
        {QStringLiteral("record"),  KR("매크로 기록/중단"), QKeySequence(Qt::Key_F12), QKeySequence()},
    };
}

SettingsDialog::SettingsDialog(const QList<ShortcutEntry>& shortcuts, QWidget* parent)
    : QDialog(parent), working_(shortcuts) {
    setWindowTitle(KR("설정"));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    resize(kLogicalW, kLogicalH);
    setMinimumSize(kLogicalW, kLogicalH);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ----- 본문 (왼쪽 사이드바 + 오른쪽 단축키 그리드) -----
    auto* body = new QWidget(this);
    auto* bodyLayout = new QHBoxLayout(body);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(0);

    // 왼쪽 세로 탭 사이드바 (단축키 카테고리 하나만)
    auto* side = new QFrame(body);
    side->setFixedWidth(kSideW);
    side->setStyleSheet(QStringLiteral(
        "QFrame { background: %1; border-right: 1px solid %2; }"
    ).arg(Theme::BG, Theme::DIVIDER));
    auto* sideLayout = new QVBoxLayout(side);
    sideLayout->setContentsMargins(12, 16, 12, 16);
    sideLayout->setSpacing(6);

    tabShortcutsBtn_ = new QPushButton(KR("단축키"), side);
    tabShortcutsBtn_->setFixedSize(110, 34);
    tabShortcutsBtn_->setCheckable(true);
    tabShortcutsBtn_->setChecked(true);
    tabShortcutsBtn_->setCursor(Qt::PointingHandCursor);
    tabShortcutsBtn_->setStyleSheet(QStringLiteral(
        "QPushButton { background: %1; color: %2; border: none; border-left: 3px solid %3; "
        "text-align: left; padding-left: 12px; font-weight: bold; }"
    ).arg(Theme::SELECTION, Theme::TEXT, Theme::ACCENT));
    sideLayout->addWidget(tabShortcutsBtn_);
    sideLayout->addStretch(1);

    // 오른쪽 내용 영역
    auto* content = new QFrame(body);
    content->setStyleSheet(QStringLiteral("QFrame { background: %1; }").arg(Theme::SURFACE));
    auto* contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(14, 16, 14, 16);
    contentLayout->setSpacing(0);

    grid_ = new QTableWidget(working_.size(), 3, content);
    grid_->setHorizontalHeaderLabels({KR("동작"), KR("단축키 1"), KR("단축키 2")});
    grid_->verticalHeader()->setVisible(false);
    grid_->setSelectionBehavior(QAbstractItemView::SelectItems);
    grid_->setSelectionMode(QAbstractItemView::SingleSelection);
    grid_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    grid_->setShowGrid(true);
    grid_->setAlternatingRowColors(false);
    grid_->setFocusPolicy(Qt::StrongFocus);
    grid_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    grid_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    grid_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    grid_->setColumnWidth(1, 130);
    grid_->setColumnWidth(2, 130);
    grid_->verticalHeader()->setDefaultSectionSize(32);
    grid_->setStyleSheet(QStringLiteral(
        "QTableWidget { background: %1; gridline-color: %2; border: 1px solid %2; color: %3; }"
        "QHeaderView::section { background: %4; color: %3; border: none; border-bottom: 1px solid %2; "
        "border-right: 1px solid %2; padding: 6px 8px; font-weight: bold; }"
        "QTableWidget::item { padding: 4px 8px; }"
        "QTableWidget::item:selected { background: %5; color: %3; }"
    ).arg(Theme::SURFACE, Theme::DIVIDER, Theme::TEXT, Theme::BG, Theme::SELECTION));
    contentLayout->addWidget(grid_);

    bodyLayout->addWidget(side);
    bodyLayout->addWidget(content, 1);
    root->addWidget(body, 1);

    // ----- 하단 푸터 -----
    auto* footer = new QFrame(this);
    footer->setFixedHeight(kFooterH);
    footer->setStyleSheet(QStringLiteral(
        "QFrame { background: %1; border-top: 1px solid %2; }"
    ).arg(Theme::BG, Theme::DIVIDER));
    auto* footerLayout = new QHBoxLayout(footer);
    footerLayout->setContentsMargins(16, 11, 16, 11);
    footerLayout->setSpacing(8);

    resetBtn_ = new QPushButton(KR("초기화"), footer);
    resetBtn_->setFixedSize(84, 30);
    saveBtn_ = new QPushButton(KR("확인"), footer);
    saveBtn_->setFixedSize(84, 30);
    saveBtn_->setStyleSheet(QStringLiteral(
        "QPushButton { background: %1; color: #ffffff; border: none; font-weight: bold; }"
        "QPushButton:hover { background: %2; }"
        "QPushButton:pressed { background: %3; }"
    ).arg(Theme::ACCENT, Theme::ACCENT_HOVER, Theme::ACCENT_PRESSED));
    cancelBtn_ = new QPushButton(KR("취소"), footer);
    cancelBtn_->setFixedSize(84, 30);

    footerLayout->addWidget(resetBtn_);
    footerLayout->addStretch(1);
    footerLayout->addWidget(saveBtn_);
    footerLayout->addWidget(cancelBtn_);
    root->addWidget(footer);

    populateGrid();

    grid_->installEventFilter(this);
    installEventFilter(this);

    connect(grid_, &QTableWidget::cellClicked, this, [this](int row, int col) {
        if (col == 1 || col == 2) beginCapture(row, col);
        else cancelCapture();
    });
    connect(resetBtn_, &QPushButton::clicked, this, &SettingsDialog::resetDefaults);
    connect(saveBtn_, &QPushButton::clicked, this, [this] {
        cancelCapture();
        accept();
    });
    connect(cancelBtn_, &QPushButton::clicked, this, [this] {
        cancelCapture();
        reject();
    });
}

void SettingsDialog::populateGrid() {
    grid_->setRowCount(working_.size());
    for (int i = 0; i < working_.size(); ++i) {
        const auto& sc = working_[i];
        auto* nameItem = new QTableWidgetItem(sc.name);
        nameItem->setFlags(Qt::ItemIsEnabled);
        auto* k1Item = new QTableWidgetItem(sc.key1.toString(QKeySequence::NativeText));
        k1Item->setTextAlignment(Qt::AlignCenter);
        auto* k2Item = new QTableWidgetItem(sc.key2.toString(QKeySequence::NativeText));
        k2Item->setTextAlignment(Qt::AlignCenter);
        grid_->setItem(i, 0, nameItem);
        grid_->setItem(i, 1, k1Item);
        grid_->setItem(i, 2, k2Item);
    }
}

void SettingsDialog::beginCapture(int row, int col) {
    if (captureRow_ == row && captureCol_ == col) return;
    cancelCapture();
    captureRow_ = row;
    captureCol_ = col;
    if (auto* item = grid_->item(row, col)) {
        item->setText(KR("키 입력..."));
    }
    grid_->setFocus();
}

void SettingsDialog::cancelCapture() {
    if (captureRow_ < 0 || captureCol_ < 0) return;
    const auto& sc = working_[captureRow_];
    const QKeySequence& seq = (captureCol_ == 1) ? sc.key1 : sc.key2;
    if (auto* item = grid_->item(captureRow_, captureCol_)) {
        item->setText(seq.toString(QKeySequence::NativeText));
    }
    captureRow_ = -1;
    captureCol_ = -1;
}

void SettingsDialog::applyCapture(const QKeySequence& seq) {
    if (captureRow_ < 0 || captureCol_ < 0) return;
    if (captureCol_ == 1) working_[captureRow_].key1 = seq;
    else working_[captureRow_].key2 = seq;
    if (auto* item = grid_->item(captureRow_, captureCol_)) {
        item->setText(seq.toString(QKeySequence::NativeText));
    }
    captureRow_ = -1;
    captureCol_ = -1;
}

void SettingsDialog::resetDefaults() {
    cancelCapture();
    working_ = defaultShortcuts();
    populateGrid();
}

bool SettingsDialog::eventFilter(QObject* obj, QEvent* event) {
    if (event->type() == QEvent::KeyPress && captureRow_ >= 0 && captureCol_ >= 0) {
        auto* ke = static_cast<QKeyEvent*>(event);
        const int key = ke->key();
        if (key == Qt::Key_Control || key == Qt::Key_Shift || key == Qt::Key_Alt || key == Qt::Key_Meta) {
            return true;
        }
        if (key == Qt::Key_Escape) {
            cancelCapture();
            return true;
        }
        if (key == Qt::Key_Backspace || key == Qt::Key_Delete) {
            applyCapture(QKeySequence());
            return true;
        }
        const Qt::KeyboardModifiers mods = ke->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier);
        applyCapture(QKeySequence(mods | Qt::Key(key)));
        return true;
    }
    return QDialog::eventFilter(obj, event);
}

