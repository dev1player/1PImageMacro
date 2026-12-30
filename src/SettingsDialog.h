#pragma once
#include <QDialog>
#include <QKeySequence>
#include <QList>
#include <QString>

class QPushButton;
class QTableWidget;
class QTableWidgetItem;

struct ShortcutEntry {
    QString id;
    QString name;
    QKeySequence key1;
    QKeySequence key2;
};

QList<ShortcutEntry> defaultShortcuts();

class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    explicit SettingsDialog(const QList<ShortcutEntry>& shortcuts, QWidget* parent = nullptr);

    QList<ShortcutEntry> shortcuts() const { return working_; }

protected:
    bool eventFilter(QObject* obj, QEvent* event) override;

private:
    void populateGrid();
    void beginCapture(int row, int col);
    void cancelCapture();
    void applyCapture(const QKeySequence& seq);
    void resetDefaults();

    QList<ShortcutEntry> working_;
    QTableWidget* grid_ = nullptr;
    QPushButton* tabShortcutsBtn_ = nullptr;
    QPushButton* resetBtn_ = nullptr;
    QPushButton* saveBtn_ = nullptr;
    QPushButton* cancelBtn_ = nullptr;

    int captureRow_ = -1;
    int captureCol_ = -1;
};

