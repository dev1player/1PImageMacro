#pragma once
#include "Models.h"
#include <QImage>
#include <QObject>
#include <memory>

class AdbBackend;

class MacroRecorder final : public QObject {
    Q_OBJECT
public:
    explicit MacroRecorder(AdbBackend& backend, QSize resolution);
    ~MacroRecorder() override;
    bool start();
    void stop();

signals:
    void recorded(MacroAction action, int precedingWait, QImage image, QRect roi, QSize resolution);
    void status(QString message);
    void failed(QString message);

private:
    struct State;
    std::unique_ptr<State> state;
};
