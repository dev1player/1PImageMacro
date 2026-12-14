#include "ImageIO.h"

#include <QFile>
#include <QFileInfo>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <vector>

cv::Mat imreadUnicode(const QString& path, int flags) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return cv::Mat();
    const QByteArray data = f.readAll();
    if (data.isEmpty()) return cv::Mat();
    std::vector<uchar> buf(data.begin(), data.end());
    return cv::imdecode(buf, flags);
}

bool imwriteUnicode(const QString& path, const cv::Mat& image) {
    QString suffix = QFileInfo(path).suffix();
    if (suffix.isEmpty()) suffix = QStringLiteral("png");
    std::vector<uchar> buf;
    try {
        if (!cv::imencode(QStringLiteral(".%1").arg(suffix).toStdString(), image, buf)) return false;
    } catch (const cv::Exception&) {
        return false;
    }
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    const qint64 n = f.write(reinterpret_cast<const char*>(buf.data()), static_cast<qint64>(buf.size()));
    return n == static_cast<qint64>(buf.size());
}

QImage matToQImage(const cv::Mat& bgr) {
    if (bgr.empty()) return QImage();
    cv::Mat src = bgr;
    if (src.type() != CV_8UC3) {
        cv::Mat tmp;
        if (src.channels() == 4) cv::cvtColor(src, tmp, cv::COLOR_BGRA2BGR);
        else if (src.channels() == 1) cv::cvtColor(src, tmp, cv::COLOR_GRAY2BGR);
        else src.convertTo(tmp, CV_8UC3);
        src = tmp;
    }
    QImage img(src.cols, src.rows, QImage::Format_RGB888);
    for (int y = 0; y < src.rows; ++y) {
        const uchar* s = src.ptr<uchar>(y);
        uchar* d = img.scanLine(y);
        for (int x = 0; x < src.cols; ++x) {  // BGR -> RGB
            d[3 * x + 0] = s[3 * x + 2];
            d[3 * x + 1] = s[3 * x + 1];
            d[3 * x + 2] = s[3 * x + 0];
        }
    }
    return img;
}
