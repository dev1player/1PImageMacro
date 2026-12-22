#include "ActionListWidget.h"

#include "Common.h"

#include <QAction>
#include <QMenu>

const QList<QPair<QString, QString>>& actionKinds() {
    static const QList<QPair<QString, QString>> kinds = {
        {QStringLiteral("click_center"), KR("이미지 중앙 클릭")}, {QStringLiteral("click_xy"), KR("좌표 클릭")},
        {QStringLiteral("hold"), KR("홀드")},                      {QStringLiteral("swipe"), KR("스와이프 / 드래그")},
        {QStringLiteral("wait"), KR("대기")},                      {QStringLiteral("keyevent"), KR("앱플레이어 키입력")},
        {QStringLiteral("text"), KR("텍스트 입력")},
        {QStringLiteral("enable_target"), KR("활성화")},           {QStringLiteral("disable_target"), KR("비활성화")},
        {QStringLiteral("stop_macro"), KR("매크로 종료")},
    };
    return kinds;
}

QString actionLabel(const QString& type) {
    if (type == QLatin1String("key_input")) return KR("앱플레이어 키입력");
    for (const auto& k : actionKinds())
        if (k.first == type) return k.second;
    return type;
}

ActionListWidget::ActionListWidget(QWidget* parent) : QListWidget(parent) {
    summaryFunc_ = [](const MacroAction&) { return QString(); };
    setSelectionMode(QAbstractItemView::SingleSelection);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setDragEnabled(true);
    setAcceptDrops(true);
    viewport()->setAcceptDrops(true);
    setDropIndicatorShown(true);
    setDragDropMode(QAbstractItemView::InternalMove);
    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this, &QWidget::customContextMenuRequested, this, &ActionListWidget::openContextMenu);
    connect(this, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem*) { emit editRequested(); });
    setWordWrap(true);
    setTextElideMode(Qt::ElideNone);
    setResizeMode(QListView::Adjust);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
}

void ActionListWidget::dropEvent(QDropEvent* event) {
    QListWidget::dropEvent(event);
    renumber();
    emit orderChanged();
}

void ActionListWidget::keyPressEvent(QKeyEvent* event) {
    if (event->matches(QKeySequence::Copy) && currentItem()) {
        emit copyRequested();
        return;
    }
    if (event->matches(QKeySequence::Paste)) {
        emit pasteRequested();
        return;
    }
    if (event->key() == Qt::Key_Delete && currentItem()) {
        emit deleteRequested();
        return;
    }
    QListWidget::keyPressEvent(event);
}

void ActionListWidget::openContextMenu(const QPoint& pos) {
    QListWidgetItem* item = itemAt(pos);
    if (!item) return;
    setCurrentItem(item);
    QMenu menu(this);
    QAction* edit = menu.addAction(KR("수정"));
    QAction* copyAct = menu.addAction(KR("복사\tCtrl+C"));
    QAction* pasteAct = menu.addAction(KR("붙여넣기\tCtrl+V"));
    menu.addSeparator();
    QAction* del = menu.addAction(KR("삭제\tDelete"));
    QAction* chosen = menu.exec(mapToGlobal(pos));
    if (chosen == edit) emit editRequested();
    else if (chosen == copyAct) emit copyRequested();
    else if (chosen == pasteAct) emit pasteRequested();
    else if (chosen == del) emit deleteRequested();
}

QString ActionListWidget::itemText(int row, const MacroAction& action) const {
    return QStringLiteral("%1.  %2    %3").arg(row + 1).arg(actionLabel(action.type), summaryFunc_(action));
}

void ActionListWidget::renumber() {
    for (int row = 0; row < count(); ++row) {
        QListWidgetItem* it = item(row);
        const QVariant data = it->data(ROLE_DATA);
        if (!data.isValid()) continue;
        it->setText(itemText(row, data.value<MacroAction>()));
    }
}

void ActionListWidget::setActions(const QList<MacroAction>& actions, std::function<QString(const MacroAction&)> summary) {
    summaryFunc_ = std::move(summary);
    const bool old = blockSignals(true);
    clear();
    for (int row = 0; row < actions.size(); ++row) {
        auto* it = new QListWidgetItem(itemText(row, actions[row]));
        it->setData(ROLE_DATA, QVariant::fromValue(actions[row]));
        it->setToolTip(KR("드래그해서 실행 순서를 변경할 수 있습니다."));
        addItem(it);
    }
    blockSignals(old);
}

QList<MacroAction> ActionListWidget::actions() const {
    QList<MacroAction> result;
    for (int row = 0; row < count(); ++row) {
        const QVariant data = item(row)->data(ROLE_DATA);
        if (data.isValid()) result.append(data.value<MacroAction>());
    }
    return result;
}
