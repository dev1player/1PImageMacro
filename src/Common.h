#pragma once
#include <QString>

// 소스 파일은 UTF-8 이며 MSVC 에서는 /utf-8 옵션으로 컴파일됩니다 (CMakeLists.txt 참고).
#define KR(s) QStringLiteral(s)

constexpr int kRowColWidth = 46;
