#pragma once
#include <QApplication>
#include <QIcon>
#include <QString>

// 앱 전체에 적용되는 플랫 테마 (그라데이션/베벨/그림자 없음).
// 화살표/체크/폴더 아이콘은 실행 시 직접 그려서 임시 폴더에 저장하므로 별도 리소스가 필요 없습니다.
namespace Theme {

inline const QString BG = QStringLiteral("#f5f6f8");
inline const QString SURFACE = QStringLiteral("#ffffff");
inline const QString FIELD = QStringLiteral("#eceff3");
inline const QString BTN = QStringLiteral("#e3e7ed");
inline const QString BTN_HOVER = QStringLiteral("#d8dde5");
inline const QString BTN_PRESSED = QStringLiteral("#cdd3dc");
inline const QString TEXT = QStringLiteral("#1f2937");
inline const QString MUTED = QStringLiteral("#6b7280");
inline const QString DISABLED_TEXT = QStringLiteral("#a0a8b5");
inline const QString DISABLED_BG = QStringLiteral("#eef0f3");
inline const QString DIVIDER = QStringLiteral("#e5e8ed");
inline const QString FIELD_BORDER = QStringLiteral("#d5dae2");        // 입력 가능한 텍스트 박스 테두리
inline const QString FIELD_BORDER_HOVER = QStringLiteral("#b8c0cc");
inline const QString ACCENT = QStringLiteral("#4f6bed");
inline const QString ACCENT_HOVER = QStringLiteral("#5e79f2");
inline const QString ACCENT_PRESSED = QStringLiteral("#3f56c7");
inline const QString SELECTION = QStringLiteral("#e6ebff");
inline const QString HOVER_ROW = QStringLiteral("#f0f3f8");
constexpr int RADIUS = 4;          // 입력창/리스트
constexpr int BUTTON_RADIUS = 0;   // 버튼은 사각형
constexpr int FONT_SIZE = 12;

QIcon folderIcon();
QIcon playIcon();
void apply(QApplication& app);

}  // namespace Theme
