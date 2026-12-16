#ifndef PASSWORDDIALOG_H
#define PASSWORDDIALOG_H

#include <QDialog>
#include <QVector>
#include "CryptoVault.h"

class QLabel;
class QTableWidget;
class QTableWidgetItem;
class QComboBox;
class QLineEdit;
class QPushButton;
class QTimer;
class QCloseEvent;

class PasswordVaultDialog : public QDialog {
    Q_OBJECT
public:
    explicit PasswordVaultDialog(QWidget* parent = nullptr);
    ~PasswordVaultDialog() override;

protected:
    // 关闭/确定时记住窗口位置和大小，下次打开时恢复
    void done(int r) override;
    void closeEvent(QCloseEvent* e) override;
    void showEvent(QShowEvent* e) override;
    void hideEvent(QHideEvent* e) override;

private slots:
    void onAdd();
    void onEdit();
    void onDelete();
    void onMoveTop();       // 置顶
    void onMoveUp();        // 上移一条
    void onMoveDown();      // 下移一条
    void onMoveBottom();    // 置底
    void onCopyUsername();
    void onCopyPassword();
    void onCopyTotp();
    void onExportCsv();
    void onLock();
    void onSelectionChanged();
    void onFilterChanged();
    void onVaultLocked();
    void onRefreshTotp();

private:
    void reloadTable();
    QStringList collectCategories() const;
    VaultEntry currentEntry() const;
    void startClipboardClearTimer();
    void updateTotpColumn();
    // where: 0=置顶 1=上移 2=下移 3=置底
    void moveCurrentEntry(int where);

    QLabel* countLabel_ = nullptr;      // 页头：共几条 / 显示几条
    QComboBox* categoryFilter_ = nullptr;
    QLineEdit* searchEdit_ = nullptr;
    QTableWidget* table_ = nullptr;
    QPushButton* editBtn_ = nullptr;
    QPushButton* delBtn_ = nullptr;
    QPushButton* copyUserBtn_ = nullptr;
    QPushButton* copyPwdBtn_ = nullptr;
    QPushButton* moveTopBtn_ = nullptr;
    QPushButton* moveUpBtn_ = nullptr;
    QPushButton* moveDownBtn_ = nullptr;
    QPushButton* moveBottomBtn_ = nullptr;

    QTimer* clipboardTimer_ = nullptr;
    QTimer* totpTimer_ = nullptr;
    QVector<VaultEntry> entries_;
    QVector<int> visibleRows_;
    QString lastCopied_;
};

#endif // PASSWORDDIALOG_H
