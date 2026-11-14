#ifndef ENTRYEDITDIALOG_H
#define ENTRYEDITDIALOG_H

#include <QDialog>
#include "CryptoVault.h"

class QLineEdit;
class QComboBox;
class QTextEdit;
class QPushButton;

class EntryEditDialog : public QDialog {
    Q_OBJECT
public:
    explicit EntryEditDialog(const VaultEntry* entry, const QStringList& existingCategories,
                             QWidget* parent = nullptr);

    VaultEntry entry() const;

protected:
    // 关闭时记住窗口大小，下次打开时恢复
    void done(int r) override;

private slots:
    void onGeneratePassword();
    void onToggleShowPassword(bool show);
    void onAccept();
    void onShowHistory();

private:
    QLineEdit* titleEdit_ = nullptr;
    QLineEdit* urlEdit_ = nullptr;
    QLineEdit* usernameEdit_ = nullptr;
    QLineEdit* passwordEdit_ = nullptr;
    QPushButton* showPwdBtn_ = nullptr;
    QLineEdit* totpEdit_ = nullptr;
    QComboBox* categoryCombo_ = nullptr;
    QTextEdit* notesEdit_ = nullptr;
    QPushButton* historyBtn_ = nullptr;
    bool passwordVisible_ = false;

    bool isEditMode_ = false;
    QString originalPassword_;
    QVector<QPair<qint64, QString>> originalHistory_;
};

#endif // ENTRYEDITDIALOG_H
