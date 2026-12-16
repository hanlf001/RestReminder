#ifndef MASTERPASSWORDDIALOG_H
#define MASTERPASSWORDDIALOG_H

#include <QDialog>

class QLineEdit;
class QLabel;
class QPushButton;

// 主密码输入对话框
// mode = true : 首次使用，设置主密码（两次输入确认）
// mode = false: 解锁已有库
class MasterPasswordDialog : public QDialog {
    Q_OBJECT
public:
    explicit MasterPasswordDialog(bool setupMode, QWidget* parent = nullptr);

    QString password() const;

    // 上一次没解开：清空两个输入框、焦点回到第一个，并在原位显示错误
    void prepareRetry(const QString& error);

private slots:
    void onAccept();

private:
    bool setupMode_;
    QLineEdit* pwEdit1_ = nullptr;
    QLineEdit* pwEdit2_ = nullptr;
    QLabel* hintLabel_ = nullptr;
    QPushButton* okBtn_ = nullptr;
};

#endif // MASTERPASSWORDDIALOG_H
