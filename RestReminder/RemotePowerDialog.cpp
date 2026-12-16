#include "RemotePowerDialog.h"

#include "RemoteComputerDialog.h"
#include "RemotePower.h"
#include "WakeOnLan.h"
#include "UiKit.h"

#include <QCheckBox>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QSpinBox>
#include <QTextEdit>
#include <QThread>
#include <QTime>
#include <QTimer>
#include <QPointer>
#include <QVBoxLayout>

static const char* kGeoKey = "remotePowerWinGeo";

RemotePowerDialog::RemotePowerDialog(QWidget* parent)
    : QDialog(parent)
    , wol_(new WakeOnLan(this))
    , power_(new RemotePower(this))
    , statusTimer_(new QTimer(this))
{
    setWindowTitle(QStringLiteral("远程开关机"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setMinimumSize(860, 560);
    resize(980, 640);

    // 只写带 objectName 的专属规则，按钮 / 输入框 / 胶囊 / 列表这些通用样式在 UiKit 里
    Ui::applyLight(this, QStringLiteral(R"QSS(
QFrame#pcCard { background:transparent; border:1px solid transparent; border-radius:9px; }
QFrame#pcCard[selected="true"] { background:#eaf1fe; border:1px solid #c5dafc; }
QFrame#pcCard[selected="true"] QLabel#cardTitle { color:#1b4fd6; }
QLabel#pcSub { font-size:11px; color:#8494a8; }
QTextEdit#logView { font-family:Consolas; font-size:12px; color:#41506a; }
QListWidget#pcList::item { margin:0 0 2px 0; }
)QSS"));

    buildUi();
    loadComputers();

    connect(power_, &RemotePower::pingFinished, this, &RemotePowerDialog::onPingFinished);
    connect(statusTimer_, &QTimer::timeout, this, &RemotePowerDialog::onPing);
    statusTimer_->setInterval(5000);

    // 布局建好之后再恢复上次拖动的窗口大小 / 位置
    {
        QSettings st(AppSettings::org(), AppSettings::app());
        const QByteArray geo = st.value(QLatin1String(kGeoKey)).toByteArray();
        if (!geo.isEmpty()) {
            restoreGeometry(geo);
            if (width() < 860 || height() < 560)
                resize(qMax(width(), 960), qMax(height(), 620));
            bool onScreen = false;
            const QRect fr = frameGeometry();
            for (QScreen* s : QGuiApplication::screens()) {
                if (s->availableGeometry().intersects(fr)) { onScreen = true; break; }
            }
            if (!onScreen) {
                resize(980, 640);
                if (QScreen* s = QGuiApplication::primaryScreen())
                    move(s->availableGeometry().center() - rect().center());
            }
        }
    }
    Ui::keepOnScreen(this);
}

RemotePowerDialog::~RemotePowerDialog() = default;

void RemotePowerDialog::buildUi() {
    QVBoxLayout* mainLay = new QVBoxLayout(this);
    mainLay->setContentsMargins(24, 20, 24, 16);
    mainLay->setSpacing(12);

    // —— 页头
    mainLay->addWidget(Ui::newPageHeader(
        this, QStringLiteral("远程开关机"),
        QStringLiteral("网络唤醒开机 · 远程关机 / 重启，电脑配置只保存在本机")));

    QHBoxLayout* body = new QHBoxLayout;
    body->setSpacing(12);
    mainLay->addLayout(body, 1);

    // —— 左：可控电脑列表
    QVBoxLayout* lb = nullptr;
    QFrame* listCard = Ui::newCard(this, &lb, "card", 14, 8);
    listCard->setFixedWidth(276);
    body->addWidget(listCard);

    QHBoxLayout* listHead = new QHBoxLayout;
    listHead->setSpacing(6);
    QLabel* listTitle = new QLabel(QStringLiteral("可控电脑"), listCard);
    listTitle->setObjectName(QStringLiteral("cardTitle"));
    countLabel_ = new QLabel(listCard);
    countLabel_->setObjectName(QStringLiteral("cardSub"));
    listHead->addWidget(listTitle);
    listHead->addStretch(1);
    listHead->addWidget(countLabel_);
    lb->addLayout(listHead);

    list_ = new QListWidget(listCard);
    list_->setObjectName(QStringLiteral("pcList"));
    list_->setSelectionMode(QAbstractItemView::SingleSelection);
    lb->addWidget(list_, 1);

    emptyTip_ = new QLabel(QStringLiteral("还没有可控电脑，点下面的 + 把常用的电脑加进来。"), listCard);
    emptyTip_->setObjectName(QStringLiteral("hint"));
    emptyTip_->setWordWrap(true);
    emptyTip_->hide();
    lb->addWidget(emptyTip_);

    addBtn_ = Ui::makeIconBtn(QStringLiteral("plus"), QStringLiteral("添加一台可控电脑"), listCard, "primary", "xs");
    editBtn_ = Ui::makeIconBtn(QStringLiteral("pencil"), QStringLiteral("修改选中的电脑"), listCard, "", "xs");
    delBtn_ = Ui::makeIconBtn(QStringLiteral("trash"), QStringLiteral("删除选中的电脑"), listCard, "danger", "xs");
    QHBoxLayout* listBtns = new QHBoxLayout;
    listBtns->setSpacing(6);
    listBtns->addWidget(addBtn_);
    listBtns->addWidget(editBtn_);
    listBtns->addWidget(delBtn_);
    listBtns->addStretch(1);
    lb->addLayout(listBtns);

    // —— 右：当前电脑 + 操作 + 日志
    QVBoxLayout* right = new QVBoxLayout;
    right->setSpacing(12);
    body->addLayout(right, 1);

    QVBoxLayout* db = nullptr;
    detailCard_ = Ui::newCard(this, &db, "card", 16, 10);
    right->addWidget(detailCard_);

    QHBoxLayout* detHead = new QHBoxLayout;
    detHead->setSpacing(8);
    QLabel* detTitle = new QLabel(QStringLiteral("当前电脑"), detailCard_);
    detTitle->setObjectName(QStringLiteral("cardTitle"));
    statusPill_ = Ui::makePill(detailCard_, QStringLiteral("gray"), QStringLiteral("未选择"));
    statusSub_ = new QLabel(detailCard_);
    statusSub_->setObjectName(QStringLiteral("hint"));
    detHead->addWidget(detTitle);
    detHead->addStretch(1);
    detHead->addWidget(statusPill_);
    detHead->addWidget(statusSub_);
    db->addLayout(detHead);

    QGridLayout* grid = new QGridLayout;
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(8);
    grid->setColumnMinimumWidth(0, 72);
    grid->setColumnStretch(1, 1);
    auto addInfoRow = [this, grid](int row, const QString& label, QLineEdit** out) {
        QLabel* l = new QLabel(label, detailCard_);
        l->setObjectName(QStringLiteral("formLabel"));
        grid->addWidget(l, row, 0, Qt::AlignLeft | Qt::AlignVCenter);
        QLineEdit* e = new QLineEdit(detailCard_);
        e->setReadOnly(true);
        e->setPlaceholderText(QStringLiteral("—"));
        grid->addWidget(e, row, 1);
        *out = e;
        return l;
    };
    addInfoRow(0, QStringLiteral("名称"), &nameValue_);
    addInfoRow(1, QStringLiteral("IP 地址"), &hostValue_);
    addInfoRow(2, QStringLiteral("网卡 MAC"), &macValue_);
    addInfoRow(3, QStringLiteral("控制通道"), &channelValue_);
    addInfoRow(4, QStringLiteral("登录账号"), &userValue_);
    pwdLabel_ = addInfoRow(5, QStringLiteral("RPC 密码"), &pwdValue_);
    pwdValue_->setEchoMode(QLineEdit::Password);
    db->addLayout(grid);

    // 操作按钮只放图标，说明放 tooltip：开机 / 检测 / 关机 / 重启 / 取消关机
    btnOn_ = Ui::makeIconBtn(QStringLiteral("power"),
                             QStringLiteral("网络唤醒开机：给这台电脑发送 WOL 魔术包"), detailCard_, "primary");
    btnPing_ = Ui::makeIconBtn(QStringLiteral("signal"),
                               QStringLiteral("检测状态：ping 一次看是否在线"), detailCard_);
    btnShutdown_ = Ui::makeIconBtn(QStringLiteral("power"),
                                   QStringLiteral("远程关机（延迟时间内可以取消）"), detailCard_, "danger");
    btnReboot_ = Ui::makeIconBtn(QStringLiteral("refresh"),
                                 QStringLiteral("远程重启"), detailCard_);
    btnAbort_ = Ui::makeIconBtn(QStringLiteral("x-circle"),
                                QStringLiteral("取消关机：撤回还在倒计时的关机 / 重启"), detailCard_);
    QHBoxLayout* ops = new QHBoxLayout;
    ops->setSpacing(8);
    ops->addWidget(btnOn_);
    ops->addWidget(btnPing_);
    ops->addWidget(btnShutdown_);
    ops->addWidget(btnReboot_);
    ops->addWidget(btnAbort_);
    ops->addStretch(1);
    db->addLayout(ops);

    delaySpin_ = new QSpinBox(detailCard_);
    delaySpin_->setRange(0, 600);
    delaySpin_->setSuffix(QStringLiteral(" 秒"));
    delaySpin_->setFixedWidth(110);
    forceCheck_ = new QCheckBox(QStringLiteral("强制关闭未保存的程序"), detailCard_);
    QLabel* optHint = new QLabel(QStringLiteral("延迟期间点取消关机图标可撤回"), detailCard_);
    optHint->setObjectName(QStringLiteral("hint"));
    QHBoxLayout* opts = new QHBoxLayout;
    QLabel* delayLabel = new QLabel(QStringLiteral("关机延迟"), detailCard_);
    delayLabel->setObjectName(QStringLiteral("formLabel"));
    opts->setSpacing(8);
    opts->addWidget(delayLabel);
    opts->addWidget(delaySpin_);
    opts->addWidget(forceCheck_);
    opts->addStretch(1);
    opts->addWidget(optHint);
    db->addLayout(opts);

    QVBoxLayout* gb = nullptr;
    QFrame* logCard = Ui::newCard(this, &gb, "card", 14, 8);
    right->addWidget(logCard, 1);

    QHBoxLayout* logHead = new QHBoxLayout;
    logHead->setSpacing(8);
    QLabel* logTitle = new QLabel(QStringLiteral("运行日志"), logCard);
    logTitle->setObjectName(QStringLiteral("cardTitle"));
    QLabel* logHint = new QLabel(QStringLiteral("开关机结果与错误会记在这里"), logCard);
    logHint->setObjectName(QStringLiteral("hint"));
    QPushButton* clearBtn = Ui::makeIconBtn(QStringLiteral("broom"), QStringLiteral("清空运行日志"), logCard, "ghost", "xs");
    logHead->addWidget(logTitle);
    logHead->addSpacing(4);
    logHead->addWidget(logHint);
    logHead->addStretch(1);
    logHead->addWidget(clearBtn);
    gb->addLayout(logHead);

    logView_ = new QTextEdit(logCard);
    logView_->setObjectName(QStringLiteral("logView"));
    logView_->setReadOnly(true);
    logView_->document()->setMaximumBlockCount(400);
    gb->addWidget(logView_, 1);

    connect(addBtn_, &QPushButton::clicked, this, &RemotePowerDialog::onAdd);
    connect(editBtn_, &QPushButton::clicked, this, &RemotePowerDialog::onEdit);
    connect(delBtn_, &QPushButton::clicked, this, &RemotePowerDialog::onDelete);
    connect(btnOn_, &QPushButton::clicked, this, &RemotePowerDialog::onPowerOn);
    connect(btnPing_, &QPushButton::clicked, this, &RemotePowerDialog::onPing);
    connect(btnShutdown_, &QPushButton::clicked, this, &RemotePowerDialog::onShutdown);
    connect(btnReboot_, &QPushButton::clicked, this, &RemotePowerDialog::onReboot);
    connect(btnAbort_, &QPushButton::clicked, this, &RemotePowerDialog::onAbort);
    connect(clearBtn, &QPushButton::clicked, this, &RemotePowerDialog::onClearLog);
    connect(list_, &QListWidget::itemSelectionChanged, this, &RemotePowerDialog::onSelectionChanged);
    connect(list_, &QListWidget::itemDoubleClicked, this, &RemotePowerDialog::onEdit);
}

void RemotePowerDialog::loadComputers() {
    computers_ = RemoteComputerStore::instance().load();

    QSettings st(AppSettings::org(), AppSettings::app());
    const QString last = st.value(QStringLiteral("remotePowerLast")).toString();
    int row = -1;
    if (!last.isEmpty())
        row = RemoteComputerStore::indexOf(computers_, last);
    refreshList(row);

    log(QStringLiteral("已载入 %1 台电脑的配置。").arg(computers_.size()));
}

bool RemotePowerDialog::saveComputers() {
    if (!RemoteComputerStore::instance().save(computers_)) {
        QMessageBox::warning(this, QStringLiteral("保存失败"),
                             QStringLiteral("无法写入配置文件：\n%1")
                                 .arg(RemoteComputerStore::instance().filePath()));
        return false;
    }
    return true;
}

void RemotePowerDialog::refreshList(int selectRow) {
    // 记住当前电脑的 IP，避免刷新后选中跳到别的行
    QString keepHost;
    if (selectRow < 0) {
        if (const RemoteComputerInfo* c = currentComputer())
            keepHost = c->host;
    }

    list_->blockSignals(true);
    list_->clear();
    for (const RemoteComputerInfo& c : computers_) {
        QListWidgetItem* item = new QListWidgetItem(list_);
        item->setData(Qt::UserRole, c.host);
        item->setSizeHint(QSize(10, 56));
        list_->setItemWidget(item, makeComputerCard(c, false));
    }
    list_->blockSignals(false);

    int row = selectRow;
    if (row < 0 && !keepHost.isEmpty())
        row = RemoteComputerStore::indexOf(computers_, keepHost);
    if (row < 0 && !computers_.isEmpty())
        row = 0;
    if (row >= computers_.size())
        row = computers_.size() - 1;

    const bool hadSignals = list_->blockSignals(true);
    list_->setCurrentRow(row);
    list_->blockSignals(hadSignals);

    countLabel_->setText(QStringLiteral("共 %1 台").arg(computers_.size()));
    emptyTip_->setVisible(computers_.isEmpty());

    updateRowStatus();
    refreshSelectionStyle();
    applyCurrentToForm();
}

void RemotePowerDialog::refreshSelectionStyle() {
    const int cur = list_->currentRow();
    for (int i = 0; i < list_->count(); ++i) {
        QWidget* w = list_->itemWidget(list_->item(i));
        if (!w) continue;
        const bool on = (i == cur);
        if (w->property("selected").toBool() == on) continue;
        w->setProperty("selected", on);
        w->style()->unpolish(w);
        w->style()->polish(w);
    }

    const bool has = currentComputer() != nullptr;
    editBtn_->setEnabled(has);
    delBtn_->setEnabled(has);
}

void RemotePowerDialog::updateRowStatus() {
    auto toneText = [](const HostStatus& s, QString* tone) {
        if (!s.known) { *tone = QStringLiteral("gray"); return QStringLiteral("未检测"); }
        if (s.online) { *tone = QStringLiteral("green"); return QStringLiteral("已开机"); }
        *tone = QStringLiteral("red");
        return QStringLiteral("离线");
    };

    for (int i = 0; i < list_->count(); ++i) {
        QWidget* w = list_->itemWidget(list_->item(i));
        if (!w) continue;
        QLabel* pill = w->findChild<QLabel*>(QStringLiteral("pill"));
        if (!pill) continue;
        const QString host = list_->item(i)->data(Qt::UserRole).toString();
        const HostStatus s = status_.value(host);
        QString tone;
        const QString text = toneText(s, &tone);
        if (pill->text() == text && pill->property("tone").toString() == tone)
            continue;
        Ui::setPill(pill, tone, text);
    }
}

QWidget* RemotePowerDialog::makeComputerCard(const RemoteComputerInfo& c, bool selected) {
    QFrame* card = new QFrame;
    card->setObjectName(QStringLiteral("pcCard"));
    card->setProperty("selected", selected);
    card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    QVBoxLayout* v = new QVBoxLayout(card);
    v->setContentsMargins(12, 8, 12, 8);
    v->setSpacing(3);

    QHBoxLayout* r1 = new QHBoxLayout;
    r1->setSpacing(8);
    Ui::ElideLabel* name = new Ui::ElideLabel(Qt::ElideRight, card);
    name->setObjectName(QStringLiteral("cardTitle"));
    name->setFullText(c.name);
    r1->addWidget(name, 1);

    HostStatus st = status_.value(c.host);
    QString tone = QStringLiteral("gray");
    QString text = QStringLiteral("未检测");
    if (st.known) {
        if (st.online) { tone = QStringLiteral("green"); text = QStringLiteral("已开机"); }
        else { tone = QStringLiteral("red"); text = QStringLiteral("离线"); }
    }
    r1->addWidget(Ui::makePill(card, tone, text));
    v->addLayout(r1);

    Ui::ElideLabel* sub = new Ui::ElideLabel(Qt::ElideRight, card);
    sub->setObjectName(QStringLiteral("pcSub"));
    sub->setFullText(QStringLiteral("%1 · %2")
                         .arg(c.host, c.useSsh() ? QStringLiteral("SSH") : QStringLiteral("RPC")));
    v->addWidget(sub);
    return card;
}

int RemotePowerDialog::currentIndex() const {
    return list_ ? list_->currentRow() : -1;
}

const RemoteComputerInfo* RemotePowerDialog::currentComputer() const {
    const int row = currentIndex();
    if (row < 0 || row >= computers_.size())
        return nullptr;
    return &computers_.at(row);
}

void RemotePowerDialog::applyCurrentToForm() {
    const RemoteComputerInfo* c = currentComputer();
    const bool has = c != nullptr;

    const QList<QWidget*> actives = {
        btnOn_, btnPing_, btnShutdown_, btnReboot_, btnAbort_, delaySpin_, forceCheck_
    };
    for (QWidget* w : actives)
        w->setEnabled(has);

    if (!has) {
        nameValue_->clear(); hostValue_->clear(); macValue_->clear();
        channelValue_->clear(); userValue_->clear(); pwdValue_->clear();
        pwdLabel_->setVisible(false);
        pwdValue_->setVisible(false);
        Ui::setPill(statusPill_, QStringLiteral("gray"), QStringLiteral("未选择"));
        statusSub_->setText(QString());
        return;
    }

    nameValue_->setText(c->name);
    hostValue_->setText(c->host);
    macValue_->setText(c->mac.isEmpty()
                           ? QStringLiteral("（未设置，无法网络唤醒）")
                           : c->mac);
    userValue_->setText(c->user.isEmpty()
                            ? QStringLiteral("（未设置，无法远程关机）")
                            : c->user);
    const bool ssh = c->useSsh();
    channelValue_->setText(ssh ? QStringLiteral("SSH 命令行（端口 %1）").arg(c->sshPort)
                               : QStringLiteral("RPC 远程管理"));
    pwdLabel_->setVisible(!ssh);
    pwdValue_->setVisible(!ssh);
    pwdValue_->setText(c->password);

    const HostStatus st = status_.value(c->host);
    if (!st.known) {
        Ui::setPill(statusPill_, QStringLiteral("gray"), QStringLiteral("检测中"));
        statusSub_->setText(QStringLiteral("每 5 秒自动检测一次"));
    }
    else if (st.online) {
        Ui::setPill(statusPill_, QStringLiteral("green"), QStringLiteral("已开机"));
        statusSub_->setText(st.latency >= 0 ? QStringLiteral("延迟 %1 ms").arg(st.latency)
                                            : QStringLiteral("网络可达"));
    }
    else {
        Ui::setPill(statusPill_, QStringLiteral("red"), QStringLiteral("已关机 / 不在线"));
        statusSub_->setText(QStringLiteral("可以试试网络唤醒"));
    }
}

void RemotePowerDialog::log(const QString& text) {
    logView_->append(QStringLiteral("[%1] %2")
                         .arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")),
                              text.toHtmlEscaped()));
}

void RemotePowerDialog::onClearLog() {
    logView_->clear();
}

void RemotePowerDialog::onSelectionChanged() {
    refreshSelectionStyle();
    applyCurrentToForm();
    if (const RemoteComputerInfo* c = currentComputer()) {
        // 记住上次选中的电脑，下次打开直接回到它（ping 结果不写设置，只在切换时写）
        QSettings settings(AppSettings::org(), AppSettings::app());
        settings.setValue(QStringLiteral("remotePowerLast"), c->host);
        onPing();
    }
}

void RemotePowerDialog::onPing() {
    const RemoteComputerInfo* c = currentComputer();
    if (!c || c->host.isEmpty())
        return;
    pingHost_ = c->host;
    power_->pingAsync(c->host);
}

void RemotePowerDialog::onPingFinished(bool online, int latencyMs) {
    const RemoteComputerInfo* c = currentComputer();
    if (!c)
        return;
    // 用户在 ping 期间切换了电脑，这个结果已经过期
    if (pingHost_ != c->host)
        return;

    HostStatus st;
    st.known = true;
    st.online = online;
    st.latency = online ? latencyMs : -1;
    status_.insert(c->host, st);

    updateRowStatus();
    applyCurrentToForm();
}

// ---------------- 电脑增删改 ----------------

void RemotePowerDialog::onAdd() {
    RemoteComputerDialog dlg(computers_, -1, this);
    if (dlg.exec() != QDialog::Accepted)
        return;
    const RemoteComputerInfo c = dlg.result();
    computers_.append(c);
    if (saveComputers()) {
        refreshList(computers_.size() - 1);
        log(QStringLiteral("已添加电脑「%1」（%2）").arg(c.name, c.host));
    }
}

void RemotePowerDialog::onEdit() {
    const int row = currentIndex();
    if (row < 0 || row >= computers_.size())
        return;
    RemoteComputerDialog dlg(computers_, row, this);
    if (dlg.exec() != QDialog::Accepted)
        return;
    const RemoteComputerInfo before = computers_.at(row);
    computers_[row] = dlg.result();
    if (saveComputers()) {
        refreshList(row);
        onPing();
        log(QStringLiteral("已修改电脑「%1」（%2）").arg(before.name, before.host));
    }
}

void RemotePowerDialog::onDelete() {
    const int row = currentIndex();
    if (row < 0 || row >= computers_.size())
        return;
    const RemoteComputerInfo c = computers_.at(row);
    if (!Ui::confirm(this, QStringLiteral("删除电脑"),
                     QStringLiteral("确定删除「%1」（%2）吗？\n保存的账号密码会一并删除，且无法恢复。")
                         .arg(c.name, c.host),
                     QStringLiteral("删除"), true))
        return;

    computers_.removeAt(row);
    status_.remove(c.host);
    if (saveComputers()) {
        refreshList(qMin(row, computers_.size() - 1));
        log(QStringLiteral("已删除电脑「%1」（%2）").arg(c.name, c.host));
    }
}

// ---------------- 远程操作 ----------------

void RemotePowerDialog::onPowerOn() {
    const RemoteComputerInfo* c = currentComputer();
    if (!c)
        return;
    if (c->mac.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("「%1」没有设置 MAC 地址，无法网络唤醒。\n"
                                                "请点铅笔图标修改，填写网卡 MAC。")
                                     .arg(c->name));
        return;
    }
    if (wol_->sendMagicPacket(c->mac, QStringLiteral("255.255.255.255"),
                              static_cast<quint16>(c->wolPort))) {
        log(QStringLiteral("「%1」已发送网络唤醒魔术包（MAC %2，端口 %3），"
                           "开机后状态会自动刷新。")
                .arg(c->name, c->mac, QString::number(c->wolPort)));
    }
    else {
        log(QStringLiteral("「%1」魔术包发送失败，请检查 MAC 地址格式。").arg(c->name));
    }
}

void RemotePowerDialog::startRemoteAction(RemotePower::Action action, int delaySec, bool force) {
    const RemoteComputerInfo* cur = currentComputer();
    if (!cur || actionBusy_)
        return;
    const RemoteComputerInfo c = *cur;
    if (c.user.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("缺少账号"),
                                 QStringLiteral("「%1」还没有设置登录账号。\n"
                                                "请点铅笔图标修改，填写远程电脑的登录用户。")
                                     .arg(c.name));
        return;
    }

    // 后台做：SSH 连不上要等 8~15 秒、RPC 登录可能等网络超时，放界面线程会整个窗口卡住
    actionBusy_ = true;
    btnShutdown_->setEnabled(false);
    btnReboot_->setEnabled(false);
    btnAbort_->setEnabled(false);

    QPointer<RemotePowerDialog> self(this);
    QThread* th = QThread::create([self, c, action, delaySec, force]() {
        RemotePower rp;   // 线程内单独一份，不碰界面线程在用的 ping 进程和会话
        QString err;
        const bool connected = rp.connectSession(c, &err);
        bool ok = false;
        if (connected) {
            ok = rp.execute(c, action, delaySec, force, err);
            rp.disconnectSession();
        }
        if (!self)
            return;   // 窗口已销毁（程序退出），不再回传
        QMetaObject::invokeMethod(self.data(),
            [self, c, action, connected, ok, err, delaySec]() {
                if (self)
                    self->finishRemoteAction(c, action, connected, ok, err, delaySec);
            }, Qt::QueuedConnection);
    });
    connect(th, &QThread::finished, th, &QObject::deleteLater);
    th->start();
}

void RemotePowerDialog::finishRemoteAction(const RemoteComputerInfo& c, RemotePower::Action action,
                                           bool connected, bool ok, const QString& err, int delaySec) {
    actionBusy_ = false;
    applyCurrentToForm();   // 按当前有没有选中电脑恢复按钮可用状态

    if (!connected) {
        QMessageBox::warning(this, QStringLiteral("连接失败"),
                             QStringLiteral("无法与「%1」（%2）建立管理会话。\n\n原因：%3")
                                 .arg(c.name, c.host, err));
        return;
    }

    if (action == RemotePower::Abort) {
        if (ok)
            log(QStringLiteral("「%1」已取消关机。").arg(c.name));
        else
            log(QStringLiteral("「%1」取消关机失败：%2").arg(c.name, err));
        return;
    }

    const QString what = (action == RemotePower::Reboot) ? QStringLiteral("重启") : QStringLiteral("关机");
    if (!ok) {
        QMessageBox::warning(this, what + QStringLiteral("失败"), err);
        log(QStringLiteral("「%1」%2失败：%3").arg(c.name, what, err));
        return;
    }
    log(QStringLiteral("「%1」%2指令已下发（延迟 %3 秒）。")
            .arg(c.name, what, QString::number(delaySec)));
}

void RemotePowerDialog::onShutdown() {
    startRemoteAction(RemotePower::Shutdown, delaySpin_->value(), forceCheck_->isChecked());
}

void RemotePowerDialog::onReboot() {
    startRemoteAction(RemotePower::Reboot, delaySpin_->value(), forceCheck_->isChecked());
}

void RemotePowerDialog::onAbort() {
    // 取消关机也要先建立会话：RPC 通道每次操作都要现登录（窗口隐藏过就会话失效），
    // 不然会报“尚未登录远程账号”而取消不掉
    startRemoteAction(RemotePower::Abort, 0, false);
}

// ---------------- 显示 / 关闭 ----------------

void RemotePowerDialog::showEvent(QShowEvent* e) {
    QDialog::showEvent(e);
    statusTimer_->start();
    onPing();
}

void RemotePowerDialog::hideEvent(QHideEvent* e) {
    statusTimer_->stop();
    power_->disconnectSession();
    QDialog::hideEvent(e);
}

void RemotePowerDialog::done(int r) {
    QSettings st(AppSettings::org(), AppSettings::app());
    st.setValue(QLatin1String(kGeoKey), saveGeometry());
    QDialog::done(r);
}

void RemotePowerDialog::closeEvent(QCloseEvent* e) {
    QSettings st(AppSettings::org(), AppSettings::app());
    st.setValue(QLatin1String(kGeoKey), saveGeometry());
    QDialog::closeEvent(e);
}
