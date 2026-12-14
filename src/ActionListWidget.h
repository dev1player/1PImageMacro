#pragma once
#include <QKeyEvent>
#include <QList>
#include <QListWidget>
#include <QPair>
#include <functional>

#include "Models.h"

constexpr int ROLE_DATA = Qt::UserRole + 1;

// 액션 종류(표시 순서 유지)와 키 입력 목록
const QList<QPair<QString, QString>>& actionKinds();      // (type, 표시 이름)
QString actionLabel(const QString& type);
const QList<QPair<QString, int>>& keyEventList();          // (이름, keycode)
QString keyNameForCode(int code);

class ActionListWidget : public QListWidget {
    Q_OBJECT
public:
    explicit ActionListWidget(QWidget* parent = nullptr);

    void setActions(const QList<MacroAction>& actions, std::function<QString(const MacroAction&)> summary);
    QList<MacroAction> actions() const;
    void renumber();

signals:
    void orderChanged();
    void editRequested();
    void copyRequested();
    void pasteRequested();
    void deleteRequested();

protected:
    void dropEvent(QDropEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void openContextMenu(const QPoint& pos);
    QString itemText(int row, const MacroAction& action) const;

    std::function<QString(const MacroAction&)> summaryFunc_;
};
