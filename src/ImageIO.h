#pragma once
#include <QImage>
#include <QString>
#include <opencv2/core.hpp>

// 유니코드(한글) 경로에서도 동작하는 이미지 입출력 / OpenCV <-> Qt 변환
cv::Mat imreadUnicode(const QString& path, int flags = 1 /* cv::IMREAD_COLOR */);
bool imwriteUnicode(const QString& path, const cv::Mat& image);
QImage matToQImage(const cv::Mat& bgr);
