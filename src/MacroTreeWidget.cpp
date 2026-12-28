#include "MacroTreeWidget.h"

#include "ActionListWidget.h"   // ROLE_DATA
#include "Common.h"
#include "Dialogs.h"
#include "Theme.h"

#include <QAction>
#include <QDateTime>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QHash>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QPixmap>
#include <QSet>

namespace {
QHash<QString, QIcon>& iconCache() {
    static QHash<QString, QIcon> cache;
    return cache;
}
}  // namespace

MacroItem MacroTreeWidget::itemMacro(const QTreeWidgetItem* item) {
    const QVariant v = item->data(NAME_COL, ROLE_DATA);
    return v.isValid() ? v.value<MacroItem>() : MacroItem();
}

void MacroTreeWidget::setItemMacro(QTreeWidgetItem* item, const MacroItem& macro) {
    item->setData(NAME_COL, ROLE_DATA, QVariant::fromValue(macro));
}

MacroTreeWidget::MacroTreeWidget(QWidget* parent) : QTreeWidget(parent) {
    setColumnCount(2);
    setHeaderHidden(true);
    header()->setSectionResizeMode(ROW_COL, QHeaderView::Fixed);
    header()->setSectionResizeMode(NAME_COL, QHeaderView::Stretch);
    header()->setMinimumSectionSize(kRowColWidth);
    setColumnWidth(ROW_COL, kRowColWidth);
    setTreePosition(NAME_COL);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setDragEnabled(true);
    viewport()->setAcceptDrops(true);
    setAcceptDrops(true);
    setDropIndicatorShown(true);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDefaultDropAction(Qt::MoveAction);
    setEditTriggers(QAbstractItemView::EditKeyPressed);
    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this, &QWidget::customContextMenuRequested, this, &MacroTreeWidget::openContextMenu);
    connect(this, &QTreeWidget::itemChanged, this, &MacroTreeWidget::onItemChanged);
    connect(this, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem*, QTreeWidgetItem*) { emit currentMacroChanged(); });
    connect(this, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* it, int) { onDoubleClicked(it); });
    setIndentation(12);
    setWordWrap(true);
    setTextElideMode(Qt::ElideNone);
    setUniformRowHeights(false);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
}

bool MacroTreeWidget::isFolder(const QTreeWidgetItem* item) {
    return item && item->data(NAME_COL, FOLDER_ROLE).toString() == QLatin1String("folder");
}

int MacroTreeWidget::count() const {
    int total = 0;
    for (int i = 0; i < topLevelItemCount(); ++i) total += 1 + topLevelItem(i)->childCount();
    return total;
}

QList<QTreeWidgetItem*> MacroTreeWidget::macroItems() const {
    QList<QTreeWidgetItem*> out;
    for (int i = 0; i < topLevelItemCount(); ++i) {
        QTreeWidgetItem* top = topLevelItem(i);
        if (isFolder(top)) {
            for (int j = 0; j < top->childCount(); ++j)
                if (!isFolder(top->child(j))) out << top->child(j);
        } else {
            out << top;
        }
    }
    return out;
}

QStringList MacroTreeWidget::macroNames() const {
    QStringList out;
    for (QTreeWidgetItem* it : macroItems()) out << it->text(NAME_COL).trimmed();
    return out;
}

QStringList MacroTreeWidget::folderNames() const {
    QStringList out;
    for (int i = 0; i < topLevelItemCount(); ++i)
        if (isFolder(topLevelItem(i))) out << topLevelItem(i)->text(NAME_COL).trimmed();
    return out;
}

int MacroTreeWidget::sequenceIndexForStep(int stepNumber) const {
    stepNumber = qMax(1, stepNumber);
    int number = 1, seqIdx = 0;
    for (int i = 0; i < topLevelItemCount(); ++i) {
        QTreeWidgetItem* top = topLevelItem(i);
        if (isFolder(top)) {
            if (number == stepNumber) return seqIdx;
            ++number;
            for (int j = 0; j < top->childCount(); ++j) {
                if (number == stepNumber) return seqIdx;
                ++number;
                ++seqIdx;
            }
        } else {
            if (number == stepNumber) return seqIdx;
            ++number;
            ++seqIdx;
        }
    }
    return seqIdx;
}

void MacroTreeWidget::renumberRows() {
    const bool old = blockSignals(true);
    header()->setSectionResizeMode(ROW_COL, QHeaderView::Fixed);
    setColumnWidth(ROW_COL, kRowColWidth);
    setTreePosition(NAME_COL);
    int number = 1;
    auto stamp = [&](QTreeWidgetItem* it) {
        it->setText(ROW_COL, QString::number(number));
        it->setTextAlignment(ROW_COL, Qt::AlignCenter);
        it->setForeground(ROW_COL, QColor(Theme::MUTED));
        it->setSizeHint(ROW_COL, QSize(kRowColWidth, 46));
        ++number;
    };
    for (int i = 0; i < topLevelItemCount(); ++i) {
        QTreeWidgetItem* top = topLevelItem(i);
        stamp(top);
        if (isFolder(top))
            for (int j = 0; j < top->childCount(); ++j) stamp(top->child(j));
    }
    blockSignals(old);
}

// ---------------------------------------------------------------- 이름 관리
bool MacroTreeWidget::isNameAvailable(const QString& nameIn, QTreeWidgetItem* exclude) const {
    const QString name = nameIn.trimmed();
    if (name.isEmpty()) return false;
    if (nameAvailableCallback) return nameAvailableCallback(const_cast<MacroTreeWidget*>(this), exclude, name);
    for (QTreeWidgetItem* it : macroItems()) {
        if (it == exclude) continue;
        if (it->text(NAME_COL).trimmed().compare(name, Qt::CaseInsensitive) == 0) return false;
    }
    return true;
}

QString MacroTreeWidget::uniqueMacroName(const QString& baseIn, QTreeWidgetItem* exclude) const {
    QString base = baseIn.trimmed();
    if (base.isEmpty()) base = KR("빈 작업");
    if (isNameAvailable(base, exclude)) return base;
    int idx = 2;
    while (!isNameAvailable(QStringLiteral("%1_%2").arg(base).arg(idx), exclude)) ++idx;
    return QStringLiteral("%1_%2").arg(base).arg(idx);
}

QString MacroTreeWidget::uniqueFolderName(const QString& base) const {
    return uniqueMacroName(base.isEmpty() ? KR("새 폴더") : base);
}

QTreeWidgetItem* MacroTreeWidget::findFolder(const QString& name) const {
    for (int i = 0; i < topLevelItemCount(); ++i) {
        QTreeWidgetItem* it = topLevelItem(i);
        if (isFolder(it) && it->text(NAME_COL) == name) return it;
    }
    return nullptr;
}

QString MacroTreeWidget::currentFolderName() const {
    QTreeWidgetItem* item = currentItem();
    if (!item) return QString();
    if (isFolder(item)) return item->text(NAME_COL);
    QTreeWidgetItem* parent = item->parent();
    if (parent && isFolder(parent)) return parent->text(NAME_COL);
    return QString();
}

// ---------------------------------------------------------------- 항목 생성
QTreeWidgetItem* MacroTreeWidget::makeFolderItem(const QString& name, bool enabled) {
    auto* item = new QTreeWidgetItem(QStringList{QString(), name});
    item->setData(NAME_COL, FOLDER_ROLE, QStringLiteral("folder"));
    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable | Qt::ItemIsDropEnabled | Qt::ItemIsUserCheckable);
    item->setCheckState(NAME_COL, enabled ? Qt::Checked : Qt::Unchecked);
    item->setIcon(NAME_COL, Theme::folderIcon());
    return item;
}

QTreeWidgetItem* MacroTreeWidget::addFolder(const QString& nameIn, bool edit) {
    const QString name = uniqueFolderName(nameIn.isEmpty() ? KR("새 폴더") : nameIn);
    QTreeWidgetItem* item = makeFolderItem(name, true);
    addTopLevelItem(item);
    item->setExpanded(true);
    setCurrentItem(item);
    renumberRows();
    if (edit) editItem(item, NAME_COL);
    emit macrosChanged();
    return item;
}

void MacroTreeWidget::applyItemCheckboxPolicy(QTreeWidgetItem* item, bool enabled) {
    if (listKind == QLatin1String("sequence")) {
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable | Qt::ItemIsDragEnabled);
        item->setData(NAME_COL, Qt::CheckStateRole, QVariant());
    } else {
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable | Qt::ItemIsUserCheckable | Qt::ItemIsDragEnabled);
        item->setCheckState(NAME_COL, enabled ? Qt::Checked : Qt::Unchecked);
    }
}

void MacroTreeWidget::updateItemIcon(QTreeWidgetItem* item, const MacroItem& macro) {
    if (!item) return;
    if (macro.itemType == QLatin1String("image") && !macro.imagePath.isEmpty()) {
        const QFileInfo fi(macro.imagePath);
        if (fi.isFile()) {
            const QString key = QStringLiteral("%1|%2").arg(fi.absoluteFilePath()).arg(fi.lastModified().toMSecsSinceEpoch());
            if (item->data(NAME_COL, ICON_KEY_ROLE).toString() == key) return;
            auto& cache = iconCache();
            auto it = cache.constFind(key);
            if (it == cache.constEnd()) {
                const QPixmap pix = QPixmap(macro.imagePath).scaled(52, 36, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                it = cache.insert(key, QIcon(pix));
            }
            item->setIcon(NAME_COL, it.value());
            item->setData(NAME_COL, ICON_KEY_ROLE, key);
            return;
        }
    }
    static const QString kPlayKey = QStringLiteral("__play__");
    if (item->data(NAME_COL, ICON_KEY_ROLE).toString() == kPlayKey) return;
    item->setIcon(NAME_COL, Theme::playIcon());
    item->setData(NAME_COL, ICON_KEY_ROLE, kPlayKey);
}

QTreeWidgetItem* MacroTreeWidget::makeMacroItem(MacroItem macro) {
    sanitizeForList(macro);
    auto* item = new QTreeWidgetItem(QStringList{QString(), macro.name});
    applyItemCheckboxPolicy(item, macro.enabled);
    setItemMacro(item, macro);
    updateItemIcon(item, macro);
    item->setSizeHint(NAME_COL, QSize(120, 46));
    return item;
}

QTreeWidgetItem* MacroTreeWidget::addMacro(MacroItem macro, const QString* folder) {
    macro.name = uniqueMacroName(macro.name);
    const QString folderName = (folder ? *folder : macro.folder).trimmed();
    macro.folder = folderName;
    QTreeWidgetItem* item = makeMacroItem(macro);
    if (!folderName.isEmpty()) {
        QTreeWidgetItem* folderItem = findFolder(folderName);
        if (!folderItem) folderItem = addFolder(folderName, false);
        folderItem->addChild(item);
        folderItem->setExpanded(true);
    } else {
        addTopLevelItem(item);
    }
    setCurrentItem(item);
    renumberRows();
    return item;
}

bool MacroTreeWidget::readItemEnabled(const QTreeWidgetItem* item) const {
    if (listKind == QLatin1String("sequence")) return true;
    return item->checkState(NAME_COL) == Qt::Checked;
}

// 리스트 성격(단일 활성 / 전체 순환)에 맞게 성공·실패 후 처리 및 활성 상태를 정리한다.
void MacroTreeWidget::sanitizeForList(MacroItem& m) const {
    if (listKind == QLatin1String("always")) {
        if (m.afterRun != QLatin1String("none") && m.afterRun != QLatin1String("enable_target_image") &&
            m.afterRun != QLatin1String("disable_target_image")) {
            m.afterRun = QStringLiteral("none");
            m.targetItem.clear();
        }
        m.failureAfterRun = QStringLiteral("none");
        m.failureTargetItem.clear();
    } else if (listKind == QLatin1String("sequence")) {
        m.enabled = true;
        if (m.afterRun != QLatin1String("next_step") && m.afterRun != QLatin1String("target_image")) {
            m.afterRun = QStringLiteral("next_step");
            m.targetItem.clear();
        }
        if (m.failureAfterRun != QLatin1String("next_step") && m.failureAfterRun != QLatin1String("target_image")) {
            m.failureAfterRun = QStringLiteral("next_step");
            m.failureTargetItem.clear();
        }
    }
}

void MacroTreeWidget::syncFolderMetadata() {
    for (int i = 0; i < topLevelItemCount(); ++i) {
        QTreeWidgetItem* top = topLevelItem(i);
        if (isFolder(top)) {
            const QString folderName = top->text(NAME_COL);
            const bool folderEn = top->checkState(NAME_COL) == Qt::Checked;
            for (int j = 0; j < top->childCount(); ++j) {
                QTreeWidgetItem* child = top->child(j);
                if (!child->data(NAME_COL, ROLE_DATA).isValid()) continue;
                MacroItem m = itemMacro(child);
                m.folder = folderName;
                m.folderEnabled = folderEn;
                sanitizeForList(m);
                setItemMacro(child, m);
            }
        } else if (top->data(NAME_COL, ROLE_DATA).isValid()) {
            MacroItem m = itemMacro(top);
            m.folder.clear();
            m.folderEnabled = true;
            sanitizeForList(m);
            setItemMacro(top, m);
        }
    }
}

QList<MacroItem> MacroTreeWidget::macros() const {
    QList<MacroItem> result;
    for (int i = 0; i < topLevelItemCount(); ++i) {
        QTreeWidgetItem* top = topLevelItem(i);
        if (isFolder(top)) {
            const QString folderName = top->text(NAME_COL);
            for (int j = 0; j < top->childCount(); ++j) {
                QTreeWidgetItem* child = top->child(j);
                if (!child->data(NAME_COL, ROLE_DATA).isValid()) continue;
                MacroItem m = itemMacro(child);
                m.name = child->text(NAME_COL);
                m.enabled = readItemEnabled(child);
                m.folder = folderName;
                m.folderEnabled = top->checkState(NAME_COL) == Qt::Checked;
                sanitizeForList(m);
                result.append(m);
            }
        } else {
            if (!top->data(NAME_COL, ROLE_DATA).isValid()) continue;
            MacroItem m = itemMacro(top);
            m.name = top->text(NAME_COL);
            m.enabled = readItemEnabled(top);
            m.folder.clear();
            m.folderEnabled = true;
            sanitizeForList(m);
            result.append(m);
        }
    }
    return result;
}

QJsonArray MacroTreeWidget::layoutData() const {
    QJsonArray layout;
    for (int i = 0; i < topLevelItemCount(); ++i) {
        QTreeWidgetItem* top = topLevelItem(i);
        if (isFolder(top)) {
            QJsonArray ids;
            for (int j = 0; j < top->childCount(); ++j) {
                if (!top->child(j)->data(NAME_COL, ROLE_DATA).isValid()) continue;
                const QString id = itemMacro(top->child(j)).id;
                if (!id.isEmpty()) ids.append(id);
            }
            QJsonObject o;
            o.insert(QStringLiteral("type"), QStringLiteral("folder"));
            o.insert(QStringLiteral("name"), top->text(NAME_COL));
            o.insert(QStringLiteral("enabled"), top->checkState(NAME_COL) == Qt::Checked);
            o.insert(QStringLiteral("items"), ids);
            layout.append(o);
        } else if (top->data(NAME_COL, ROLE_DATA).isValid()) {
            QJsonObject o;
            o.insert(QStringLiteral("type"), QStringLiteral("item"));
            o.insert(QStringLiteral("id"), itemMacro(top).id);
            layout.append(o);
        }
    }
    return layout;
}

void MacroTreeWidget::loadMacros(QList<MacroItem> macrosIn, const QJsonArray& layout) {
    const bool old = blockSignals(true);
    clear();
    for (MacroItem& m : macrosIn) sanitizeForList(m);

    QHash<QString, int> byId;
    for (int i = 0; i < macrosIn.size(); ++i) byId.insert(macrosIn[i].id, i);
    QSet<QString> used;

    auto makeItem = [&](const MacroItem& m) {
        QTreeWidgetItem* it = makeMacroItem(m);
        it->setText(NAME_COL, m.name);
        return it;
    };

    for (const QJsonValue& v : layout) {
        const QJsonObject entry = v.toObject();
        const QString kind = entry.value(QStringLiteral("type")).toString();
        if (kind == QLatin1String("folder")) {
            QString folderName = entry.value(QStringLiteral("name")).toString();
            if (folderName.isEmpty()) folderName = KR("폴더");
            QTreeWidgetItem* folder = makeFolderItem(folderName, entry.value(QStringLiteral("enabled")).toBool(true));
            addTopLevelItem(folder);
            for (const QJsonValue& idv : entry.value(QStringLiteral("items")).toArray()) {
                const QString id = idv.toString();
                if (!byId.contains(id)) continue;
                used.insert(id);
                folder->addChild(makeItem(macrosIn[byId.value(id)]));
            }
            folder->setExpanded(true);
        } else if (kind == QLatin1String("item")) {
            const QString id = entry.value(QStringLiteral("id")).toString();
            if (!byId.contains(id)) continue;
            used.insert(id);
            addTopLevelItem(makeItem(macrosIn[byId.value(id)]));
        }
    }
    for (const MacroItem& m : macrosIn) {
        if (used.contains(m.id)) continue;
        QTreeWidgetItem* item = makeItem(m);
        if (!m.folder.isEmpty()) {
            QTreeWidgetItem* folder = findFolder(m.folder);
            if (!folder) {
                folder = makeFolderItem(m.folder, m.folderEnabled);
                addTopLevelItem(folder);
                folder->setExpanded(true);
            }
            folder->addChild(item);
        } else {
            addTopLevelItem(item);
        }
    }
    renumberRows();
    clearSelection();
    setCurrentItem(nullptr);
    blockSignals(old);
}

bool MacroTreeWidget::selectMacroById(const QString& id) {
    if (id.isEmpty()) return false;
    QTreeWidgetItem* cur = currentItem();
    if (cur && !isFolder(cur) && cur->data(NAME_COL, ROLE_DATA).isValid() && itemMacro(cur).id == id) {
        return true;
    }
    for (QTreeWidgetItem* item : macroItems()) {
        if (itemMacro(item).id == id) {
            if (QTreeWidgetItem* parent = item->parent()) parent->setExpanded(true);
            setCurrentItem(item);
            item->setSelected(true);
            scrollToItem(item, QAbstractItemView::PositionAtCenter);
            return true;
        }
    }
    return false;
}

bool MacroTreeWidget::setTargetEnabled(const QString& targetType, const QString& targetName, bool enabled) {
    const QString key = targetName.trimmed();
    if (key.isEmpty()) return false;
    const bool old = blockSignals(true);
    bool changed = false;
    if (targetType == QLatin1String("folder")) {
        for (int i = 0; i < topLevelItemCount(); ++i) {
            QTreeWidgetItem* item = topLevelItem(i);
            if (isFolder(item) && item->text(NAME_COL).trimmed().compare(key, Qt::CaseInsensitive) == 0) {
                item->setCheckState(NAME_COL, enabled ? Qt::Checked : Qt::Unchecked);
                changed = true;
                break;
            }
        }
    } else {
        for (QTreeWidgetItem* item : macroItems()) {
            if (item->text(NAME_COL).trimmed().compare(key, Qt::CaseInsensitive) == 0) {
                if (listKind == QLatin1String("always")) item->setCheckState(NAME_COL, enabled ? Qt::Checked : Qt::Unchecked);
                if (item->data(NAME_COL, ROLE_DATA).isValid()) {
                    MacroItem m = itemMacro(item);
                    m.enabled = listKind == QLatin1String("sequence") ? true : enabled;
                    setItemMacro(item, m);
                }
                changed = true;
                break;
            }
        }
    }
    blockSignals(old);
    if (changed) emit macrosChanged();
    return changed;
}

std::optional<MacroItem> MacroTreeWidget::currentMacro() const {
    return macroForItem(currentItem());
}

std::optional<MacroItem> MacroTreeWidget::macroForItem(QTreeWidgetItem* item) const {
    if (!item || isFolder(item) || !item->data(NAME_COL, ROLE_DATA).isValid()) return std::nullopt;
    MacroItem m = itemMacro(item);
    m.name = item->text(NAME_COL);
    m.enabled = readItemEnabled(item);
    QTreeWidgetItem* parent = item->parent();
    const bool inFolder = parent && isFolder(parent);
    m.folder = inFolder ? parent->text(NAME_COL) : QString();
    m.folderEnabled = inFolder ? parent->checkState(NAME_COL) == Qt::Checked : true;
    return m;
}

void MacroTreeWidget::updateCurrentMacro(MacroItem macro) {
    updateMacro(currentItem(), macro);
}

void MacroTreeWidget::updateMacro(QTreeWidgetItem* item, MacroItem macro) {
    if (!item || isFolder(item) || itemMacro(item).id != macro.id) return;
    sanitizeForList(macro);

    {
        const QSignalBlocker blocker(this);
        setItemMacro(item, macro);
        if (item->text(NAME_COL) != macro.name) item->setText(NAME_COL, macro.name);
        applyItemCheckboxPolicy(item, macro.enabled);
        updateItemIcon(item, macro);
    }
    renumberRows();
    emit macrosChanged();
}

void MacroTreeWidget::normalizeCompletionForList() {
    const bool old = blockSignals(true);
    for (QTreeWidgetItem* item : macroItems()) {
        if (!item->data(NAME_COL, ROLE_DATA).isValid()) continue;
        MacroItem m = itemMacro(item);
        sanitizeForList(m);
        applyItemCheckboxPolicy(item, m.enabled);
        setItemMacro(item, m);
    }
    blockSignals(old);
}

// ---------------------------------------------------------------- 드래그 / 키 / 편집
void MacroTreeWidget::dropEvent(QDropEvent* event) {
    MacroTreeWidget* source = qobject_cast<MacroTreeWidget*>(event->source());
    if (source && source != this) {
        // 다른 트리에서 옮길 때 QTreeWidget MIME 직렬화는 사용자 정의 QVariant(ROLE_DATA)를 소실하므로
        // 원본 항목의 MacroItem 데이터를 직접 복사해 새 항목을 생성합니다.
        QTreeWidgetItem* dragged = source->currentItem();
        if (!dragged) {
            event->ignore();
            return;
        }

        QTreeWidgetItem* targetItem = itemAt(event->position().toPoint());
        const DropIndicatorPosition dropPos = dropIndicatorPosition();
        QTreeWidgetItem* parentFolder = nullptr;
        int insertIndex = topLevelItemCount();

        if (targetItem) {
            if (isFolder(targetItem)) {
                if (dropPos == QAbstractItemView::OnItem) {
                    parentFolder = targetItem;
                    insertIndex = targetItem->childCount();
                } else if (dropPos == QAbstractItemView::AboveItem) {
                    insertIndex = indexOfTopLevelItem(targetItem);
                } else if (targetItem->isExpanded() && targetItem->childCount() > 0) {
                    parentFolder = targetItem;
                    insertIndex = 0;
                } else {
                    insertIndex = indexOfTopLevelItem(targetItem) + 1;
                }
            } else {
                QTreeWidgetItem* p = targetItem->parent();
                if (p && isFolder(p)) {
                    parentFolder = p;
                    const int idx = p->indexOfChild(targetItem);
                    insertIndex = (dropPos == QAbstractItemView::BelowItem) ? idx + 1 : idx;
                } else {
                    const int idx = indexOfTopLevelItem(targetItem);
                    insertIndex = (dropPos == QAbstractItemView::BelowItem) ? idx + 1 : idx;
                }
            }
        }

        QTreeWidgetItem* createdItem = nullptr;
        {
            const QSignalBlocker blocker(this);
            if (isFolder(dragged)) {
                if (parentFolder) {
                    insertIndex = indexOfTopLevelItem(parentFolder) + 1;
                    parentFolder = nullptr;
                }
                const QString folderName = dragged->text(NAME_COL).trimmed().isEmpty() ? KR("폴더") : dragged->text(NAME_COL).trimmed();
                const bool folderEnabled = dragged->checkState(NAME_COL) == Qt::Checked;
                QTreeWidgetItem* newFolder = makeFolderItem(folderName, folderEnabled);
                insertTopLevelItem(qBound(0, insertIndex, topLevelItemCount()), newFolder);
                for (int j = 0; j < dragged->childCount(); ++j) {
                    QTreeWidgetItem* ch = dragged->child(j);
                    if (!ch->data(NAME_COL, ROLE_DATA).isValid()) continue;
                    MacroItem cm = itemMacro(ch);
                    const QString chName = ch->text(NAME_COL).trimmed();
                    if (!chName.isEmpty()) cm.name = chName;
                    cm.folder = folderName;
                    cm.folderEnabled = folderEnabled;
                    sanitizeForList(cm);
                    newFolder->addChild(makeMacroItem(cm));
                }
                newFolder->setExpanded(true);
                createdItem = newFolder;
            } else {
                MacroItem m = itemMacro(dragged);
                const QString draggedName = dragged->text(NAME_COL).trimmed();
                if (!draggedName.isEmpty()) m.name = draggedName;
                if (m.name.isEmpty()) m.name = KR("빈 작업");
                m.folder = parentFolder ? parentFolder->text(NAME_COL) : QString();
                m.folderEnabled = parentFolder ? (parentFolder->checkState(NAME_COL) == Qt::Checked) : true;
                sanitizeForList(m);
                QTreeWidgetItem* newItem = makeMacroItem(m);
                if (parentFolder) {
                    parentFolder->insertChild(qBound(0, insertIndex, parentFolder->childCount()), newItem);
                    parentFolder->setExpanded(true);
                } else {
                    insertTopLevelItem(qBound(0, insertIndex, topLevelItemCount()), newItem);
                }
                createdItem = newItem;
            }
        }

        {
            const QSignalBlocker srcBlocker(source);
            if (QTreeWidgetItem* srcParent = dragged->parent()) {
                delete srcParent->takeChild(srcParent->indexOfChild(dragged));
            } else {
                const int srcIdx = source->indexOfTopLevelItem(dragged);
                if (srcIdx >= 0) delete source->takeTopLevelItem(srcIdx);
            }
        }

        event->setDropAction(Qt::MoveAction);
        event->accept();

        if (createdItem) {
            setCurrentItem(createdItem);
            createdItem->setSelected(true);
        }
        renumberRows();
        emit macrosChanged();
        emit currentMacroChanged();

        source->renumberRows();
        emit source->macrosChanged();
        emit source->currentMacroChanged();
        return;
    }

    QTreeWidget::dropEvent(event);
    syncFolderMetadata();
    expandAll();
    renumberRows();
    emit macrosChanged();
    emit currentMacroChanged();
}

void MacroTreeWidget::renameItem(QTreeWidgetItem* item) {
    if (!item) return;
    const QString currentName = item->text(NAME_COL).trimmed();
    const QString title = isFolder(item) ? KR("폴더 이름 변경") : KR("이름 변경");
    bool ok = false;
    const QString name = QInputDialog::getText(this, title, KR("새 이름"), QLineEdit::Normal, currentName, &ok);
    if (!ok) return;
    const QString requested = name.trimmed();
    if (requested.isEmpty()) return;
    item->setText(NAME_COL, uniqueMacroName(requested, item));
    setCurrentItem(item);
}

void MacroTreeWidget::keyPressEvent(QKeyEvent* event) {
    QTreeWidgetItem* item = currentItem();
    if (event->key() == Qt::Key_F2 && item) {
        renameItem(item);
        return;
    }
    if (event->key() == Qt::Key_Delete && item) {
        deleteItem(item);
        return;
    }
    QTreeWidget::keyPressEvent(event);
}

void MacroTreeWidget::onItemChanged(QTreeWidgetItem* item, int column) {
    if (column != NAME_COL) return;
    if (isFolder(item)) {
        QString requested = item->text(NAME_COL).trimmed();
        if (requested.isEmpty()) requested = KR("폴더");
        const QString finalName = uniqueMacroName(requested, item);
        if (item->text(NAME_COL) != finalName) {
            const bool old = blockSignals(true);
            item->setText(NAME_COL, finalName);
            blockSignals(old);
        }
        const bool folderEn = item->checkState(NAME_COL) == Qt::Checked;
        for (int j = 0; j < item->childCount(); ++j) {
            QTreeWidgetItem* child = item->child(j);
            if (!child->data(NAME_COL, ROLE_DATA).isValid()) continue;
            MacroItem m = itemMacro(child);
            m.folder = finalName;
            m.folderEnabled = folderEn;
            setItemMacro(child, m);
        }
        emit macrosChanged();
        emit currentMacroChanged();
        return;
    }
    if (!item->data(NAME_COL, ROLE_DATA).isValid()) return;
    MacroItem m = itemMacro(item);
    const QString oldName = m.name.trimmed();
    QString requested = item->text(NAME_COL).trimmed();
    if (requested.isEmpty()) requested = oldName.isEmpty() ? KR("빈 작업") : oldName;
    const QString newName = uniqueMacroName(requested, item);
    const bool enabledNow = readItemEnabled(item);
    QTreeWidgetItem* parent = item->parent();
    const QString folderNow = (parent && isFolder(parent)) ? parent->text(NAME_COL) : QString();
    if (item->text(NAME_COL) == newName && m.name == newName && m.enabled == enabledNow && m.folder == folderNow)
        return;   // 이름/체크/폴더가 그대로면(아이콘·툴팁 갱신 등) 무시
    if (item->text(NAME_COL) != newName) {
        const bool old = blockSignals(true);
        item->setText(NAME_COL, newName);
        blockSignals(old);
    }
    m.enabled = enabledNow;
    m.name = newName;
    m.folder = folderNow;
    setItemMacro(item, m);
    emit macrosChanged();
    emit currentMacroChanged();
}

void MacroTreeWidget::onDoubleClicked(QTreeWidgetItem* item) {
    if (isFolder(item)) {
        item->setExpanded(!item->isExpanded());
        return;
    }
    if (!item->data(NAME_COL, ROLE_DATA).isValid()) return;
    const MacroItem m = itemMacro(item);
    if (m.itemType == QLatin1String("image") && !m.imagePath.isEmpty() && QFileInfo::exists(m.imagePath)) {
        ImageViewer viewer(m.imagePath, this);
        viewer.exec();
    }
}

void MacroTreeWidget::deleteItem(QTreeWidgetItem* item) {
    if (QTreeWidgetItem* parent = item->parent()) {
        parent->removeChild(item);
        delete item;
    } else {
        const int index = indexOfTopLevelItem(item);
        if (index >= 0) delete takeTopLevelItem(index);
    }
    renumberRows();
    emit macrosChanged();
    emit currentMacroChanged();
}

void MacroTreeWidget::openContextMenu(const QPoint& pos) {
    QTreeWidgetItem* item = itemAt(pos);
    if (!item) return;
    setCurrentItem(item);
    QMenu menu(this);
    QAction* rename = menu.addAction(KR("이름 변경\tF2"));
    if (isFolder(item)) {
        menu.addSeparator();
        QAction* del = menu.addAction(KR("폴더 삭제\tDelete"));
        QAction* chosen = menu.exec(viewport()->mapToGlobal(pos));
        if (chosen == rename) renameItem(item);
        else if (chosen == del) deleteItem(item);
        return;
    }
    const MacroItem data = itemMacro(item);
    QAction* view = nullptr;
    if (data.itemType == QLatin1String("image")) view = menu.addAction(KR("이미지 보기"));
    menu.addSeparator();
    QAction* duplicate = menu.addAction(KR("복제"));
    QAction* del = menu.addAction(KR("삭제\tDelete"));
    QAction* action = menu.exec(viewport()->mapToGlobal(pos));
    if (!action) return;
    if (action == rename) {
        renameItem(item);
    } else if (view && action == view) {
        onDoubleClicked(item);
    } else if (action == duplicate) {
        MacroItem cloned = data;
        cloned.id = MacroItem::newId();
        cloned.name = uniqueMacroName(KR("%1 복사본").arg(data.name.isEmpty() ? KR("항목") : data.name));
        QTreeWidgetItem* parent = item->parent();
        cloned.folder = (parent && isFolder(parent)) ? parent->text(NAME_COL) : QString();
        QTreeWidgetItem* newItem = makeMacroItem(cloned);
        if (parent) parent->insertChild(parent->indexOfChild(item) + 1, newItem);
        else insertTopLevelItem(indexOfTopLevelItem(item) + 1, newItem);
        setCurrentItem(newItem);
        renumberRows();
        emit macrosChanged();
    } else if (action == del) {
        deleteItem(item);
    }
}
