#pragma once
#include <QTimer>
#include <QWidget>

class AdbBackend;
QRect playerViewport(quintptr window, QSize resolution);

class RecognitionOverlay final : public QWidget {
public:
    explicit RecognitionOverlay(AdbBackend* backend);
    void display(QSize resolution, QRect search, QRect hit);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    void followWindow();
    AdbBackend* backend_;
    QTimer timer_;
    QSize resolution_;
    QRect search_, hit_;
};
