#include "Dialogs.h"

#include "ActionListWidget.h"
#include "Common.h"
#include "ImageIO.h"

#include <QCheckBox>
#include <QCompleter>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIntValidator>
#include <QJsonArray>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QEventLoop>
#include <QProgressDialog>
#include <QThread>
#include <memory>
#include <QScreen>
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QTimer>
#include <QShowEvent>
#include <QTextBlock>
#include <QTextCursor>
#include <QVBoxLayout>
#include <QWindow>
#include <QAbstractItemView>

// 모달 작업 동안 같은 백엔드에 중복 접근하지 않고 GUI 이벤트를 처리한다.
bool runAdbTask(QWidget* parent, const QString& message, const std::function<void()>& task) {
    QProgressDialog progress(message, KR("취소"), 0, 0, parent);
    progress.setWindowTitle(QStringLiteral("ADB"));
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setMinimumDuration(300);
    QEventLoop loop;
    std::exception_ptr error;
    std::unique_ptr<QThread> worker(QThread::create([&] {
        try {
            task();
        } catch (...) {
            error = std::current_exception();
        }
    }));
    QObject::connect(worker.get(), &QThread::finished, &loop, &QEventLoop::quit);
    QObject::connect(&progress, &QProgressDialog::canceled, worker.get(), &QThread::requestInterruption);
    const bool enabled = parent->isEnabled();
    parent->setEnabled(false);
    progress.setEnabled(true);
    progress.setValue(0);
    worker->start();
    loop.exec();
    worker->wait();
    parent->setEnabled(enabled);
    if (progress.wasCanceled()) return false;
    if (error) std::rethrow_exception(error);
    return true;
}

// ---------------------------------------------------------------- FitDialog / LogWindow
void FitDialog::showEvent(QShowEvent* event) {
    if (!fitDone_) {
        fitDone_ = true;
        const QSize hint = sizeHint();
        resize(qMax(width(), hint.width() + 16), qMax(height(), hint.height() + 8));
    }
    QDialog::showEvent(event);
}

LogWindow::LogWindow(QWidget* parent) : FitDialog(parent) {
    setWindowTitle(KR("실행 로그"));
    resize(760, 460);
    auto* layout = new QVBoxLayout(this);
    edit_ = new QPlainTextEdit;
    edit_->setReadOnly(true);
    edit_->setMaximumBlockCount(5000);
    layout->addWidget(edit_);
    auto* row = new QHBoxLayout;
    auto* clearBtn = new QPushButton(KR("로그 지우기"));
    connect(clearBtn, &QPushButton::clicked, this, [this] {
        edit_->clear();
        lastMissItem_.clear();
        lastMissCount_ = 0;
    });
    auto* closeBtn = new QPushButton(KR("닫기"));
    connect(closeBtn, &QPushButton::clicked, this, &QWidget::close);
    row->addStretch(1);
    row->addWidget(clearBtn);
    row->addWidget(closeBtn);
    layout->addLayout(row);
}

void LogWindow::append(const QString& text) {
    // 연속된 동일 항목의 재시도 실패 로그는 마지막 줄을 요약 갱신하여 로그 비대화를 방지한다.
    static const QString prefix = QStringLiteral("[SINGLE] ");
    const QString marker = KR(" 인식 실패 / 유사도 ");
    const int markerIdx = text.startsWith(prefix) ? text.indexOf(marker, prefix.size()) : -1;
    const bool isRetryMiss = markerIdx > prefix.size() && text.contains(KR("ms 후 재시도 "));
    if (isRetryMiss) {
        const QString itemName = text.mid(prefix.size(), markerIdx - prefix.size());
        if (itemName == lastMissItem_ && lastMissCount_ > 0 && !edit_->document()->isEmpty()) {
            ++lastMissCount_;
            QTextBlock last = edit_->document()->lastBlock();
            if (last.isValid()) {
                QTextCursor cursor(last);
                cursor.movePosition(QTextCursor::StartOfBlock);
                cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
                cursor.insertText(text + KR(" (누적 보고 %1회)").arg(lastMissCount_));
                edit_->ensureCursorVisible();
                return;
            }
        }
        lastMissItem_ = itemName;
        lastMissCount_ = 1;
    } else {
        lastMissItem_.clear();
        lastMissCount_ = 0;
    }
    edit_->appendPlainText(text);
}

// ---------------------------------------------------------------- ImageViewer
ImageViewer::ImageViewer(const QString& path, QWidget* parent) : QDialog(parent) {
    setWindowTitle(KR("이미지 보기"));
    resize(650, 520);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel(QFileInfo(path).fileName()));
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    auto* label = new QLabel;
    label->setAlignment(Qt::AlignCenter);
    const QPixmap pix(path);
    label->setPixmap(pix);
    label->setMinimumSize(pix.size());
    scroll->setWidget(label);
    layout->addWidget(scroll, 1);
    auto* row = new QHBoxLayout;
    row->addStretch(1);
    auto* btn = new QPushButton(KR("닫기"));
    connect(btn, &QPushButton::clicked, this, &QWidget::close);
    row->addWidget(btn);
    layout->addLayout(row);
}

// ---------------------------------------------------------------- 영역 선택
RegionLabel::RegionLabel(const QPixmap& pixmap, const QSize& originalSize, QWidget* parent)
    : QLabel(parent), originalSize_(originalSize) {
    setPixmap(pixmap);
    setFixedSize(pixmap.size());
    setCursor(Qt::CrossCursor);
}

void RegionLabel::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton) {
        dragging_ = true;
        start_ = end_ = e->position().toPoint();
        update();
    }
}

void RegionLabel::mouseMoveEvent(QMouseEvent* e) {
    if (dragging_) {
        end_ = e->position().toPoint();
        update();
    }
}

void RegionLabel::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton && dragging_) {
        end_ = e->position().toPoint();
        emit selectionChanged();
        update();
    }
}

QRect RegionLabel::displayRect() const {
    if (!dragging_ && start_ == end_) return QRect();
    return QRect(start_, end_).normalized().intersected(rect());
}

std::optional<QRect> RegionLabel::originalRect() const {
    const QRect r = displayRect();
    if (r.width() < 2 || r.height() < 2) return std::nullopt;
    const double sx = static_cast<double>(originalSize_.width()) / width();
    const double sy = static_cast<double>(originalSize_.height()) / height();
    return QRect(static_cast<int>(r.x() * sx), static_cast<int>(r.y() * sy), static_cast<int>(r.width() * sx),
                 static_cast<int>(r.height() * sy));
}

void RegionLabel::paintEvent(QPaintEvent* e) {
    QLabel::paintEvent(e);
    const QRect r = displayRect();
    if (!r.isNull()) {
        QPainter p(this);
        p.setPen(QPen(QColor(QStringLiteral("#4f6bed")), 2));
        QColor fill(QStringLiteral("#4f6bed"));
        fill.setAlpha(40);
        p.setBrush(fill);
        p.drawRect(r);
    }
}

RegionDialog::RegionDialog(const cv::Mat& image, const QString& title, QWidget* parent, QSettings* captureSettings)
    : QDialog(parent) {
    setWindowTitle(title.isEmpty() ? KR("영역 선택") : title);
    const QPixmap pix = QPixmap::fromImage(matToQImage(image));

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel(KR("마우스로 원하는 영역을 드래그하세요.")));
    auto* scroll = new QScrollArea;
    layout->addWidget(scroll, 1);
    info_ = new QLabel(KR("선택 영역: -"));
    layout->addWidget(info_);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &RegionDialog::acceptSelection);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    QSize previewSize(1100, 720);
    if (captureSettings) {
        scroll->setAlignment(Qt::AlignCenter);
        previewSize = setupCaptureWindow(pix.size(), scroll, *captureSettings);
    } else {
        resize(1180, 860);
    }
    const QPixmap scaled = pix.scaled(previewSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    regionLabel_ = new RegionLabel(scaled, pix.size());
    scroll->setWidget(regionLabel_);
    connect(regionLabel_, &RegionLabel::selectionChanged, this, &RegionDialog::onSelectionChanged);
}

QSize RegionDialog::setupCaptureWindow(const QSize& imageSize, QScrollArea* scroll, QSettings& settings) {
    static const QString geometryKey = QStringLiteral("window/captureGeometry");
    static const QString imageSizeKey = QStringLiteral("window/captureImageSize");
    const QRect saved = settings.value(geometryKey).toRect();
    QScreen* target = saved.isValid() ? QGuiApplication::screenAt(saved.center()) : nullptr;
    const bool restored = target != nullptr;
    if (!target) target = parentWidget() ? parentWidget()->screen() : screen();
    setScreen(target);

    // 실제 제목 표시줄과 안내문, 버튼 등 이미지 외 영역을 제외한다.
    create();
    layout()->activate();
    const QMargins frame = windowHandle()->frameMargins();
    const QRect available = target->availableGeometry().marginsRemoved(frame);
    const QSize overhead = size() - scroll->maximumViewportSize();

    // 해상도가 바뀌면 위치만 유지하고 새 이미지에 맞춰 창 크기를 다시 계산한다.
    if (restored && settings.value(imageSizeKey).toSize() == imageSize) {
        resize(saved.size().boundedTo(available.size()));
    } else {
        const QSize limit = (available.size() - overhead).expandedTo(QSize(1, 1));
        resize(imageSize.scaled(imageSize.boundedTo(limit), Qt::KeepAspectRatio) + overhead);
    }
    const QPoint center = parentWidget() ? parentWidget()->frameGeometry().center() : available.center();
    const QPoint origin = restored ? saved.topLeft() : center - rect().center();
    const QPoint lastOrigin = available.bottomRight() - rect().bottomRight();
    const int x = qMax(available.left(), qMin(origin.x(), lastOrigin.x()));
    const int y = qMax(available.top(), qMin(origin.y(), lastOrigin.y()));
    setGeometry(QRect(QPoint(x, y), size()));

    connect(this, &QDialog::finished, this, [this, &settings, imageSize] {
        settings.setValue(geometryKey, geometry());
        settings.setValue(imageSizeKey, imageSize);
    });
    return imageSize.boundedTo(size() - overhead);
}

void RegionDialog::onSelectionChanged() {
    const auto r = regionLabel_->originalRect();
    if (r) info_->setText(KR("선택 영역: X %1 / Y %2 / W %3 / H %4").arg(r->x()).arg(r->y()).arg(r->width()).arg(r->height()));
}

void RegionDialog::acceptSelection() {
    const auto r = regionLabel_->originalRect();
    if (!r) {
        QMessageBox::warning(this, KR("영역 선택"), KR("먼저 영역을 드래그하세요."));
        return;
    }
    resultRect = r;
    accept();
}

// ---------------------------------------------------------------- 좌표 선택
ScreenPointLabel::ScreenPointLabel(const QPixmap& pixmap, const QSize& originalSize, int maxPoints, QWidget* parent)
    : QLabel(parent), originalSize_(originalSize), maxPoints_(qMax(1, maxPoints)) {
    setPixmap(pixmap);
    setFixedSize(pixmap.size());
    setCursor(Qt::CrossCursor);
}

void ScreenPointLabel::setPoints(const QList<QPoint>& pts) {
    points = pts.mid(0, maxPoints_);
    update();
    emit pointsChanged();
}

void ScreenPointLabel::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    const QPoint p = e->position().toPoint();
    if (!rect().contains(p)) return;
    const double sx = static_cast<double>(originalSize_.width()) / qMax(1, width());
    const double sy = static_cast<double>(originalSize_.height()) / qMax(1, height());
    const QPoint original(qMax(0, qMin(originalSize_.width() - 1, static_cast<int>(p.x() * sx))),
                          qMax(0, qMin(originalSize_.height() - 1, static_cast<int>(p.y() * sy))));
    if (maxPoints_ == 1) {
        points = {original};
    } else if (points.size() >= maxPoints_) {
        points = {original};
    } else {
        points.append(original);
    }
    update();
    emit pointsChanged();
}

QPoint ScreenPointLabel::displayPoint(const QPoint& p) const {
    const double sx = static_cast<double>(width()) / qMax(1, originalSize_.width());
    const double sy = static_cast<double>(height()) / qMax(1, originalSize_.height());
    return QPoint(qRound(p.x() * sx), qRound(p.y() * sy));
}

void ScreenPointLabel::paintEvent(QPaintEvent* e) {
    QLabel::paintEvent(e);
    if (points.isEmpty()) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(255, 70, 70), 3));
    if (points.size() >= 2) p.drawLine(displayPoint(points[0]), displayPoint(points[1]));
    for (int i = 0; i < points.size(); ++i) {
        const QPoint dp = displayPoint(points[i]);
        p.setBrush(QColor(255, 70, 70, 170));
        p.drawEllipse(dp, 7, 7);
        const QString mark = (i == 0 && maxPoints_ > 1) ? QStringLiteral("S") : (i == 1 ? QStringLiteral("E") : QStringLiteral("●"));
        p.drawText(dp + QPoint(10, -10), mark);
    }
}

PointPickerDialog::PointPickerDialog(const cv::Mat& image, int pointCount, const QList<QPoint>& initial, QWidget* parent)
    : QDialog(parent), pointCount_(qMax(1, pointCount)) {
    setWindowTitle(KR("좌표 선택"));
    const int maxW = 1100, maxH = 720;
    const QPixmap pix = QPixmap::fromImage(matToQImage(image));
    const QPixmap scaled = pix.scaled(maxW, maxH, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    pointLabel_ = new ScreenPointLabel(scaled, QSize(image.cols, image.rows), pointCount_);
    if (!initial.isEmpty()) pointLabel_->setPoints(initial);

    auto* layout = new QVBoxLayout(this);
    const QString guide = pointCount_ == 1 ? KR("원하는 위치를 화면에서 클릭하세요.")
                                           : KR("시작 위치를 클릭한 뒤 끝 위치를 클릭하세요. 다시 클릭하면 처음부터 선택합니다.");
    layout->addWidget(new QLabel(guide));
    auto* scroll = new QScrollArea;
    scroll->setWidget(pointLabel_);
    scroll->setWidgetResizable(false);
    layout->addWidget(scroll, 1);
    info_ = new QLabel(KR("선택 좌표: -"));
    layout->addWidget(info_);
    auto* row = new QHBoxLayout;
    auto* clearBtn = new QPushButton(KR("선택 초기화"));
    connect(clearBtn, &QPushButton::clicked, this, [this] { pointLabel_->setPoints({}); });
    row->addWidget(clearBtn);
    row->addStretch(1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &PointPickerDialog::acceptPoints);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    row->addWidget(buttons);
    layout->addLayout(row);
    connect(pointLabel_, &ScreenPointLabel::pointsChanged, this, &PointPickerDialog::updateInfo);
    updateInfo();
    resize(qMin(maxW + 80, 1200), qMin(maxH + 150, 880));
}

void PointPickerDialog::updateInfo() {
    const QList<QPoint>& pts = pointLabel_->points;
    if (pts.isEmpty()) info_->setText(KR("선택 좌표: -"));
    else if (pointCount_ == 1) info_->setText(KR("선택 좌표: (%1, %2)").arg(pts[0].x()).arg(pts[0].y()));
    else if (pts.size() == 1) info_->setText(KR("시작: (%1, %2) / 끝: 선택 대기").arg(pts[0].x()).arg(pts[0].y()));
    else info_->setText(KR("시작: (%1, %2) → 끝: (%3, %4)").arg(pts[0].x()).arg(pts[0].y()).arg(pts[1].x()).arg(pts[1].y()));
}

void PointPickerDialog::acceptPoints() {
    if (pointLabel_->points.size() < pointCount_) {
        QMessageBox::warning(this, KR("좌표 선택"), KR("필요한 위치를 화면에서 모두 선택하세요."));
        return;
    }
    resultPoints = pointLabel_->points.mid(0, pointCount_);
    accept();
}

// ---------------------------------------------------------------- ROI 숫자 입력
RoiNumberDialog::RoiNumberDialog(const std::optional<QRect>& roi, QWidget* parent) : FitDialog(parent) {
    setWindowTitle(KR("검색 범위 숫자 입력"));
    setModal(true);
    auto* layout = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    const QRect r = roi.value_or(QRect(0, 0, 0, 0));
    const int values[4] = {r.x(), r.y(), r.width(), r.height()};
    const char* labels[4] = {"X", "Y", "W", "H"};
    auto* validator = new QIntValidator(0, 100000, this);
    for (int i = 0; i < 4; ++i) {
        auto* edit = new QLineEdit(QString::number(values[i]));
        edit->setValidator(validator);
        edit->selectAll();
        edits_.append(edit);
        form->addRow(QLatin1String(labels[i]), edit);
    }
    layout->addLayout(form);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &RoiNumberDialog::acceptValues);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    resize(360, 240);
}

void RoiNumberDialog::acceptValues() {
    int v[4];
    for (int i = 0; i < 4; ++i) {
        bool ok = false;
        const QString t = edits_[i]->text().trimmed();
        v[i] = t.isEmpty() ? 0 : t.toInt(&ok);
        if (!t.isEmpty() && !ok) {
            QMessageBox::warning(this, KR("검색 범위"), KR("X, Y, W, H에는 숫자만 입력하세요."));
            return;
        }
    }
    if (v[2] <= 0 || v[3] <= 0) {
        QMessageBox::warning(this, KR("검색 범위"), KR("W와 H는 1 이상이어야 합니다."));
        return;
    }
    resultRoi = QRect(v[0], v[1], v[2], v[3]);
    accept();
}

// ---------------------------------------------------------------- ActionDialog
namespace {
// Shift 를 누른 상태로 입력되는 기호는 (기본 키 + Shift) 로 환산한다. 예: '!' → '1' + Shift
int baseKeyForShifted(int qtKey, bool* shifted) {
    struct Pair { int from, to; };
    static const Pair table[] = {
        {int(Qt::Key_Exclam), int(Qt::Key_1)},          {int(Qt::Key_At), int(Qt::Key_2)},
        {int(Qt::Key_NumberSign), int(Qt::Key_3)},      {int(Qt::Key_Dollar), int(Qt::Key_4)},
        {int(Qt::Key_Percent), int(Qt::Key_5)},         {int(Qt::Key_AsciiCircum), int(Qt::Key_6)},
        {int(Qt::Key_Ampersand), int(Qt::Key_7)},       {int(Qt::Key_Asterisk), int(Qt::Key_8)},
        {int(Qt::Key_ParenLeft), int(Qt::Key_9)},       {int(Qt::Key_ParenRight), int(Qt::Key_0)},
        {int(Qt::Key_Underscore), int(Qt::Key_Minus)},  {int(Qt::Key_Plus), int(Qt::Key_Equal)},
        {int(Qt::Key_BraceLeft), int(Qt::Key_BracketLeft)}, {int(Qt::Key_BraceRight), int(Qt::Key_BracketRight)},
        {int(Qt::Key_Bar), int(Qt::Key_Backslash)},     {int(Qt::Key_Colon), int(Qt::Key_Semicolon)},
        {int(Qt::Key_QuoteDbl), int(Qt::Key_Apostrophe)}, {int(Qt::Key_Less), int(Qt::Key_Comma)},
        {int(Qt::Key_Greater), int(Qt::Key_Period)},    {int(Qt::Key_Question), int(Qt::Key_Slash)},
        {int(Qt::Key_AsciiTilde), int(Qt::Key_QuoteLeft)}, {int(Qt::Key_Backtab), int(Qt::Key_Tab)},
    };
    for (const Pair& p : table) {
        if (p.from == qtKey) {
            *shifted = true;
            return p.to;
        }
    }
    return qtKey;
}
}  // namespace

ActionDialog::ActionDialog(const std::optional<MacroAction>& action, AdbBackend* backend,
                           const QList<TargetOption>& targetOptions, QWidget* parent)
    : FitDialog(parent), backend_(backend), targetOptions_(targetOptions) {
    setWindowTitle(KR("액션 설정"));
    resize(760, 420);
    action_ = action.has_value() ? *action : MacroAction(QStringLiteral("click_center"));
    const QJsonObject& p = action_.params;
    if (action_.type == QLatin1String("click_xy") || action_.type == QLatin1String("hold")) {
        points_ = {QPoint(p.value(QStringLiteral("x")).toInt(0), p.value(QStringLiteral("y")).toInt(0))};
    } else if (action_.type == QLatin1String("swipe")) {
        points_ = {QPoint(p.value(QStringLiteral("x1")).toInt(0), p.value(QStringLiteral("y1")).toInt(0)),
                   QPoint(p.value(QStringLiteral("x2")).toInt(0), p.value(QStringLiteral("y2")).toInt(0))};
    }

    auto* layout = new QVBoxLayout(this);
    auto* bodyLayout = new QHBoxLayout;
    bodyLayout->setSpacing(12);

    // 왼쪽: 액션 카테고리 목록
    auto* leftPanel = new QWidget;
    leftPanel->setFixedWidth(220);
    auto* leftLayout = new QVBoxLayout(leftPanel);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(6);
    auto* catLabel = new QLabel(KR("액션 카테고리"));
    catLabel->setProperty("strong", true);
    leftLayout->addWidget(catLabel);

    kindList_ = new QListWidget;
    kindList_->setSelectionMode(QAbstractItemView::SingleSelection);
    kindList_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    kindList_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    int selectedRow = 0, rowIdx = 0;
    for (const auto& k : actionKinds()) {
        auto* item = new QListWidgetItem(k.second);
        item->setData(Qt::UserRole, k.first);
        item->setSizeHint(QSize(200, 32));
        kindList_->addItem(item);
        if (k.first == action_.type) selectedRow = rowIdx;
        ++rowIdx;
    }
    leftLayout->addWidget(kindList_, 1);
    bodyLayout->addWidget(leftPanel);

    // 오른쪽: 세부 내용
    detailGroup_ = new QGroupBox(KR("세부 내용"));
    auto* detailOuter = new QVBoxLayout(detailGroup_);
    detailOuter->setContentsMargins(12, 16, 12, 12);
    form_ = new QFormLayout;
    form_->setHorizontalSpacing(10);
    form_->setVerticalSpacing(10);

    centerInfoLabel_ = new QLabel(KR("감지된 이미지의 정중앙 좌표를 자동으로 클릭합니다."));
    centerInfoLabel_->setWordWrap(true);
    form_->addRow(centerInfoLabel_);

    coordWidget_ = new QWidget;
    auto* coordLayout = new QHBoxLayout(coordWidget_);
    coordLayout->setContentsMargins(0, 0, 0, 0);
    coordLabel_ = new QLabel(QStringLiteral("-"));
    coordPick_ = new QPushButton(KR("화면에서 위치 선택"));
    coordLayout->addWidget(coordLabel_, 1);
    coordLayout->addWidget(coordPick_);
    form_->addRow(KR("위치"), coordWidget_);

    duration_ = new QSpinBox;
    duration_->setRange(0, 600000);
    duration_->setSuffix(QStringLiteral(" ms"));
    duration_->setValue(500);
    duration_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    duration_->installEventFilter(this);
    if (QLineEdit* le = duration_->findChild<QLineEdit*>()) le->installEventFilter(this);
    form_->addRow(KR("시간"), duration_);

    // 앱플레이어 키입력: 동작 / 키 입력 / 유지시간
    keyCombo_ = new QComboBox;
    keyCombo_->addItem(KR("없음"), 0);
    for (const KeyDef& k : systemKeyList()) keyCombo_->addItem(k.name, k.code);
    form_->addRow(KR("동작"), keyCombo_);

    appPlayerShortcutEdit_ = new QKeySequenceEdit;
    appPlayerShortcutEdit_->setClearButtonEnabled(true);
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    appPlayerShortcutEdit_->setMaximumSequenceLength(1);
#endif
    form_->addRow(KR("키 입력"), appPlayerShortcutEdit_);

    holdDuration_ = new QSpinBox;
    holdDuration_->setRange(0, 600000);
    holdDuration_->setSuffix(QStringLiteral(" ms"));
    holdDuration_->setValue(60);
    holdDuration_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    holdDuration_->installEventFilter(this);
    if (QLineEdit* le = holdDuration_->findChild<QLineEdit*>()) le->installEventFilter(this);
    form_->addRow(KR("유지시간"), holdDuration_);

    appPlayerShortcutHint_ = new QLabel(KR("키 입력은 유지시간(ms)만큼 눌렀다 떼어 앱플레이어 창에 전송합니다. 1회만 입력할 거면 기본값으로 해보세요."));
    appPlayerShortcutHint_->setWordWrap(true);
    appPlayerShortcutHint_->setProperty("muted", true);
    form_->addRow(appPlayerShortcutHint_);

    textInput_ = new QLineEdit;
    form_->addRow(KR("텍스트"), textInput_);

    targetWidget_ = new QWidget;
    auto* targetV = new QVBoxLayout(targetWidget_);
    targetV->setContentsMargins(0, 0, 0, 0);
    targetV->setSpacing(6);
    targetText_ = new QLineEdit;
    targetText_->setPlaceholderText(KR("대상 이름 (여러 개는 쉼표로 구분)"));
    targetV->addWidget(targetText_);

    auto* targetAddRow = new QHBoxLayout;
    targetAddRow->setContentsMargins(0, 0, 0, 0);
    targetAddRow->setSpacing(6);
    targetCombo_ = new QComboBox;
    targetCombo_->setEditable(true);
    targetCombo_->setInsertPolicy(QComboBox::NoInsert);
    targetCombo_->addItem(QString());
    for (const TargetOption& o : targetOptions_) targetCombo_->addItem(o.display.isEmpty() ? o.name : o.display);
    if (QCompleter* c = targetCombo_->completer()) {
        c->setCaseSensitivity(Qt::CaseInsensitive);
        c->setFilterMode(Qt::MatchContains);
        c->setCompletionMode(QCompleter::PopupCompletion);
    }
    if (targetCombo_->lineEdit()) targetCombo_->lineEdit()->setPlaceholderText(KR("항목 또는 폴더 이름 검색"));
    targetAddBtn_ = new QPushButton(KR("추가"));
    targetAddRow->addWidget(targetCombo_, 1);
    targetAddRow->addWidget(targetAddBtn_);
    targetV->addLayout(targetAddRow);
    form_->addRow(KR("대상"), targetWidget_);

    detailOuter->addLayout(form_);
    detailOuter->addStretch(1);
    bodyLayout->addWidget(detailGroup_, 1);
    layout->addLayout(bodyLayout, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &ActionDialog::acceptAction);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    kindList_->setCurrentRow(selectedRow);
    duration_->setValue(p.value(QStringLiteral("duration_ms")).toInt(500));
    if (action_.type == QLatin1String("keyevent")) {
        holdDuration_->setValue(qMax(0, p.value(QStringLiteral("hold_ms")).toInt(60)));
        const QString shortcutStr = p.value(QStringLiteral("shortcut")).toString().trimmed();
        if (!shortcutStr.isEmpty()) {
            appPlayerShortcutEdit_->setKeySequence(QKeySequence::fromString(shortcutStr, QKeySequence::PortableText));
            keyCombo_->setCurrentIndex(0);   // 키 입력이 있으면 동작은 '없음'
        } else {
            const int keycode = p.value(QStringLiteral("keycode")).toInt(0);
            int keyIdx = keyCombo_->findData(keycode);
            if (keyIdx < 0 && keycode > 0) {   // 목록에 없는 코드는 이름을 붙여 그대로 보존한다
                QString fallback = p.value(QStringLiteral("key_name")).toString();
                if (fallback.isEmpty()) fallback = keyNameForCode(keycode);
                keyCombo_->addItem(fallback, keycode);
                keyIdx = keyCombo_->count() - 1;
            }
            keyCombo_->setCurrentIndex(keyIdx >= 0 ? keyIdx : 0);
        }
    }
    textInput_->setText(p.value(QStringLiteral("text")).toString());

    QStringList initialNames;
    auto addUnique = [&](const QString& nm) {
        if (nm.isEmpty()) return;
        for (const QString& e : initialNames)
            if (e.compare(nm, Qt::CaseInsensitive) == 0) return;
        initialNames << nm;
    };
    const QJsonValue rawTargets = p.value(QStringLiteral("targets"));
    if (rawTargets.isArray() && !rawTargets.toArray().isEmpty()) {
        for (const QJsonValue& t : rawTargets.toArray())
            if (t.isObject()) addUnique(t.toObject().value(QStringLiteral("target_name")).toString().trimmed());
    }
    if (initialNames.isEmpty()) {
        for (const QString& part : p.value(QStringLiteral("target_name")).toString().trimmed().split(QLatin1Char(',')))
            addUnique(part.trimmed());
    }
    targetText_->setText(initialNames.join(QStringLiteral(", ")));

    connect(kindList_, &QListWidget::currentRowChanged, this, [this](int) { updateVisibility(); });
    connect(coordPick_, &QPushButton::clicked, this, &ActionDialog::pickCoordinates);
    connect(appPlayerShortcutEdit_, &QKeySequenceEdit::keySequenceChanged, this, [this](const QKeySequence& seq) {
        if (!seq.isEmpty()) keyCombo_->setCurrentIndex(0);   // 단축키 입력 시 '없음'으로 자동 이동
    });
    connect(targetAddBtn_, &QPushButton::clicked, this, &ActionDialog::addSelectedTarget);
    updateVisibility();
    updateCoordLabel();
}

QString ActionDialog::currentKind() const {
    if (QListWidgetItem* item = kindList_->currentItem()) {
        const QString data = item->data(Qt::UserRole).toString();
        if (!data.isEmpty()) return data;
    }
    return QStringLiteral("click_center");
}

void ActionDialog::setRowVisible(QWidget* field, bool visible) {
    field->setVisible(visible);
    if (QWidget* label = form_->labelForField(field)) label->setVisible(visible);
}

void ActionDialog::updateVisibility() {
    const QString kind = currentKind();
    detailGroup_->setTitle(KR("세부 내용 - ") + actionLabel(kind));
    centerInfoLabel_->setVisible(kind == QLatin1String("click_center"));
    setRowVisible(coordWidget_, kind == QLatin1String("click_xy") || kind == QLatin1String("hold") || kind == QLatin1String("swipe"));
    setRowVisible(duration_, kind == QLatin1String("hold") || kind == QLatin1String("swipe") || kind == QLatin1String("wait"));
    const bool appPlayerInput = kind == QLatin1String("keyevent");
    setRowVisible(keyCombo_, appPlayerInput);
    setRowVisible(appPlayerShortcutEdit_, appPlayerInput);
    setRowVisible(holdDuration_, appPlayerInput);
    setRowVisible(appPlayerShortcutHint_, appPlayerInput);
    setRowVisible(textInput_, kind == QLatin1String("text"));
    setRowVisible(targetWidget_, kind == QLatin1String("enable_target") || kind == QLatin1String("disable_target"));
    coordPick_->setText(kind == QLatin1String("swipe") ? KR("시작/끝 위치 선택") : KR("화면에서 위치 선택"));
    if ((kind == QLatin1String("click_xy") || kind == QLatin1String("hold")) && points_.size() > 1) points_ = points_.mid(0, 1);
    updateCoordLabel();
}

void ActionDialog::selectSpinBoxNumber(QSpinBox* spin) {
    if (!spin) return;
    QLineEdit* le = spin->findChild<QLineEdit*>();
    if (!le) return;
    const int numLen = spin->cleanText().length();
    le->setSelection(0, numLen);
}

bool ActionDialog::eventFilter(QObject* obj, QEvent* event) {
    if (event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::FocusIn) {
        for (QSpinBox* spin : {duration_, holdDuration_}) {
            if (!spin) continue;
            QLineEdit* le = spin->findChild<QLineEdit*>();
            if (obj == spin || obj == le) {
                QTimer::singleShot(0, spin, [this, spin] { selectSpinBoxNumber(spin); });
                break;
            }
        }
    }
    return FitDialog::eventFilter(obj, event);
}

void ActionDialog::updateCoordLabel() {
    const QString kind = currentKind();
    if (kind == QLatin1String("swipe")) {
        if (points_.size() >= 2)
            coordLabel_->setText(QStringLiteral("(%1, %2) → (%3, %4)").arg(points_[0].x()).arg(points_[0].y()).arg(points_[1].x()).arg(points_[1].y()));
        else if (points_.size() == 1)
            coordLabel_->setText(KR("시작 (%1, %2) / 끝 미지정").arg(points_[0].x()).arg(points_[0].y()));
        else
            coordLabel_->setText(KR("시작/끝 위치 미지정"));
    } else if (kind == QLatin1String("click_xy") || kind == QLatin1String("hold")) {
        if (!points_.isEmpty()) coordLabel_->setText(QStringLiteral("(%1, %2)").arg(points_[0].x()).arg(points_[0].y()));
        else coordLabel_->setText(KR("위치 미지정"));
    } else {
        coordLabel_->setText(QStringLiteral("-"));
    }
}

void ActionDialog::addSelectedTarget() {
    const QString raw = targetCombo_->currentText().trimmed();
    if (raw.isEmpty()) return;
    QString canonical = raw;
    for (const TargetOption& o : targetOptions_) {
        if (o.name.trimmed().compare(raw, Qt::CaseInsensitive) == 0 || o.display.trimmed().compare(raw, Qt::CaseInsensitive) == 0) {
            canonical = o.name.isEmpty() ? o.display : o.name;
            break;
        }
    }
    QStringList items;
    for (const QString& part : targetText_->text().split(QLatin1Char(',')))
        if (!part.trimmed().isEmpty()) items << part.trimmed();
    bool exists = false;
    for (const QString& e : items)
        if (e.compare(canonical, Qt::CaseInsensitive) == 0) exists = true;
    if (!exists) {
        items << canonical;
        targetText_->setText(items.join(QStringLiteral(", ")));
    }
    targetCombo_->blockSignals(true);
    targetCombo_->setCurrentIndex(0);
    targetCombo_->setCurrentText(QString());
    targetCombo_->blockSignals(false);
}

void ActionDialog::resolveTargets(QList<QJsonObject>& resolved, QStringList& unknown) const {
    QStringList rawParts;
    for (const QString& part : targetText_->text().split(QLatin1Char(',')))
        if (!part.trimmed().isEmpty()) rawParts << part.trimmed();
    if (rawParts.isEmpty()) {
        const QString comboText = targetCombo_->currentText().trimmed();
        if (!comboText.isEmpty()) rawParts << comboText;
    }
    QSet<QString> seen;
    for (const QString& part : rawParts) {
        const QString key = part.toLower();
        if (seen.contains(key)) continue;
        seen.insert(key);
        QList<TargetOption> matches;
        for (const TargetOption& o : targetOptions_)
            if (o.name.trimmed().compare(part, Qt::CaseInsensitive) == 0 || o.display.trimmed().compare(part, Qt::CaseInsensitive) == 0)
                matches << o;
        if (matches.isEmpty()) {
            unknown << part;
            continue;
        }
        QSet<QString> listKinds;
        for (const TargetOption& m : matches)
            if (!m.listKind.isEmpty()) listKinds.insert(m.listKind);
        QJsonObject o;
        o.insert(QStringLiteral("target_name"), matches.first().name.isEmpty() ? part : matches.first().name);
        o.insert(QStringLiteral("target_type"), matches.first().type.isEmpty() ? QStringLiteral("item") : matches.first().type);
        o.insert(QStringLiteral("list_kind"), listKinds.size() == 1 ? *listKinds.begin() : QString());
        resolved.append(o);
    }
}

void ActionDialog::pickCoordinates() {
    if (!backend_) {
        QMessageBox::warning(this, KR("좌표 선택"), KR("ADB 백엔드가 준비되지 않았습니다."));
        return;
    }
    cv::Mat screen;
    try {
        if (!runAdbTask(this, KR("화면 캡처 중…"), [&] { screen = backend_->screencap(); })) return;
    } catch (const std::exception& exc) {
        const QString msg = dynamic_cast<const AdbError*>(&exc) ? static_cast<const AdbError&>(exc).message : QString::fromUtf8(exc.what());
        QMessageBox::warning(this, KR("좌표 선택"), KR("먼저 앱플레이어에 연결하세요.\n\n") + msg);
        return;
    }
    const int count = currentKind() == QLatin1String("swipe") ? 2 : 1;
    PointPickerDialog dlg(screen, count, points_.mid(0, count), this);
    if (dlg.exec() == QDialog::Accepted) {
        points_ = dlg.resultPoints;
        updateCoordLabel();
    }
}

void ActionDialog::acceptAction() {
    const QString kind = currentKind();
    const int need = kind == QLatin1String("swipe") ? 2 : ((kind == QLatin1String("click_xy") || kind == QLatin1String("hold")) ? 1 : 0);
    if (need && points_.size() < need) {
        QMessageBox::warning(this, KR("액션 설정"), KR("화면에서 위치를 먼저 선택하세요."));
        return;
    }
    if (kind == QLatin1String("enable_target") || kind == QLatin1String("disable_target")) {
        QList<QJsonObject> targets;
        QStringList unknown;
        resolveTargets(targets, unknown);
        if (!unknown.isEmpty()) {
            QMessageBox::warning(this, KR("액션 설정"), KR("리스트에서 찾을 수 없는 대상이 있습니다:\n") + unknown.join(QStringLiteral(", ")));
            return;
        }
        if (targets.isEmpty()) {
            QMessageBox::warning(this, KR("액션 설정"), KR("활성화/비활성화할 리스트 항목 또는 폴더를 1개 이상 입력하세요."));
            return;
        }
    }
    accept();
}

MacroAction ActionDialog::getAction() const {
    const QString kind = currentKind();
    QJsonObject p;
    if (kind == QLatin1String("click_xy") || kind == QLatin1String("hold")) {
        p.insert(QStringLiteral("x"), points_[0].x());
        p.insert(QStringLiteral("y"), points_[0].y());
    }
    if (kind == QLatin1String("hold")) {
        p.insert(QStringLiteral("duration_ms"), duration_->value());
    } else if (kind == QLatin1String("swipe")) {
        p.insert(QStringLiteral("x1"), points_[0].x());
        p.insert(QStringLiteral("y1"), points_[0].y());
        p.insert(QStringLiteral("x2"), points_[1].x());
        p.insert(QStringLiteral("y2"), points_[1].y());
        p.insert(QStringLiteral("duration_ms"), duration_->value());
    } else if (kind == QLatin1String("wait")) {
        p.insert(QStringLiteral("duration_ms"), duration_->value());
    } else if (kind == QLatin1String("keyevent")) {
        p.insert(QStringLiteral("keycode"), keyCombo_->currentData().toInt());
        p.insert(QStringLiteral("key_name"), keyCombo_->currentText());
        p.insert(QStringLiteral("hold_ms"), holdDuration_->value());
        const QKeySequence seq = appPlayerShortcutEdit_->keySequence();
        if (!seq.isEmpty()) {
            const QKeyCombination combo = seq[0];
            bool shifted = false;
            const int qtKey = baseKeyForShifted(static_cast<int>(combo.key()), &shifted);
            int scKeycode = 0;
            for (const KeyDef& k : keyboardKeyList()) {
                if (k.qtKey == qtKey && qtKey != 0) {
                    scKeycode = k.code;
                    break;
                }
            }
            const Qt::KeyboardModifiers mods = combo.keyboardModifiers();
            p.insert(QStringLiteral("shortcut"), seq.toString(QKeySequence::PortableText));
            p.insert(QStringLiteral("shortcut_ctrl"), mods.testFlag(Qt::ControlModifier));
            p.insert(QStringLiteral("shortcut_alt"), mods.testFlag(Qt::AltModifier));
            p.insert(QStringLiteral("shortcut_shift"), mods.testFlag(Qt::ShiftModifier) || shifted);
            p.insert(QStringLiteral("shortcut_keycode"), scKeycode);
        }
    } else if (kind == QLatin1String("text")) {
        p.insert(QStringLiteral("text"), textInput_->text());
    } else if (kind == QLatin1String("enable_target") || kind == QLatin1String("disable_target")) {
        QList<QJsonObject> targets;
        QStringList unknown;
        resolveTargets(targets, unknown);
        QJsonArray arr;
        QStringList names;
        for (const QJsonObject& t : targets) {
            arr.append(t);
            names << t.value(QStringLiteral("target_name")).toString();
        }
        p.insert(QStringLiteral("targets"), arr);
        p.insert(QStringLiteral("target_name"), names.join(QStringLiteral(", ")));
        if (targets.size() == 1) {
            p.insert(QStringLiteral("target_type"), targets[0].value(QStringLiteral("target_type")));
            p.insert(QStringLiteral("list_kind"), targets[0].value(QStringLiteral("list_kind")));
        } else {
            p.insert(QStringLiteral("target_type"), QStringLiteral("multi"));
            p.insert(QStringLiteral("list_kind"), QString());
        }
    }
    return MacroAction(kind, p);
}

// ---------------------------------------------------------------- 앱플레이어 / ADB 통합 설정
PlayerAdbSettingsDialog::PlayerAdbSettingsDialog(AdbBackend* backend, const QString& playerKey, const QString& endpoint,
                                                 QWidget* parent)
    : FitDialog(parent), backend_(backend) {
    setWindowTitle(KR("앱플레이어 설정"));
    resize(720, 380);
    auto* layout = new QVBoxLayout(this);

    // 1. 앱플레이어 & 연결 디바이스
    auto* playerGroup = new QGroupBox(KR("앱플레이어 연결"));
    auto* playerForm = new QFormLayout(playerGroup);
    playerCombo_ = new QComboBox;
    for (const auto& c : AdbBackend::playerChoices()) playerCombo_->addItem(c.second, c.first);
    const int idx = playerCombo_->findData(playerKey);
    playerCombo_->setCurrentIndex(idx >= 0 ? idx : 0);

    deviceCombo_ = new QComboBox;
    deviceCombo_->setEditable(true);
    deviceCombo_->setInsertPolicy(QComboBox::NoInsert);
    deviceCombo_->setMinimumWidth(280);
    auto* refreshBtn = new QPushButton(KR("새로고침"));
    auto* deviceRow = new QHBoxLayout;
    deviceRow->setContentsMargins(0, 0, 0, 0);
    deviceRow->setSpacing(6);
    deviceRow->addWidget(deviceCombo_, 1);
    deviceRow->addWidget(refreshBtn);

    playerForm->addRow(KR("앱플레이어"), playerCombo_);
    playerForm->addRow(KR("연결 디바이스"), deviceRow);
    layout->addWidget(playerGroup);

    // 2. ADB 실행 파일
    auto* adbGroup = new QGroupBox(KR("ADB 실행 파일"));
    auto* adbForm = new QFormLayout(adbGroup);
    modeCombo_ = new QComboBox;
    modeCombo_->addItem(KR("자동 (포함된 ADB → PATH)"), QStringLiteral("auto"));
    modeCombo_->addItem(KR("직접 지정"), QStringLiteral("manual"));
    adbForm->addRow(KR("ADB 방식"), modeCombo_);

    auto* pathRow = new QHBoxLayout;
    pathRow->setContentsMargins(0, 0, 0, 0);
    pathRow->setSpacing(6);
    pathEdit_ = new QLineEdit;
    pathEdit_->setPlaceholderText(QStringLiteral("예: C:\\Android\\platform-tools\\adb.exe"));
    browseBtn_ = new QPushButton(KR("찾아보기"));
    pathRow->addWidget(pathEdit_, 1);
    pathRow->addWidget(browseBtn_);
    adbForm->addRow(KR("ADB 경로"), pathRow);

    candidatesCombo_ = new QComboBox;
    candidatesCombo_->setMinimumWidth(440);
    auto* searchBtn = new QPushButton(KR("다시 검색"));
    auto* candRow = new QHBoxLayout;
    candRow->setContentsMargins(0, 0, 0, 0);
    candRow->setSpacing(6);
    candRow->addWidget(candidatesCombo_, 1);
    candRow->addWidget(searchBtn);
    adbForm->addRow(KR("검색 결과"), candRow);
    layout->addWidget(adbGroup);

    auto* info = new QLabel(KR("자동 모드에서는 프로그램에 포함된 tools\\adb\\adb.exe를 우선 사용하며, 없을 경우 PATH에서 찾습니다."));
    info->setWordWrap(true);
    info->setProperty("muted", true);
    layout->addWidget(info);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &PlayerAdbSettingsDialog::acceptSettings);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    connect(playerCombo_, &QComboBox::currentIndexChanged, this, [this](int) { refreshDevices(true); });
    connect(refreshBtn, &QPushButton::clicked, this, [this] { refreshDevices(false); });
    connect(browseBtn_, &QPushButton::clicked, this, &PlayerAdbSettingsDialog::browseAdb);
    connect(searchBtn, &QPushButton::clicked, this, &PlayerAdbSettingsDialog::searchAdb);
    connect(candidatesCombo_, &QComboBox::currentIndexChanged, this, [this](int) { applyCandidate(); });
    connect(modeCombo_, &QComboBox::currentIndexChanged, this, [this](int) { updateAdbEnabled(); });

    if (!backend->manualAdbPath.isEmpty()) {
        modeCombo_->setCurrentIndex(modeCombo_->findData(QStringLiteral("manual")));
        pathEdit_->setText(backend->manualAdbPath);
    } else {
        modeCombo_->setCurrentIndex(modeCombo_->findData(QStringLiteral("auto")));
        if (!backend->adbPath.isEmpty()) pathEdit_->setText(backend->adbPath);
    }
    searchAdb();
    updateAdbEnabled();
    QTimer::singleShot(0, this, [this, endpoint] { refreshDevices(true, &endpoint); });
}

QString PlayerAdbSettingsDialog::selectedPlayerKey() const {
    const QString k = playerCombo_->currentData().toString();
    return k.isEmpty() ? QStringLiteral("auto") : k;
}

void PlayerAdbSettingsDialog::refreshDevices(bool silent, const QString* preserveEndpoint) {
    const QString current = preserveEndpoint ? *preserveEndpoint : deviceCombo_->currentText().trimmed();
    const QString key = selectedPlayerKey();
    deviceCombo_->setEnabled(key != QLatin1String("auto"));
    QStringList devices;
    try {
        if (!runAdbTask(this, KR("디바이스 검색 중…"), [&] { devices = backend_->listDevices(); })) silent = true;
    } catch (const std::exception& exc) {
        if (!silent) {
            const QString msg = dynamic_cast<const AdbError*>(&exc) ? static_cast<const AdbError&>(exc).message : QString::fromUtf8(exc.what());
            QMessageBox::warning(this, KR("앱플레이어 설정"), msg);
            return;
        }
    }
    const QStringList presets = AdbBackend::suggestedEndpoints(key);
    const QStringList active = AdbBackend::activeEndpoints(key);
    QStringList merged;
    for (const QString& e : active + devices + presets)
        if (!e.isEmpty() && !merged.contains(e)) merged << e;
    const QSignalBlocker blocker(deviceCombo_);
    deviceCombo_->clear();
    deviceCombo_->addItems(merged);
    const bool unavailable = !active.isEmpty() && !active.contains(current) && !devices.contains(current) &&
                             (presets.contains(current) || (silent && !preserveEndpoint));
    if (!current.isEmpty() && !unavailable) {
        if (!merged.contains(current)) deviceCombo_->addItem(current);
        deviceCombo_->setCurrentText(current);
    } else if (!merged.isEmpty()) {
        deviceCombo_->setCurrentIndex(0);
    }
    if (!silent)
        QMessageBox::information(this, KR("앱플레이어 설정"),
                                 KR("연결된 디바이스 %1개 / 후보 %2개를 찾았습니다.").arg(devices.size()).arg(merged.size()));
}

void PlayerAdbSettingsDialog::browseAdb() {
    const QString path = QFileDialog::getOpenFileName(this, KR("adb.exe 선택"), pathEdit_->text(),
                                                      QStringLiteral("ADB executable (adb.exe *.exe);;All files (*)"));
    if (!path.isEmpty()) {
        modeCombo_->setCurrentIndex(modeCombo_->findData(QStringLiteral("manual")));
        pathEdit_->setText(path);
    }
}

void PlayerAdbSettingsDialog::searchAdb() {
    const QSignalBlocker blocker(candidatesCombo_);
    candidatesCombo_->clear();
    const auto candidates = backend_->findAdbCandidates();
    for (const auto& c : candidates) candidatesCombo_->addItem(c.second + QStringLiteral("  |  ") + c.first, c.first);
    if (!candidates.isEmpty()) {
        candidatesCombo_->setCurrentIndex(0);
        if (modeCombo_->currentData().toString() == QLatin1String("auto")) pathEdit_->setText(candidates.first().first);
    } else {
        candidatesCombo_->addItem(KR("검색된 ADB가 없습니다."), QString());
    }
}

void PlayerAdbSettingsDialog::applyCandidate() {
    const QString path = candidatesCombo_->currentData().toString();
    if (!path.isEmpty() && modeCombo_->currentData().toString() == QLatin1String("auto")) pathEdit_->setText(path);
}

void PlayerAdbSettingsDialog::updateAdbEnabled() {
    const bool manual = modeCombo_->currentData().toString() == QLatin1String("manual");
    pathEdit_->setReadOnly(!manual);
    browseBtn_->setEnabled(manual);
}

void PlayerAdbSettingsDialog::acceptSettings() {
    if (modeCombo_->currentData().toString() == QLatin1String("manual")) {
        const QString path = pathEdit_->text().trimmed();
        if (path.isEmpty() || !QFileInfo(path).isFile()) {
            QMessageBox::warning(this, KR("앱플레이어 설정"), KR("유효한 adb.exe(또는 앱플레이어 ADB 실행 파일)를 지정하세요."));
            return;
        }
    }
    accept();
}

PlayerAdbSettingsDialog::Result PlayerAdbSettingsDialog::resultSettings() const {
    return {selectedPlayerKey(), deviceCombo_->currentText().trimmed(), modeCombo_->currentData().toString(),
            pathEdit_->text().trimmed()};
}
