#include "Theme.h"

#include <QColor>
#include <QDir>
#include <QHash>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPen>
#include <QPixmap>
#include <QStyleFactory>

namespace Theme {
namespace {

QString g_iconDir;

QImage newImage(int size) {
    QImage img(size, size, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    return img;
}

QImage chevron(const QString& dir, const QString& color, int size = 12) {
    QImage img = newImage(size);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(QColor(color), 1.6);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    p.setPen(pen);
    const double c = size / 2.0, a = size * 0.17;
    QPointF pts[3];
    if (dir == QLatin1String("down")) { pts[0] = {c - 2 * a, c - a}; pts[1] = {c, c + a}; pts[2] = {c + 2 * a, c - a}; }
    else if (dir == QLatin1String("up")) { pts[0] = {c - 2 * a, c + a}; pts[1] = {c, c - a}; pts[2] = {c + 2 * a, c + a}; }
    else { pts[0] = {c - a, c - 2 * a}; pts[1] = {c + a, c}; pts[2] = {c - a, c + 2 * a}; }
    QPainterPath path(pts[0]);
    path.lineTo(pts[1]);
    path.lineTo(pts[2]);
    p.drawPath(path);
    return img;
}

QImage checkbox(bool checked, bool enabled, int size = 16) {
    QImage img = newImage(size);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF rect(1, 1, size - 2, size - 2);
    p.setPen(Qt::NoPen);
    if (checked) {
        p.setBrush(QColor(enabled ? ACCENT : QStringLiteral("#c3cbe9")));
        p.drawRoundedRect(rect, 3.5, 3.5);
        QPen pen(QColor(QStringLiteral("#ffffff")), 1.9);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        p.setPen(pen);
        QPainterPath path(QPointF(size * 0.27, size * 0.52));
        path.lineTo(size * 0.43, size * 0.68);
        path.lineTo(size * 0.74, size * 0.34);
        p.drawPath(path);
    } else {
        p.setBrush(QColor(enabled ? QStringLiteral("#d3d8e0") : QStringLiteral("#e4e7ec")));
        p.drawRoundedRect(rect, 3.5, 3.5);
        p.setBrush(QColor(SURFACE));
        p.drawRoundedRect(rect.adjusted(1.5, 1.5, -1.5, -1.5), 2.5, 2.5);
    }
    return img;
}

QImage folderImage(int size = 32) {
    QImage img = newImage(size);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    const double s = size / 32.0;
    p.setBrush(QColor(QStringLiteral("#f2b84b")));
    p.drawRoundedRect(QRectF(3 * s, 6 * s, 12 * s, 7 * s), 2 * s, 2 * s);
    p.setBrush(QColor(QStringLiteral("#f7c964")));
    p.drawRoundedRect(QRectF(3 * s, 10 * s, 26 * s, 17 * s), 3 * s, 3 * s);
    return img;
}

QImage playImage(int size = 32) {
    QImage img = newImage(size);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    const double s = size / 32.0;
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(ACCENT));
    p.drawEllipse(QRectF(3 * s, 3 * s, 26 * s, 26 * s));
    QPainterPath tri(QPointF(13 * s, 10 * s));
    tri.lineTo(23 * s, 16 * s);
    tri.lineTo(13 * s, 22 * s);
    tri.closeSubpath();
    p.setBrush(QColor(QStringLiteral("#ffffff")));
    p.drawPath(tri);
    return img;
}

QString ensureIcons() {
    if (!g_iconDir.isEmpty()) return g_iconDir;
    QDir d(QDir::temp().filePath(QStringLiteral("1PImageMacro_theme")));
    d.mkpath(QStringLiteral("."));
    struct Entry { const char* name; QImage img; };
    const Entry entries[] = {
        {"down.png", chevron(QStringLiteral("down"), MUTED)},
        {"down_disabled.png", chevron(QStringLiteral("down"), DISABLED_TEXT)},
        {"up.png", chevron(QStringLiteral("up"), MUTED)},
        {"up_disabled.png", chevron(QStringLiteral("up"), DISABLED_TEXT)},
        {"right.png", chevron(QStringLiteral("right"), MUTED)},
        {"check_off.png", checkbox(false, true)},
        {"check_off_disabled.png", checkbox(false, false)},
        {"check_on.png", checkbox(true, true)},
        {"check_on_disabled.png", checkbox(true, false)},
    };
    for (const Entry& e : entries) e.img.save(d.filePath(QLatin1String(e.name)));
    g_iconDir = d.absolutePath();
    return g_iconDir;
}

QString url(const char* name) { return QStringLiteral("url(") + ensureIcons() + QLatin1Char('/') + QLatin1String(name) + QLatin1Char(')'); }

const char* kQss = R"QSS(
* { font-size: @FS@px; }
QWidget { color: @TEXT@; }
QMainWindow, QDialog, QMessageBox, QInputDialog, QWidget#ImageMacroMainForm { background: @BG@; }
QLabel, QCheckBox, QGroupBox { background: transparent; }
QLabel:disabled, QCheckBox:disabled { color: @DIS_TEXT@; }

QLabel#titleLabel { font-size: 21px; font-weight: 700; }
QLabel[sectionTitle="true"], QLabel#appPlayerTitle { font-size: 14px; font-weight: 700; }
QLabel#appPlayerTitle, QLabel#actionTitle { padding-right: 10px; }
QLabel[strong="true"] { font-weight: 600; }
QLabel[muted="true"] { color: @MUTED@; }

QPushButton {
    background: @BTN@; color: @TEXT@; border: none; border-radius: @BR@px;
    padding: 3px 10px; min-height: 18px;
}
QPushButton:hover { background: @BTN_H@; }
QPushButton:pressed { background: @BTN_P@; }
QPushButton:disabled { background: @DIS_BG@; color: @DIS_TEXT@; }
QPushButton:default, QPushButton#captureButton, QPushButton#startButton[running="true"] {
    background: @ACCENT@; color: #ffffff; font-weight: 600;
}
QPushButton:default:hover, QPushButton#captureButton:hover { background: @ACCENT_H@; }
QPushButton:default:pressed, QPushButton#captureButton:pressed { background: @ACCENT_P@; }
QPushButton:default:disabled, QPushButton#captureButton:disabled { background: @DIS_BG@; color: @DIS_TEXT@; }
QPushButton#startButton[running="true"]:disabled { background: @ACCENT@; color: #ffffff; }
QToolButton { background: transparent; border: none; border-radius: @BR@px; padding: 2px; }
QToolButton:hover { background: @BTN@; }
QToolButton[listHelp="true"] {
    background: @BTN@; color: @MUTED@; border-radius: @BR@px;
    font-weight: 700; font-size: 11px; padding: 0px;
}
QToolButton[listHelp="true"]:hover { background: @BTN_H@; color: @TEXT@; }

QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox, QTextEdit, QPlainTextEdit {
    background: @FIELD@; color: @TEXT@; border: 1px solid transparent; border-radius: @R@px;
    padding: 3px 8px; selection-background-color: @ACCENT@; selection-color: #ffffff;
}
QTextEdit, QPlainTextEdit { background: @SURFACE@; padding: 6px 8px; }
QComboBox, QComboBox:hover { background: @SURFACE@; }
QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox { background: @SURFACE@; border: 1px solid @FBORDER@; }
QLineEdit:hover, QSpinBox:hover, QDoubleSpinBox:hover, QComboBox:hover { background: @SURFACE@; border: 1px solid @FBORDER_H@; }
QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus,
QTextEdit:focus, QPlainTextEdit:focus { background: @SURFACE@; border: 1px solid @ACCENT@; }
QLineEdit:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled, QComboBox:disabled {
    background: @DIS_BG@; color: @DIS_TEXT@; border: 1px solid @DIVIDER@;
}
QLineEdit:read-only { background: @DIS_BG@; }
QAbstractSpinBox QLineEdit, QComboBox QLineEdit,
QAbstractSpinBox QLineEdit:hover, QAbstractSpinBox QLineEdit:focus,
QComboBox QLineEdit:hover, QComboBox QLineEdit:focus { background: transparent; border: none; padding: 0; margin: 0; }

QSpinBox, QDoubleSpinBox { padding-right: 18px; }
QSpinBox::up-button, QDoubleSpinBox::up-button, QSpinBox::down-button, QDoubleSpinBox::down-button {
    subcontrol-origin: border; width: 16px; background: transparent; border: none;
}
QSpinBox::up-button, QDoubleSpinBox::up-button { subcontrol-position: top right; }
QSpinBox::down-button, QDoubleSpinBox::down-button { subcontrol-position: bottom right; }
QSpinBox::up-arrow, QDoubleSpinBox::up-arrow { image: @UP@; width: 10px; height: 10px; }
QSpinBox::down-arrow, QDoubleSpinBox::down-arrow { image: @DOWN@; width: 10px; height: 10px; }
QSpinBox::up-arrow:disabled, QDoubleSpinBox::up-arrow:disabled { image: @UP_D@; }
QSpinBox::down-arrow:disabled, QDoubleSpinBox::down-arrow:disabled { image: @DOWN_D@; }

QComboBox { padding-right: 22px; combobox-popup: 0; }
QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: center right; width: 20px; border: none; background: transparent; }
QComboBox::down-arrow { image: @DOWN@; width: 10px; height: 10px; }
QComboBox::down-arrow:disabled { image: @DOWN_D@; }
QComboBox QAbstractItemView {
    background: @SURFACE@; border: 1px solid @DIVIDER@; outline: 0; padding: 2px;
    selection-background-color: @SEL@; selection-color: @TEXT@;
}
QComboBox QAbstractItemView::item { min-height: 22px; padding: 0 6px; border-radius: 3px; }
QComboBox:editable QAbstractItemView, QComboBox:editable QAbstractItemView::item { background: @SURFACE@; }
QComboBox:editable QAbstractItemView::item:selected { background: @SEL@; color: @TEXT@; }

QTreeWidget, QTreeView, QListWidget, QListView {
    background: @SURFACE@; border: none; border-radius: 6px; outline: 0;
    alternate-background-color: @SURFACE@;
}
QListWidget::item { padding: 4px; margin: 1px 2px; border-radius: 4px; }
QListWidget::item:hover { background: @HOVER_ROW@; }
QTreeWidget { show-decoration-selected: 1; }
QTreeWidget::item { padding: 4px; margin: 0px; border: none; border-radius: 0px; }
QTreeWidget::item:hover { background: @HOVER_ROW@; }
QTreeWidget::item:selected, QListWidget::item:selected,
QTreeWidget::item:selected:active, QTreeWidget::item:selected:!active,
QListWidget::item:selected:active, QListWidget::item:selected:!active { background: @SEL@; color: @TEXT@; }
QTreeView::branch { background: transparent; }
QTreeView::branch:has-children:closed { image: @RIGHT@; }
QTreeView::branch:has-children:open { image: @DOWN@; }
QHeaderView { background: transparent; }
QHeaderView::section {
    background: transparent; color: @MUTED@; border: none; padding: 4px 6px; font-weight: 600;
}

QCheckBox { spacing: 6px; }
QCheckBox::indicator, QTreeView::indicator, QListView::indicator { width: 16px; height: 16px; }
QCheckBox::indicator:unchecked, QTreeView::indicator:unchecked, QListView::indicator:unchecked { image: @C_OFF@; }
QCheckBox::indicator:checked, QTreeView::indicator:checked, QListView::indicator:checked { image: @C_ON@; }
QCheckBox::indicator:unchecked:disabled, QTreeView::indicator:unchecked:disabled { image: @C_OFF_D@; }
QCheckBox::indicator:checked:disabled, QTreeView::indicator:checked:disabled { image: @C_ON_D@; }

QFrame#miscFrame { background: @SURFACE@; border: none; border-radius: 6px; }
QFrame#miscFrame QLabel, QFrame#miscFrame QCheckBox { border: none; background: transparent; }
QGroupBox {
    border: none; background: transparent; margin-top: 16px; padding-top: 6px; font-weight: 600;
}
QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left; left: 0px; padding: 0 2px; }
QGroupBox:disabled, QGroupBox::title:disabled { color: @DIS_TEXT@; }
QSplitter::handle { background: transparent; }
QSplitter::handle:horizontal { width: 8px; }
QSplitter::handle:vertical { height: 8px; }
QSplitter::handle:hover { background: @DIVIDER@; }
QScrollArea { background: transparent; border: none; }
QScrollArea > QWidget > QWidget { background: transparent; }

QScrollBar:vertical { background: transparent; width: 10px; margin: 2px; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 2px; }
QScrollBar::handle:vertical { background: #cdd3dc; border-radius: 3px; min-height: 28px; }
QScrollBar::handle:horizontal { background: #cdd3dc; border-radius: 3px; min-width: 28px; }
QScrollBar::handle:hover { background: #b8c0cc; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0px; height: 0px; background: none; border: none; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }

QSlider::groove:horizontal { height: 4px; background: @BTN_P@; border-radius: 2px; }
QSlider::sub-page:horizontal { background: @ACCENT@; border-radius: 2px; }
QSlider::handle:horizontal { background: @ACCENT@; width: 14px; height: 14px; margin: -5px 0; border-radius: 7px; }
QSlider::handle:horizontal:hover { background: @ACCENT_H@; }

QMenu { background: @SURFACE@; border: 1px solid @DIVIDER@; padding: 4px; }
QMenu::item { padding: 5px 22px 5px 12px; border-radius: 3px; }
QMenu::item:selected { background: @SEL@; color: @TEXT@; }
QMenu::item:disabled { color: @DIS_TEXT@; background: transparent; }
QMenu::separator { height: 1px; background: @DIVIDER@; margin: 4px 6px; }
QToolTip { background: @TEXT@; color: #ffffff; border: none; padding: 4px 8px; }
QMessageBox QPushButton, QDialogButtonBox QPushButton { min-width: 64px; }
)QSS";

QString buildStylesheet() {
    QString qss = QString::fromUtf8(kQss);
    const QHash<QString, QString> v = {
        {"FS", QString::number(FONT_SIZE)}, {"R", QString::number(RADIUS)}, {"BR", QString::number(BUTTON_RADIUS)},
        {"BG", BG}, {"SURFACE", SURFACE}, {"FIELD", FIELD}, {"BTN", BTN}, {"BTN_H", BTN_HOVER}, {"BTN_P", BTN_PRESSED},
        {"TEXT", TEXT}, {"MUTED", MUTED}, {"DIS_TEXT", DISABLED_TEXT}, {"DIS_BG", DISABLED_BG}, {"DIVIDER", DIVIDER}, {"FBORDER", FIELD_BORDER}, {"FBORDER_H", FIELD_BORDER_HOVER},
        {"ACCENT", ACCENT}, {"ACCENT_H", ACCENT_HOVER}, {"ACCENT_P", ACCENT_PRESSED}, {"SEL", SELECTION},
        {"HOVER_ROW", HOVER_ROW},
        {"UP", url("up.png")}, {"UP_D", url("up_disabled.png")}, {"DOWN", url("down.png")},
        {"DOWN_D", url("down_disabled.png")}, {"RIGHT", url("right.png")},
        {"C_OFF", url("check_off.png")}, {"C_OFF_D", url("check_off_disabled.png")},
        {"C_ON", url("check_on.png")}, {"C_ON_D", url("check_on_disabled.png")},
    };
    // 긴 키부터 치환해야 @BTN@ 과 @BTN_H@ 가 섞이지 않는다 (@...@ 로 감싸므로 순서 무관하지만 안전하게)
    for (auto it = v.constBegin(); it != v.constEnd(); ++it) qss.replace(QLatin1Char('@') + it.key() + QLatin1Char('@'), it.value());
    return qss;
}

QPalette buildPalette() {
    QPalette pal;
    pal.setColor(QPalette::Window, QColor(BG));
    pal.setColor(QPalette::WindowText, QColor(TEXT));
    pal.setColor(QPalette::Base, QColor(SURFACE));
    pal.setColor(QPalette::AlternateBase, QColor(SURFACE));
    pal.setColor(QPalette::Text, QColor(TEXT));
    pal.setColor(QPalette::Button, QColor(BTN));
    pal.setColor(QPalette::ButtonText, QColor(TEXT));
    pal.setColor(QPalette::ToolTipBase, QColor(TEXT));
    pal.setColor(QPalette::ToolTipText, QColor(QStringLiteral("#ffffff")));
    pal.setColor(QPalette::Highlight, QColor(ACCENT));
    pal.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#ffffff")));
    pal.setColor(QPalette::PlaceholderText, QColor(DISABLED_TEXT));
    for (QPalette::ColorRole role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        pal.setColor(QPalette::Disabled, role, QColor(DISABLED_TEXT));
    return pal;
}

}  // namespace

QIcon folderIcon() { return QIcon(QPixmap::fromImage(folderImage())); }
QIcon playIcon() { return QIcon(QPixmap::fromImage(playImage())); }

void apply(QApplication& app) {
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    app.setPalette(buildPalette());
    app.setStyleSheet(buildStylesheet());
}

}  // namespace Theme
