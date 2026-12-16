#include "MasterPasswordDialog.h"
#include "UiKit.h"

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
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setFixedWidth(420);
    Ui::applyLight(this);

    QVBoxLayout* lay = new QVBoxLayout(this);
    lay->setContentsMargins(24, 22, 24, 16);
    lay->setSpacing(6);

    QLabel* title = new QLabel(setupMode_ ? QStringLiteral("设置主密码") : QStringLiteral("解锁密码库"), this);
    title->setObjectName(QStringLiteral("dialogTitle"));
    lay->addWidget(title);

    QLabel* intro = new QLabel(setupMode_
        ? QStringLiteral("首次使用，请设置一个主密码。以后每次打开密码库都要输入它，"
                         "<span style='color:#c94a37'>忘记了无法找回</span>，请务必牢记。")
        : QStringLiteral("输入主密码后，才能查看保存的账号密码。"), this);
    intro->setObjectName(QStringLiteral("introText"));
    intro->setWordWrap(true);
    lay->addWidget(intro);

    lay->addSpacing(10);

    QLabel* l1 = new QLabel(QStringLiteral("主密码"), this);
    l1->setObjectName(QStringLiteral("formLabel"));
    lay->addWidget(l1);
    pwEdit1_ = new QLineEdit(this);
    pwEdit1_->setEchoMode(QLineEdit::Password);
    pwEdit1_->setPlaceholderText(setupMode_
        ? QStringLiteral("至少 4 位，建议 8 位以上，混合大小写 / 数字 / 符号")
        : QStringLiteral("请输入主密码"));
    lay->addWidget(pwEdit1_);

    if (setupMode_) {
        lay->addSpacing(6);
        QLabel* l2 = new QLabel(QStringLiteral("再次输入"), this);
        l2->setObjectName(QStringLiteral("formLabel"));
        lay->addWidget(l2);
        pwEdit2_ = new QLineEdit(this);
        pwEdit2_->setEchoMode(QLineEdit::Password);
        pwEdit2_->setPlaceholderText(QStringLiteral("再输入一次"));
        lay->addWidget(pwEdit2_);
    }

    lay->addSpacing(4);
    hintLabel_ = new QLabel(this);
    hintLabel_->setObjectName(QStringLiteral("errorText"));
    hintLabel_->setWordWrap(true);
    hintLabel_->setMinimumHeight(18);
    lay->addWidget(hintLabel_);

    lay->addSpacing(8);

    QHBoxLayout* btnLay = new QHBoxLayout;
    btnLay->setSpacing(8);
    btnLay->addStretch();
    QPushButton* cancelBtn = Ui::makeBtn(QStringLiteral("取消"), this);
    okBtn_ = Ui::makeBtn(setupMode_ ? QStringLiteral("创建密码库") : QStringLiteral("解锁"), this, "primary");
    okBtn_->setDefault(true);
    btnLay->addWidget(cancelBtn);
    btnLay->addWidget(okBtn_);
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

void MasterPasswordDialog::prepareRetry(const QString& error) {
    pwEdit1_->clear();
    if (pwEdit2_) pwEdit2_->clear();
    pwEdit1_->setFocus();
    hintLabel_->setText(error);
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
