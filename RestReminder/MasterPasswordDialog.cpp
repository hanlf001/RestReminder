#include "MasterPasswordDialog.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QMessageBox>

MasterPasswordDialog::MasterPasswordDialog(bool setupMode, QWidget* parent)
    : QDialog(parent), setupMode_(setupMode)
{
    setWindowTitle(setupMode_ ? QStringLiteral("设置主密码") : QStringLiteral("解锁密码库"));
    setFixedWidth(380);

    QVBoxLayout* lay = new QVBoxLayout(this);

    QLabel* title = new QLabel(setupMode_
        ? QStringLiteral("<b>首次使用，请设置一个主密码</b><br>"
                         "<span style='color:#888'>这个主密码以后每次打开密码库都要输入，"
                         "<font color='red'>忘记了无法找回</font>，请务必牢记。</span>")
        : QStringLiteral("<b>请输入主密码</b><br>"
                         "<span style='color:#888'>输入后才能查看保存的账号密码。</span>"), this);
    title->setWordWrap(true);
    lay->addWidget(title);

    lay->addSpacing(10);

    QLabel* l1 = new QLabel(QStringLiteral("主密码："), this);
    pwEdit1_ = new QLineEdit(this);
    pwEdit1_->setEchoMode(QLineEdit::Password);
    pwEdit1_->setPlaceholderText(QStringLiteral("至少 8 位，建议混合大小写/数字/符号"));
    lay->addWidget(l1);
    lay->addWidget(pwEdit1_);

    if (setupMode_) {
        QLabel* l2 = new QLabel(QStringLiteral("再次输入："), this);
        pwEdit2_ = new QLineEdit(this);
        pwEdit2_->setEchoMode(QLineEdit::Password);
        lay->addWidget(l2);
        lay->addWidget(pwEdit2_);
    }

    hintLabel_ = new QLabel(this);
    hintLabel_->setStyleSheet(QStringLiteral("color:#c0392b;"));
    hintLabel_->setWordWrap(true);
    lay->addWidget(hintLabel_);

    lay->addStretch();

    QHBoxLayout* btnLay = new QHBoxLayout;
    btnLay->addStretch();
    okBtn_ = new QPushButton(QStringLiteral("确定"), this);
    QPushButton* cancelBtn = new QPushButton(QStringLiteral("取消"), this);
    btnLay->addWidget(okBtn_);
    btnLay->addWidget(cancelBtn);
    lay->addLayout(btnLay);

    connect(okBtn_, &QPushButton::clicked, this, &MasterPasswordDialog::onAccept);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(pwEdit1_, &QLineEdit::returnPressed, this, &MasterPasswordDialog::onAccept);
    if (pwEdit2_) connect(pwEdit2_, &QLineEdit::returnPressed, this, &MasterPasswordDialog::onAccept);

    pwEdit1_->setFocus();
}

QString MasterPasswordDialog::password() const {
    return pwEdit1_->text();
}

void MasterPasswordDialog::onAccept() {
    QString p1 = pwEdit1_->text();
    if (p1.size() < 4) {
        hintLabel_->setText(QStringLiteral("主密码太短，至少 4 位。"));
        return;
    }
    if (setupMode_) {
        QString p2 = pwEdit2_->text();
        if (p1 != p2) {
            hintLabel_->setText(QStringLiteral("两次输入不一致，请重新输入。"));
            pwEdit2_->clear();
            pwEdit2_->setFocus();
            return;
        }
    }
    accept();
}
