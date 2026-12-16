#include "RemoteComputerDialog.h"
#include "WakeOnLan.h"
#include "UiKit.h"

#include <QComboBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

RemoteComputerDialog::RemoteComputerDialog(const QVector<RemoteComputerInfo>& existing,
                                           int editIndex, QWidget* parent)
    : QDialog(parent)
    , existing_(existing)
    , editIndex_(editIndex)
{
    const bool editing = editIndex >= 0 && editIndex < existing.size();
    setWindowTitle(editing ? QStringLiteral("修改电脑") : QStringLiteral("添加电脑"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setMinimumWidth(560);
    Ui::applyLight(this);

    QVBoxLayout* mainLay = new QVBoxLayout(this);
    mainLay->setContentsMargins(24, 20, 24, 16);
    mainLay->setSpacing(14);

    QLabel* title = new QLabel(editing ? QStringLiteral("修改电脑") : QStringLiteral("添加电脑"), this);
    title->setObjectName(QStringLiteral("dialogTitle"));
    mainLay->addWidget(title);

    // —— 表单：左标签，右控件（可以再跟一两个并排的小按钮）
    form_ = new QGridLayout;
    form_->setHorizontalSpacing(12);
    form_->setVerticalSpacing(10);
    form_->setColumnMinimumWidth(0, 92);
    form_->setColumnStretch(1, 1);

    auto addRow = [this](int row, const QString& label, QWidget* field,
                         const QList<QWidget*>& extras) {
        QLabel* l = new QLabel(label, this);
        l->setObjectName(QStringLiteral("formLabel"));
        form_->addWidget(l, row, 0, 1, 1, Qt::AlignLeft | Qt::AlignVCenter);
        if (extras.isEmpty()) {
            form_->addWidget(field, row, 1);
            return l;
        }
        QHBoxLayout* h = new QHBoxLayout;
        h->setSpacing(8);
        h->addWidget(field, 1);
        for (QWidget* w : extras) h->addWidget(w);
        form_->addLayout(h, row, 1);
        return l;
    };

    nameEdit_ = new QLineEdit(this);
    nameEdit_->setPlaceholderText(QStringLiteral("例如：客厅电脑、书房主机"));
    addRow(0, QStringLiteral("显示名称 *"), nameEdit_, {});

    hostEdit_ = new QLineEdit(this);
    hostEdit_->setPlaceholderText(QStringLiteral("192.168.1.10 或计算机名"));
    addRow(1, QStringLiteral("IP 地址 *"), hostEdit_, {});

    macEdit_ = new QLineEdit(this);
    macEdit_->setPlaceholderText(QStringLiteral("60-3A-7C-95-10-E7（不填则不能网络唤醒）"));
    QPushButton* verifyBtn = Ui::makeIconBtn(QStringLiteral("check"), QStringLiteral("校验 MAC 格式是否合法"), this, "", "xs");
    addRow(2, QStringLiteral("网卡 MAC"), macEdit_, { verifyBtn });

    wolPortSpin_ = new QSpinBox(this);
    wolPortSpin_->setRange(1, 65535);
    wolPortSpin_->setValue(9);
    wolPortSpin_->setFixedWidth(110);
    addRow(3, QStringLiteral("WOL 端口"), wolPortSpin_, {});

    channelCombo_ = new QComboBox(this);
    channelCombo_->addItem(QStringLiteral("SSH 命令行（推荐）"), QStringLiteral("ssh"));
    channelCombo_->addItem(QStringLiteral("RPC 远程管理"), QStringLiteral("rpc"));
    addRow(4, QStringLiteral("控制通道"), channelCombo_, {});

    userEdit_ = new QLineEdit(this);
    userEdit_->setPlaceholderText(QStringLiteral("远程电脑的管理员账号 / SSH 登录用户"));
    addRow(5, QStringLiteral("登录账号 *"), userEdit_, {});

    pwdEdit_ = new QLineEdit(this);
    pwdEdit_->setEchoMode(QLineEdit::Password);
    pwdEdit_->setPlaceholderText(QStringLiteral("RPC 登录密码（仅保存在本机）"));
    showPwdBtn_ = Ui::makeIconBtn(QStringLiteral("eye"), QStringLiteral("显示密码"), this, "", "xs");
    showPwdBtn_->setCheckable(true);
    pwdLabel_ = addRow(6, QStringLiteral("RPC 密码"), pwdEdit_, { showPwdBtn_ });

    sshPortSpin_ = new QSpinBox(this);
    sshPortSpin_->setRange(1, 65535);
    sshPortSpin_->setValue(22);
    sshPortSpin_->setFixedWidth(90);
    keyEdit_ = new QLineEdit(this);
    keyEdit_->setPlaceholderText(QStringLiteral("私钥路径（留空用默认 / ssh-agent）"));
    browseBtn_ = Ui::makeIconBtn(QStringLiteral("folder"), QStringLiteral("选择 SSH 私钥文件"), this, "", "xs");
    sshLabel_ = addRow(7, QStringLiteral("SSH 端口 / 私钥"), sshPortSpin_,
                       { keyEdit_, browseBtn_ });

    mainLay->addLayout(form_);

    hintLabel_ = new QLabel(this);
    hintLabel_->setObjectName(QStringLiteral("hint"));
    hintLabel_->setWordWrap(true);
    mainLay->addWidget(hintLabel_);

    QPushButton* okBtn = Ui::makeBtn(QStringLiteral("保存"), this, "primary");
    okBtn->setDefault(true);
    QPushButton* cancelBtn = Ui::makeBtn(QStringLiteral("取消"), this);
    QHBoxLayout* btnLay = new QHBoxLayout;
    btnLay->setSpacing(8);
    btnLay->addStretch(1);
    btnLay->addWidget(cancelBtn);
    btnLay->addWidget(okBtn);
    mainLay->addLayout(btnLay);

    connect(channelCombo_, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
            this, &RemoteComputerDialog::onChannelChanged);
    connect(browseBtn_, &QPushButton::clicked, this, &RemoteComputerDialog::onBrowseKey);
    connect(verifyBtn, &QPushButton::clicked, this, &RemoteComputerDialog::onVerifyMac);
    connect(okBtn, &QPushButton::clicked, this, &RemoteComputerDialog::onAccept);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(showPwdBtn_, &QPushButton::toggled, this, [this](bool show) {
        passwordVisible_ = show;
        pwdEdit_->setEchoMode(show ? QLineEdit::Normal : QLineEdit::Password);
        Ui::setBtnIcon(showPwdBtn_,
                       show ? QStringLiteral("eye-off") : QStringLiteral("eye"),
                       QColor(0x41, 0x50, 0x6a), 15,
                       show ? QStringLiteral("隐藏密码") : QStringLiteral("显示密码"));
    });

    if (editing) {
        const RemoteComputerInfo& c = existing.at(editIndex);
        nameEdit_->setText(c.name);
        hostEdit_->setText(c.host);
        macEdit_->setText(c.mac);
        wolPortSpin_->setValue(c.wolPort > 0 ? c.wolPort : 9);
        userEdit_->setText(c.user);
        pwdEdit_->setText(c.password);
        sshPortSpin_->setValue(c.sshPort > 0 ? c.sshPort : 22);
        keyEdit_->setText(c.sshKeyPath);
        const int idx = channelCombo_->findData(c.channel);
        channelCombo_->setCurrentIndex(idx >= 0 ? idx : 0);
    }

    onChannelChanged();
    nameEdit_->setFocus();

    // 布局建好之后再恢复上次拖动的窗口大小
    {
        QSettings st(AppSettings::org(), AppSettings::app());
        const QByteArray geo = st.value(QStringLiteral("remotePcDlgGeo")).toByteArray();
        if (!geo.isEmpty()) {
            restoreGeometry(geo);
            if (width() < 560) resize(560, qMax(height(), 520));
        }
    }
    Ui::keepOnScreen(this);
}

RemoteComputerInfo RemoteComputerDialog::result() const {
    RemoteComputerInfo c;
    c.name = nameEdit_->text().trimmed();
    c.host = hostEdit_->text().trimmed();
    c.mac = macEdit_->text().trimmed();
    c.wolPort = wolPortSpin_->value();
    c.channel = channelCombo_->currentData().toString();
    c.user = userEdit_->text().trimmed();
    c.password = pwdEdit_->text();
    c.sshPort = sshPortSpin_->value();
    c.sshKeyPath = keyEdit_->text().trimmed();
    return c;
}

void RemoteComputerDialog::onChannelChanged() {
    const bool ssh = channelCombo_->currentData().toString() == QStringLiteral("ssh");
    pwdLabel_->setVisible(!ssh);
    pwdEdit_->setVisible(!ssh);
    showPwdBtn_->setVisible(!ssh);
    sshLabel_->setVisible(ssh);
    sshPortSpin_->setVisible(ssh);
    keyEdit_->setVisible(ssh);
    browseBtn_->setVisible(ssh);
    hintLabel_->setStyleSheet(QString());
    hintLabel_->setText(ssh
        ? QStringLiteral("SSH 通道在远程机上执行 shutdown 命令，需远程机开启 SSH 服务；"
                         "RPC 密码不用于密钥登录。")
        : QStringLiteral("RPC 通道走 Windows 远程管理接口，需远程机开启“文件和打印机共享”，"
                         "且账号有管理员权限。"));
}

void RemoteComputerDialog::onBrowseKey() {
    const QString f = QFileDialog::getOpenFileName(this, QStringLiteral("选择 SSH 私钥文件"),
                                                   keyEdit_->text());
    if (!f.isEmpty())
        keyEdit_->setText(f);
}

void RemoteComputerDialog::onVerifyMac() {
    const QString text = macEdit_->text().trimmed();
    if (text.isEmpty()) {
        hintLabel_->setStyleSheet(QString());
        hintLabel_->setText(QStringLiteral("MAC 为空：这台电脑只能远程关机，不能网络唤醒。"));
        return;
    }
    QByteArray mac;
    if (WakeOnLan::parseMac(text, mac)) {
        hintLabel_->setStyleSheet(QStringLiteral("color:#0e9c6e;"));
        hintLabel_->setText(QStringLiteral("MAC 格式正确，可以发送网络唤醒包。"));
    }
    else {
        hintLabel_->setStyleSheet(QStringLiteral("color:#c94a37;"));
        hintLabel_->setText(QStringLiteral("MAC 格式错误：需要 12 位十六进制，例如 60-3A-7C-95-10-E7。"));
    }
}

void RemoteComputerDialog::onAccept() {
    const RemoteComputerInfo c = result();
    if (c.name.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("提示"), QStringLiteral("请填写显示名称。"));
        return;
    }
    if (c.host.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("提示"), QStringLiteral("请填写 IP 地址。"));
        return;
    }
    if (c.user.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("提示"), QStringLiteral("请填写登录账号。"));
        return;
    }
    if (!c.useSsh() && c.password.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("提示"), QStringLiteral("RPC 通道需要填写登录密码。"));
        return;
    }
    // 名称 / IP 不能与其他电脑重复
    for (int i = 0; i < existing_.size(); ++i) {
        if (i == editIndex_)
            continue;
        if (existing_.at(i).name.compare(c.name, Qt::CaseInsensitive) == 0) {
            QMessageBox::warning(this, QStringLiteral("提示"),
                                 QStringLiteral("名称“%1”已被其他电脑使用。").arg(c.name));
            return;
        }
        if (existing_.at(i).host.compare(c.host, Qt::CaseInsensitive) == 0) {
            QMessageBox::warning(this, QStringLiteral("提示"),
                                 QStringLiteral("IP“%1”已被电脑“%2”使用。")
                                     .arg(c.host, existing_.at(i).name));
            return;
        }
    }
    if (!c.mac.isEmpty()) {
        QByteArray mac;
        if (!WakeOnLan::parseMac(c.mac, mac)) {
            QMessageBox::warning(this, QStringLiteral("提示"),
                                 QStringLiteral("MAC 格式错误：需要 12 位十六进制，"
                                                "例如 60-3A-7C-95-10-E7。"));
            return;
        }
    }
    accept();
}

void RemoteComputerDialog::done(int r) {
    QSettings st(AppSettings::org(), AppSettings::app());
    st.setValue(QStringLiteral("remotePcDlgGeo"), saveGeometry());
    QDialog::done(r);
}
