#pragma once
#include <QJsonArray>
#include <QList>
#include <QTreeWidget>
#include <functional>

#include "Models.h"

// 폴더 + 항목 2단계 트리 (열 0 = 순번, 열 1 = 이름). 항목 데이터는 MacroItem 으로 ROLE_DATA 에 저장됩니다.
class MacroTreeWidget : public QTreeWidget {
    Q_OBJECT
public:
    static constexpr int FOLDER_ROLE = Qt::UserRole + 2;
    static constexpr int ICON_KEY_ROLE = Qt::UserRole + 3;
    static constexpr int ROW_COL = 0;
    static constexpr int NAME_COL = 1;

    explicit MacroTreeWidget(QWidget* parent = nullptr);

    QString listKind;   // sequence | always
    std::function<bool(MacroTreeWidget*, QTreeWidgetItem*, const QString&)> nameAvailableCallback;

    static bool isFolder(const QTreeWidgetItem* item);
    int count() const;
    QList<QTreeWidgetItem*> macroItems() const;
    QStringList macroNames() const;
    QStringList folderNames() const;
    int sequenceIndexForStep(int stepNumber) const;
    void renumberRows();

    QString uniqueFolderName(const QString& base = QString()) const;
    QString uniqueMacroName(const QString& base, QTreeWidgetItem* exclude = nullptr) const;
    QTreeWidgetItem* findFolder(const QString& name) const;
    QString currentFolderName() const;
    QTreeWidgetItem* addFolder(const QString& name, bool edit = true);
    QTreeWidgetItem* addMacro(MacroItem macro, const QString* folder = nullptr);

    QList<MacroItem> macros() const;
    QJsonArray layoutData() const;
    void loadMacros(QList<MacroItem> macros, const QJsonArray& layout = QJsonArray());
    bool selectMacroById(const QString& id);
    bool setTargetEnabled(const QString& targetType, const QString& targetName, bool enabled);
    std::optional<MacroItem> macroForItem(QTreeWidgetItem* item) const;
    void updateMacro(QTreeWidgetItem* item, MacroItem macro);
    std::optional<MacroItem> currentMacro() const;
    void updateCurrentMacro(MacroItem macro);
    void normalizeCompletionForList();
    void updateItemIcon(QTreeWidgetItem* item, const MacroItem& macro);

    static MacroItem itemMacro(const QTreeWidgetItem* item);
    static void setItemMacro(QTreeWidgetItem* item, const MacroItem& macro);

signals:
    void currentMacroChanged();
    void macrosChanged();

protected:
    void dropEvent(QDropEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    bool isNameAvailable(const QString& name, QTreeWidgetItem* exclude) const;
    void applyItemCheckboxPolicy(QTreeWidgetItem* item, bool enabled);
    QTreeWidgetItem* makeMacroItem(MacroItem macro);
    QTreeWidgetItem* makeFolderItem(const QString& name, bool enabled);
    bool readItemEnabled(const QTreeWidgetItem* item) const;
    void sanitizeForList(MacroItem& m) const;
    void syncFolderMetadata();
    void renameItem(QTreeWidgetItem* item);
    void onItemChanged(QTreeWidgetItem* item, int column);
    void onDoubleClicked(QTreeWidgetItem* item);
    void deleteItem(QTreeWidgetItem* item);
    void openContextMenu(const QPoint& pos);
};
