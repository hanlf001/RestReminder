#include "BackupDialog.h"
#include "kopiaapi.h"
#include "version.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QStackedWidget>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QProgressBar>
#include <QListWidget>
#include <QScrollBar>
#include <QAbstractButton>
#include <QFrame>
#include <QTimer>
#include <QEvent>
#include <QShowEvent>
#include <QMouseEvent>
#include <QFileDialog>
#include <QMessageBox>
#include <QInputDialog>
#include <QFontMetrics>
#include <QMenu>
#include <QAction>
#include <QPixmap>
#include <QCursor>
#include <QPainter>
#include <QSettings>
#include <QDir>
#include <QFileInfo>
#include <QDateTime>
#include <QApplication>
#include <QStyle>
#include <functional>
#include <memory>
#include "UiKit.h"

// 界面里列路径的地方都窄，完整路径塞不下；只留最后两段，靠 tooltip 看全路径
static QString shortSrcPath(const QString& p) {
    const QStringList parts = p.split(QLatin1Char('/'), QString::SkipEmptyParts);
    if (parts.size() <= 3)
        return p;
    return QStringLiteral("…/%1/%2").arg(parts.at(parts.size() - 2), parts.last());
}

static QString appValue(const QString& key) {
    QSettings st(AppSettings::org(), AppSettings::app());
    return st.value(key).toString();
}

static void saveAppValue(const QString& key, const QString& value) {
    QSettings st(AppSettings::org(), AppSettings::app());
    st.setValue(key, value);
}

static const QString kKeyHost = QStringLiteral("host");
static const QString kKeyUser = QStringLiteral("user");
static const QString kKeyPath = QStringLiteral("path");

// ---------------------------------------------------------------- 小部件

// 卡片、按钮、页头、胶囊、省略号标签、侧栏导航按钮
// 都用全程序共用的那套（UiKit）
using Ui::ElideLabel;
using Ui::NavButton;
using Ui::makeBtn;
using Ui::makeIconBtn;
using Ui::makePill;
using Ui::newCard;
using Ui::newPageHeader;
using Ui::pixelFont;
using Ui::setFullText;
using Ui::setPill;


// 勾选框：18×18 蓝色圆角，勾上画白勾（对齐 QML 客户端）。对勾用线段画，不依赖字体里有没有 ✓
class TickBox : public QAbstractButton {
public:
    explicit TickBox(QWidget* parent = nullptr)
        : QAbstractButton(parent) {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFixedSize(18, 18);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const bool on = isChecked();
        p.setPen(QPen(QColor(on ? "#2b6ef2" : "#c9d4e3"), 1));
        p.setBrush(QColor(on ? "#2b6ef2" : "#ffffff"));
        p.drawRoundedRect(QRectF(0.5, 0.5, 17, 17), 4, 4);
        if (!on) return;
        QPen check(QColor(QStringLiteral("#ffffff")), 1.8);
        check.setCapStyle(Qt::RoundCap);
        check.setJoinStyle(Qt::RoundJoin);
        p.setPen(check);
        p.drawLine(QPointF(5, 9.5), QPointF(7.8, 12.2));
        p.drawLine(QPointF(7.8, 12.2), QPointF(13, 5.8));
    }
};

// 一整行都能点的列表行（勾选对话框、浏览对话框共用）。底色和悬停色由 objectName 对应的 QSS 决定
class PickRow : public QFrame {
public:
    explicit PickRow(const char* objectName, QWidget* parent = nullptr)
        : QFrame(parent) {
        setObjectName(QString::fromLatin1(objectName));
        setProperty("hoverable", true);
        setCursor(Qt::PointingHandCursor);
    }
    std::function<void()> onClick;
    std::function<void()> onDouble;

protected:
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton) m_pressed = true;
        QFrame::mousePressEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (m_pressed && e->button() == Qt::LeftButton && rect().contains(e->pos()) && onClick) onClick();
        m_pressed = false;
        QFrame::mouseReleaseEvent(e);
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton) {
            m_pressed = false;
            if (onDouble) onDouble();
        }
        QFrame::mouseDoubleClickEvent(e);
    }

private:
    bool m_pressed = false;
};

// 勾选对话框里“单击切换、双击进入”的待办：单击先等一小会儿，期间来了双击就取消这次切换
struct PickClickState {
    QString pendRel;
    bool pendDir = false;
    bool pendWant = false;
};

// ---------------------------------------------------------------- 小工具

// 给卡片（连同它里面的子控件）装上悬停监听
static void trackHover(QWidget* card, QObject* filter) {
    card->installEventFilter(filter);
    for (QWidget* c : card->findChildren<QWidget*>()) c->installEventFilter(filter);
}

// ---------------------------------------------------------------- 主窗口

BackupDialog::BackupDialog(QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("备份与恢复"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    // 标题栏补全三键：最小化 / 最大化（点开后自动变还原）/ 关闭；
    // 同时让窗口四边可拖拽缩放、双击标题栏可最大化，都是系统原生行为
    setWindowFlag(Qt::WindowMinimizeButtonHint, true);
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    // 最小宽度按「左栏 400 + 右栏卡头五个按钮不换行、标题还留得下」倒推，再窄按钮会挤成一团
    setMinimumSize(1180, 640);
    resize(1300, 800);
    Ui::keepOnScreen(this);

    api = new KopiaApi(this);

    applyTheme();

    QHBoxLayout* root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    root->addWidget(buildSidebar());

    m_content = new QWidget(this);
    m_content->setObjectName(QStringLiteral("content"));
    m_content->installEventFilter(this);
    QVBoxLayout* cv = new QVBoxLayout(m_content);
    cv->setContentsMargins(26, 24, 26, 12);
    cv->setSpacing(16);

    stack = new QStackedWidget(m_content);
    stack->addWidget(buildBackupPage());    // 0 快照
    stack->addWidget(buildPolicyPage());    // 1 策略
    stack->addWidget(buildTasksPage());     // 2 任务
    cv->addWidget(stack, 1);
    root->addWidget(m_content, 1);

    // 浮层（对齐 QML 的“处理中…”胶囊和底部提示条）：盖在内容区上，鼠标事件直接穿透
    m_overlay = new QWidget(m_content);
    m_overlay->setAttribute(Qt::WA_TransparentForMouseEvents);
    QVBoxLayout* ov = new QVBoxLayout(m_overlay);
    ov->setContentsMargins(16, 16, 16, 26);
    QHBoxLayout* ovTop = new QHBoxLayout;
    ovTop->addStretch(1);
    m_busy = new QFrame(m_overlay);
    m_busy->setObjectName(QStringLiteral("busy"));
    m_busy->setFixedHeight(30);
    QHBoxLayout* bl = new QHBoxLayout(m_busy);
    bl->setContentsMargins(12, 0, 12, 0);
    bl->setSpacing(7);
    QProgressBar* spin = new QProgressBar(m_busy);
    spin->setObjectName(QStringLiteral("busyBar"));
    spin->setRange(0, 0);
    spin->setTextVisible(false);
    spin->setFixedSize(28, 4);
    QLabel* busyText = new QLabel(QStringLiteral("处理中…"), m_busy);
    busyText->setObjectName(QStringLiteral("busyText"));
    bl->addWidget(spin);
    bl->addWidget(busyText);
    m_busy->hide();
    ovTop->addWidget(m_busy);
    ov->addLayout(ovTop);
    ov->addStretch(1);

    m_toast = new QLabel(m_overlay);
    m_toast->setObjectName(QStringLiteral("toast"));
    m_toast->setTextFormat(Qt::RichText);
    m_toast->setWordWrap(true);
    m_toast->setMaximumWidth(660);
    m_toast->hide();
    ov->addWidget(m_toast, 0, Qt::AlignHCenter);

    m_toastTimer = new QTimer(this);
    m_toastTimer->setSingleShot(true);
    connect(m_toastTimer, &QTimer::timeout, m_toast, &QWidget::hide);

    wireApi();

    // 上次恢复到的文件夹，下次直接从这里开始
    m_lastRestoreDir = appValue(QStringLiteral("backupLastRestoreDir"));

    updateSidebar();

    api->boot();   // 拉起 kopia server（127.0.0.1 随机端口）

    // 窗口关掉 5 分钟后如果还没在备份 / 恢复，就把 kopia 服务停掉（常驻要吃 50 多 MB）；
    // 下次打开窗口 showEvent 里 api->boot() 会重新拉起来
    m_serverIdleTimer = new QTimer(this);
    m_serverIdleTimer->setSingleShot(true);
    m_serverIdleTimer->setInterval(5 * 60 * 1000);
    connect(m_serverIdleTimer, &QTimer::timeout, this, [this]() {
        if (!isVisible() && api && !api->busy())
            api->stopServer();
    });

    // 快照页 6 秒自动刷新一次源列表（对齐 QML 客户端）
    QTimer* autoRefresh = new QTimer(this);
    autoRefresh->setInterval(6000);
    connect(autoRefresh, &QTimer::timeout, this, [this]() {
        if (api->connected() && stack->currentIndex() == 0 && isVisible())
            api->refreshSources();
    });
    autoRefresh->start();
}

BackupDialog::~BackupDialog() = default;

bool BackupDialog::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_content) {
        if (event->type() == QEvent::Resize)
            m_overlay->setGeometry(m_content->rect());
        return false;
    }

    // 鼠标在卡片和它的子控件之间进出后，按坐标重新判断是否真的悬停着
    if (event->type() == QEvent::Enter || event->type() == QEvent::Leave) {
        QWidget* w = qobject_cast<QWidget*>(watched);
        QWidget* card = nullptr;
        while (w) {
            if (w->property("hoverable").toBool()) { card = w; break; }
            w = w->parentWidget();
        }
        if (card) {
            QTimer::singleShot(0, card, [card]() {
                const bool on = card->rect().contains(card->mapFromGlobal(QCursor::pos()));
                if (card->property("hover").toBool() == on) return;
                card->setProperty("hover", on);
                card->style()->unpolish(card);
                card->style()->polish(card);
            });
        }
    }
    return false;
}

void BackupDialog::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    if (m_serverIdleTimer)
        m_serverIdleTimer->stop();
    if (api)
        api->boot();   // 之前闲置被停掉的话在这里重新拉起
    positionOverlays();
}

void BackupDialog::hideEvent(QHideEvent* event) {
    QDialog::hideEvent(event);
    if (m_serverIdleTimer && !m_serverIdleTimer->isActive())
        m_serverIdleTimer->start();
}

// 浮层要盖在内容区正上方，且永远压在页面之上
void BackupDialog::positionOverlays() {
    if (!m_overlay || !m_content) return;
    m_overlay->setGeometry(m_content->rect());
    m_overlay->raise();
}

// ---------------------------------------------------------------- 主题
// 这里只写带 objectName 的专属规则（卡片、进度卡、侧栏状态卡、浮层）；
// 按钮 / 输入框 / 列表 / 胶囊 / 导航这些通用样式在 UiKit 里，和设置、密码库共用一套
void BackupDialog::applyTheme() {
    Ui::applyLight(this, QStringLiteral(R"QSS(
QWidget#overlay { background:transparent; }
QLabel#connectTitle { font-size:21px; font-weight:bold; }
QLabel#passWarn { font-size:11px; }
QLabel#connError { font-size:12px; color:#c94a37; }
QLabel#polPath { font-size:15px; font-weight:bold; }
QLabel#polValue { font-size:15px; font-weight:bold; color:#2b6ef2;
                  background:#f7f9fd; border:1px solid #dbe3ee; border-radius:7px; }
QLabel#busyText { color:#ffffff; font-size:13px; }
QLabel#toast { background:#1b2b45; color:#ffffff; border-radius:20px;
               padding:9px 18px; font-size:13px; }
QLabel#toast[bad="true"] { background:#3a2220; }
QFrame#connectCard { background:#ffffff; border:1px solid #e4eaf3; border-radius:16px; }
QFrame#srcCard { background:transparent; border:1px solid transparent; border-radius:9px; }
QFrame#srcCard[hover="true"] { background:#f6f9fe; }
QFrame#srcCard[selected="true"] { background:#eaf1fe; border:1px solid #c5dafc; }
QFrame#snapCard { background:#fafbfd; border:1px solid #eef2f8; border-radius:9px; }
QFrame#taskCard { background:#fafbfd; border:1px solid #eef2f8; border-radius:10px; }
QFrame#ruleRow { background:#ffffff; border:1px solid #eef2f8; border-radius:6px; }
QFrame#browseRow { background:transparent; border:1px solid transparent; border-radius:7px; }
QFrame#browseRow[hover="true"] { background:#eef4ff; }
QFrame#pickRow { background:transparent; border:1px solid transparent; border-radius:7px; }
QFrame#pickRow[hover="true"] { background:#eef4ff; }
QFrame#pickRow[blocked="true"] { background:#f4f6fa; }
QFrame#pickRow[blocked="true"] QLabel#pickName { color:#a8b4c4; }
QFrame#statusCard { background:#16233a; border:none; border-radius:9px; }
QFrame#bakCard { background:#f3fbf7; border:1px solid #d6f0e4; border-radius:9px; }
QFrame#bakCard[running="true"] { background:#eef4ff; border:1px solid #cfe0fd; }
QLabel#bakKind { font-size:11px; font-weight:bold; color:#12b981; }
QFrame#bakCard[running="true"] QLabel#bakKind { color:#2b6ef2; }
QFrame#rstCard { background:#f7f9fc; border:1px solid #e6ecf6; border-radius:9px; }
QFrame#rstCard[running="true"] { background:#fff6e8; border:1px solid #f5d9a8; }
QLabel#rstKind { font-size:11px; font-weight:bold; color:#41506a; }
QFrame#rstCard[running="true"] QLabel#rstKind { color:#b8791a; }
QLabel#bakText, QLabel#rstText { font-size:12px; color:#41506a; }
QFrame#verdictBox { border-radius:9px; }
QFrame#verdictBox[tone="blue"]  { background:#eef4ff; border:1px solid #cfe0fd; }
QFrame#verdictBox[tone="amber"] { background:#fff6e8; border:1px solid #f5d9a8; }
QFrame#verdictBox[tone="green"] { background:#f3fbf7; border:1px solid #d6f0e4; }
QFrame#verdictBox QLabel { font-size:13px; font-weight:bold; }
QFrame#verdictBox[tone="blue"] QLabel  { color:#2b6ef2; }
QFrame#verdictBox[tone="amber"] QLabel { color:#b8791a; }
QFrame#verdictBox[tone="green"] QLabel { color:#0e9c6e; }
QFrame#busy { background:#2b6ef2; border:none; border-radius:15px; }
QProgressBar#busyBar { background:rgba(255,255,255,70); border:none; border-radius:2px; }
QProgressBar#busyBar::chunk { background:#ffffff; border-radius:2px; }
QLabel#sideTitle { color:#ffffff; font-size:15px; font-weight:bold; }
QLabel#sideSub { color:#66799a; font-size:11px; }
QLabel#sideState { color:#dbe4f0; font-size:12px; }
QLabel#sidePath { color:#66799a; font-size:11px; }
QLabel#sideVer { color:#3f4f68; font-size:10px; }
QPushButton#sideBtn { background:transparent; border:1px solid transparent; border-radius:7px;
                      min-height:36px; color:#9fb0c8; }
QPushButton#sideBtn:hover { background:#eef3fd; }
QPushButton#sortBtn { background:transparent; border:1px solid #dfe7f2; border-radius:5px;
                      padding:0; min-height:0; min-width:0; font-size:11px; color:#41506a; }
QPushButton#sortBtn:hover { background:#e6eefc; }
QPushButton#sortBtn:disabled { color:#c9d3e0; border-color:#eef2f8; background:transparent; }
QListWidget#srcList::item { margin:0 0 2px 0; }
QListWidget#snapList::item { margin:0 0 6px 0; }
QListWidget#taskList::item { margin:0 0 8px 0; }
QListWidget#ruleList::item { margin:0 0 3px 0; }
QListWidget#pickList::item { margin:0 0 3px 0; }
QListWidget#browseList::item { margin:0 0 4px 0; }
)QSS"));
}

// ---------------------------------------------------------------- 侧栏

QWidget* BackupDialog::buildSidebar() {
    QFrame* side = new QFrame(this);
    side->setObjectName(QStringLiteral("side"));
    side->setFixedWidth(232);

    QVBoxLayout* v = new QVBoxLayout(side);
    v->setContentsMargins(18, 18, 18, 14);
    v->setSpacing(0);

    // 品牌行
    QHBoxLayout* head = new QHBoxLayout;
    head->setSpacing(10);
    QLabel* logo = new QLabel(side);
    logo->setFixedSize(38, 38);
    QPixmap pm(QStringLiteral(":/RestReminder/Resources/backup-logo.png"));
    if (!pm.isNull())
        logo->setPixmap(Ui::fitPixmap(pm, QSize(38, 38)));
    head->addWidget(logo);

    QVBoxLayout* tcol = new QVBoxLayout;
    tcol->setSpacing(1);
    QLabel* t1 = new QLabel(QStringLiteral("备份与恢复"), side);
    t1->setObjectName(QStringLiteral("sideTitle"));
    QLabel* t2 = new QLabel(QStringLiteral("增量快照 · 本地仓库"), side);
    t2->setObjectName(QStringLiteral("sideSub"));
    tcol->addWidget(t1);
    tcol->addWidget(t2);
    head->addLayout(tcol, 1);
    v->addLayout(head);

    v->addSpacing(26);

    // 导航：快照 / 策略 / 任务（对齐 QML 客户端）
    const QStringList names = QStringList()
        << QStringLiteral("快照") << QStringLiteral("策略") << QStringLiteral("任务");
    for (int i = 0; i < names.size(); ++i) {
        if (i > 0) v->addSpacing(4);
        NavButton* b = new NavButton(names.at(i), side);
        b->setFixedHeight(42);
        connect(b, &QPushButton::clicked, this, [this, i]() { switchPage(i); });
        v->addWidget(b);
        navButtons.append(b);
    }
    navButtons.at(0)->setChecked(true);

    v->addStretch(1);

    // 状态卡
    QFrame* sc = new QFrame(side);
    sc->setObjectName(QStringLiteral("statusCard"));
    sc->setFixedHeight(78);
    QVBoxLayout* sv = new QVBoxLayout(sc);
    sv->setContentsMargins(11, 11, 11, 11);
    sv->setSpacing(4);

    QHBoxLayout* sr = new QHBoxLayout;
    sr->setSpacing(7);
    repoDot = new QWidget(sc);
    repoDot->setFixedSize(7, 7);
    repoDot->setStyleSheet(QStringLiteral("background:#8494a8;border-radius:3px;"));
    repoStateLabel = new QLabel(QStringLiteral("未连接仓库"), sc);
    repoStateLabel->setObjectName(QStringLiteral("sideState"));
    sr->addWidget(repoDot);
    sr->addWidget(repoStateLabel, 1);
    sv->addLayout(sr);

    repoPathLabel = new ElideLabel(Qt::ElideMiddle, sc);
    repoPathLabel->setObjectName(QStringLiteral("sidePath"));
    repoPathLabel->setFixedHeight(16);
    sv->addWidget(repoPathLabel);
    v->addWidget(sc);

    v->addSpacing(10);

    disconnectBtn = makeBtn(QStringLiteral("断开连接"), side);
    disconnectBtn->setObjectName(QStringLiteral("sideBtn"));
    disconnectBtn->setFixedHeight(38);
    connect(disconnectBtn, &QPushButton::clicked, this, [this]() {
        api->disconnectRepository();
        setStatusText(QStringLiteral("正在断开仓库…"));
    });
    v->addWidget(disconnectBtn);

    v->addSpacing(8);

    QLabel* ver = new QLabel(QStringLiteral("v" APP_VERSION_STR), side);
    ver->setObjectName(QStringLiteral("sideVer"));
    ver->setAlignment(Qt::AlignCenter);
    v->addWidget(ver);

    return side;
}

// ---------------------------------------------------------------- 连接卡

QWidget* BackupDialog::buildConnectCard() {
    QVBoxLayout* body = nullptr;
    QFrame* card = newCard(this, &body, "connectCard", 34, 0);
    body->setContentsMargins(34, 28, 34, 28);

    QLabel* t = new QLabel(QStringLiteral("连接备份仓库"), card);
    t->setObjectName(QStringLiteral("connectTitle"));
    body->addWidget(t);
    body->addSpacing(6);

    QLabel* sub = new QLabel(
                QStringLiteral("仓库是存放备份数据的文件夹。第一次使用请新建仓库；以后在新电脑上输入同一路径和密码即可连回。"), card);
    sub->setObjectName(QStringLiteral("introText"));
    sub->setWordWrap(true);
    body->addWidget(sub);

    body->addSpacing(22);

    QLabel* l1 = new QLabel(QStringLiteral("仓库位置"), card);
    l1->setObjectName(QStringLiteral("formLabel"));
    body->addWidget(l1);
    body->addSpacing(6);

    QHBoxLayout* row1 = new QHBoxLayout;
    row1->setSpacing(8);
    repoEdit = new QLineEdit(card);
    repoEdit->setPlaceholderText(QStringLiteral("例如 \\\\台式机\\Backup\\kopia 或 D:\\备份\\kopia"));
    const QString lastRepo = appValue(QStringLiteral("backupRepoPath"));
    if (!lastRepo.isEmpty()) repoEdit->setText(lastRepo);
    QPushButton* browseBtn = makeIconBtn(QStringLiteral("folder"),
        QStringLiteral("选一个文件夹作为仓库位置，网络共享也能选"), card);
    row1->addWidget(repoEdit, 1);
    row1->addWidget(browseBtn);
    body->addLayout(row1);

    connect(browseBtn, &QPushButton::clicked, this, [this]() {
        QString start = appValue(QStringLiteral("backupRepoDir"));
        if (start.isEmpty() || !QDir(start).exists()) start = QDir::homePath();
        const QString dir = QFileDialog::getExistingDirectory(
                    this, QStringLiteral("选择仓库所在的文件夹"), start);
        if (dir.isEmpty()) return;
        repoEdit->setText(QDir::toNativeSeparators(dir));
        saveAppValue(QStringLiteral("backupRepoDir"), dir);
    });

    body->addSpacing(16);

    QLabel* l2 = new QLabel(QStringLiteral("密码（至少 4 位，记住它，丢了数据找不回来）"), card);
    l2->setObjectName(QStringLiteral("formLabel"));
    body->addWidget(l2);
    body->addSpacing(6);

    passEdit = new QLineEdit(card);
    passEdit->setEchoMode(QLineEdit::Password);
    passEdit->setPlaceholderText(QStringLiteral("用于加密备份数据，务必牢记"));
    body->addWidget(passEdit);

    body->addSpacing(12);

    QLabel* l3 = new QLabel(QStringLiteral("确认密码"), card);
    l3->setObjectName(QStringLiteral("formLabel"));
    body->addWidget(l3);
    body->addSpacing(6);

    pass2Edit = new QLineEdit(card);
    pass2Edit->setEchoMode(QLineEdit::Password);
    pass2Edit->setPlaceholderText(QStringLiteral("再输入一次"));
    body->addWidget(pass2Edit);

    body->addSpacing(8);

    passWarn = new QLabel(card);
    passWarn->setObjectName(QStringLiteral("passWarn"));
    passWarn->setWordWrap(true);
    passWarn->hide();
    body->addWidget(passWarn);

    auto refreshWarn = [this]() {
        const QString p1 = passEdit->text();
        const QString p2 = pass2Edit->text();
        if (p1.isEmpty()) { passWarn->hide(); return; }
        passWarn->show();
        if (p1.length() < 4) {
            passWarn->setText(QStringLiteral("⚠ 密码只保存在本机配置里，仓库中不存密码。密码丢失后数据无法恢复。"
                                             "（当前 %1 位，至少 4 位）").arg(p1.length()));
            passWarn->setStyleSheet(QStringLiteral("color:#c94a37; font-size:11px;"));
        } else if (!p2.isEmpty() && p1 != p2) {
            passWarn->setText(QStringLiteral("⚠ 两次输入的密码不一致，请重新确认。"));
            passWarn->setStyleSheet(QStringLiteral("color:#c94a37; font-size:11px;"));
        } else {
            passWarn->setText(QStringLiteral("密码只保存在本机配置里，仓库中不存密码。密码丢失后数据无法恢复。"));
            passWarn->setStyleSheet(QStringLiteral("color:#8494a8; font-size:11px;"));
        }
    };
    connect(passEdit, &QLineEdit::textChanged, this, refreshWarn);
    connect(pass2Edit, &QLineEdit::textChanged, this, refreshWarn);

    body->addSpacing(20);

    QHBoxLayout* btns = new QHBoxLayout;
    btns->setSpacing(10);
    repoCreateBtn = makeBtn(QStringLiteral("新建仓库"), card, "primary");
    repoConnectBtn = makeBtn(QStringLiteral("连接已有仓库"), card);
    repoConnectBtn->setDefault(true);
    connectStatusLabel = new QLabel(card);
    connectStatusLabel->setObjectName(QStringLiteral("pageSub"));
    btns->addWidget(repoCreateBtn);
    btns->addWidget(repoConnectBtn);
    btns->addStretch(1);
    btns->addWidget(connectStatusLabel);
    body->addLayout(btns);

    body->addSpacing(10);

    connError = new QLabel(card);
    connError->setObjectName(QStringLiteral("connError"));
    connError->setWordWrap(true);
    connError->hide();
    body->addWidget(connError);

    body->addSpacing(18);

    QFrame* sep = new QFrame(card);
    sep->setObjectName(QStringLiteral("sep"));
    sep->setFixedHeight(1);
    body->addWidget(sep);

    body->addSpacing(14);

    QLabel* tip = new QLabel(
                QStringLiteral("提示：仓库可以放在台式机的共享目录（如 \\\\台式机\\Backup\\kopia），也可以放在移动硬盘。Kopia 会自动去重和压缩，多留几份历史几乎不额外占空间。"), card);
    tip->setObjectName(QStringLiteral("hint"));
    tip->setWordWrap(true);
    body->addWidget(tip);

    connect(repoEdit, &QLineEdit::returnPressed, repoConnectBtn, &QPushButton::click);
    connect(passEdit, &QLineEdit::returnPressed, repoConnectBtn, &QPushButton::click);
    connect(pass2Edit, &QLineEdit::returnPressed, repoConnectBtn, &QPushButton::click);

    connect(repoConnectBtn, &QPushButton::clicked, this, [this]() {
        const QString path = repoEdit->text().trimmed();
        const QString pass = passEdit->text();
        if (path.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("提示"),
                                     QStringLiteral("请先填写仓库位置，或点“浏览…”选一个文件夹。"));
            return;
        }
        if (pass.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("提示"),
                                     QStringLiteral("请输入仓库密码。"));
            return;
        }
        connError->hide();
        api->connectRepository(path, pass);
        passEdit->clear();
        pass2Edit->clear();
    });

    connect(repoCreateBtn, &QPushButton::clicked, this, [this]() {
        const QString path = repoEdit->text().trimmed();
        const QString pass = passEdit->text();
        if (path.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("提示"),
                                     QStringLiteral("请先填写仓库位置，或点“浏览…”选一个文件夹。"));
            return;
        }
        if (pass.length() < 4) {
            QMessageBox::information(this, QStringLiteral("提示"),
                                     QStringLiteral("密码至少 4 位（现在只有 %1 位）。").arg(pass.length()));
            return;
        }
        if (pass != pass2Edit->text()) {
            QMessageBox::information(this, QStringLiteral("提示"),
                                     QStringLiteral("两次输入的密码不一致，请重新确认。"));
            return;
        }
        connError->hide();
        api->createRepository(path, pass);
        passEdit->clear();
        pass2Edit->clear();
    });

    return card;
}

// ---------------------------------------------------------------- 快照页

// 左边挑要备份的目录（固定 400px 卡），右边看这个目录的快照并直接恢复，
// 动作按钮都收进右侧卡片头部 —— 对齐 qml-ui 的 SourcesPage
QWidget* BackupDialog::buildBackupPage() {
    QWidget* page = new QWidget(this);
    QVBoxLayout* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(16);

    // ---- 未连接：连接卡在内容区里居中
    connectHost = new QWidget(page);
    connectCard = buildConnectCard();
    connectCard->setFixedWidth(640);
    QHBoxLayout* wrap = new QHBoxLayout(connectHost);
    wrap->setContentsMargins(0, 0, 0, 0);
    wrap->addStretch(1);
    wrap->addWidget(connectCard, 0, Qt::AlignVCenter);
    wrap->addStretch(1);
    v->addWidget(connectHost, 1);

    // ---- 已连接：页头 + 两栏
    colsWidget = new QWidget(page);
    QVBoxLayout* wv = new QVBoxLayout(colsWidget);
    wv->setContentsMargins(0, 0, 0, 0);
    wv->setSpacing(16);

    QHBoxLayout* head = new QHBoxLayout;
    head->setSpacing(12);
    head->addWidget(newPageHeader(colsWidget, QStringLiteral("快照"),
                                  QStringLiteral("选中左侧目录后点「立即快照」；没有改动的文件不会重复上传")), 1);
    addBtn = makeIconBtn(QStringLiteral("folder-plus"), QStringLiteral("添加要备份的文件夹"), colsWidget);
    connect(addBtn, &QPushButton::clicked, this, [this]() {
        const QString dir = QFileDialog::getExistingDirectory(
            this, QStringLiteral("选择要备份的文件夹"),
            appValue(QStringLiteral("backupAddDir")));
        if (dir.isEmpty()) return;
        saveAppValue(QStringLiteral("backupAddDir"), dir);
        api->addSource(QDir::fromNativeSeparators(dir));
        setStatusText(QStringLiteral("已添加备份源：%1").arg(dir));
    });
    refreshBtn = makeIconBtn(QStringLiteral("refresh"), QStringLiteral("重新读取备份源和快照列表"), colsWidget);
    connect(refreshBtn, &QPushButton::clicked, this, [this]() {
        api->refreshAll();
        setStatusText(QStringLiteral("正在刷新列表…"));
    });
    head->addWidget(addBtn);
    head->addWidget(refreshBtn);
    wv->addLayout(head);

    QHBoxLayout* cols = new QHBoxLayout;
    cols->setSpacing(16);

    // 左：备份源（固定 400px）
    QVBoxLayout* lbody = nullptr;
    QFrame* lcard = newCard(colsWidget, &lbody, "card", 6, 0);
    lcard->setFixedWidth(400);
    srcList = new QListWidget(lcard);
    srcList->setObjectName(QStringLiteral("srcList"));
    srcList->setSelectionMode(QAbstractItemView::SingleSelection);
    srcList->setFocusPolicy(Qt::NoFocus);
    srcList->setContextMenuPolicy(Qt::CustomContextMenu);
    lbody->addWidget(srcList, 1);

    srcEmptyHint = new QLabel(
                QStringLiteral("还没有备份目录\n点右上角「添加文件夹」选一个目录"), lcard);
    srcEmptyHint->setObjectName(QStringLiteral("bodyText"));
    srcEmptyHint->setAlignment(Qt::AlignCenter);
    srcEmptyHint->setWordWrap(true);
    lbody->addWidget(srcEmptyHint);
    cols->addWidget(lcard);

    // 右：快照与恢复（自适应）
    QVBoxLayout* rbody = nullptr;
    QFrame* rcard = newCard(colsWidget, &rbody, "card", 16, 12);
    rbody->setContentsMargins(16, 14, 16, 16);

    // 卡头：路径 + N 个历史快照 + 一排动作
    QHBoxLayout* rhead = new QHBoxLayout;
    rhead->setSpacing(8);
    // 标题列留一个最小宽度：窗口再窄也先省略路径，别把“N 个历史快照”挤成“2 个历史…”
    QWidget* titleBox = new QWidget(rcard);
    titleBox->setMinimumWidth(110);
    QVBoxLayout* rleft = new QVBoxLayout(titleBox);
    rleft->setContentsMargins(0, 0, 0, 0);
    rleft->setSpacing(2);
    snapTitle = new ElideLabel(Qt::ElideMiddle, titleBox);
    snapTitle->setObjectName(QStringLiteral("snapTitle"));
    snapTitle->setFont(pixelFont(snapTitle, 14, true));
    snapSub = new ElideLabel(Qt::ElideRight, titleBox);
    snapSub->setObjectName(QStringLiteral("cardSub"));
    rleft->addWidget(snapTitle);
    rleft->addWidget(snapSub);
    rhead->addWidget(titleBox, 1);

    checkBtn = makeIconBtn(QStringLiteral("sync"), QStringLiteral("检查变化：扫描本地有没有比上次备份更新的文件"), rcard, "ghost", "sm");
    rulesBtn = makeIconBtn(QStringLiteral("funnel"), QStringLiteral("排除规则…"), rcard, "ghost", "sm");
    renameBtn = makeIconBtn(QStringLiteral("pencil"), QStringLiteral("改路径"), rcard, "ghost", "sm");
    delSrcBtn = makeIconBtn(QStringLiteral("x"), QStringLiteral("移除这个备份目录"), rcard, "danger", "sm");
    snapNowBtn = makeIconBtn(QStringLiteral("camera"), QStringLiteral("立即快照：现在就备份一次"), rcard, "primary", "sm");
    rhead->addWidget(checkBtn);
    rhead->addWidget(rulesBtn);
    rhead->addWidget(renameBtn);
    rhead->addWidget(delSrcBtn);
    rhead->addWidget(snapNowBtn);
    rbody->addLayout(rhead);

    // 备份进度卡：运行时蓝色，完成后绿色，留着显示上次结果
    bakCard = new QFrame(rcard);
    bakCard->setObjectName(QStringLiteral("bakCard"));
    bakCard->setFixedHeight(46);
    QVBoxLayout* bakv = new QVBoxLayout(bakCard);
    bakv->setContentsMargins(12, 9, 12, 9);
    bakv->setSpacing(5);
    QHBoxLayout* bakRow = new QHBoxLayout;
    bakRow->setSpacing(8);
    bakKind = new QLabel(bakCard);
    bakKind->setObjectName(QStringLiteral("bakKind"));
    bakText = new ElideLabel(Qt::ElideRight, bakCard);
    bakText->setObjectName(QStringLiteral("bakText"));
    bakRow->addWidget(bakKind);
    bakRow->addWidget(bakText, 1);
    bakv->addLayout(bakRow);
    bakBar = new QProgressBar(bakCard);
    bakBar->setRange(0, 0);
    bakBar->setTextVisible(false);
    bakBar->setFixedHeight(3);
    bakv->addWidget(bakBar);
    bakCard->hide();
    rbody->addWidget(bakCard);

    QFrame* sep = new QFrame(rcard);
    sep->setObjectName(QStringLiteral("sep"));
    sep->setFixedHeight(1);
    rbody->addWidget(sep);

    // 恢复进度卡：运行时琥珀色
    rstCard = new QFrame(rcard);
    rstCard->setObjectName(QStringLiteral("rstCard"));
    rstCard->setFixedHeight(46);
    QVBoxLayout* rstv = new QVBoxLayout(rstCard);
    rstv->setContentsMargins(12, 9, 12, 9);
    rstv->setSpacing(5);
    QHBoxLayout* rstRow = new QHBoxLayout;
    rstRow->setSpacing(8);
    rstKind = new QLabel(rstCard);
    rstKind->setObjectName(QStringLiteral("rstKind"));
    rstText = new ElideLabel(Qt::ElideRight, rstCard);
    rstText->setObjectName(QStringLiteral("rstText"));
    rstRow->addWidget(rstKind);
    rstRow->addWidget(rstText, 1);
    rstv->addLayout(rstRow);
    rstBar = new QProgressBar(rstCard);
    rstBar->setRange(0, 0);
    rstBar->setTextVisible(false);
    rstBar->setFixedHeight(3);
    rstv->addWidget(rstBar);
    rstCard->hide();
    rbody->addWidget(rstCard);

    snapList = new QListWidget(rcard);
    snapList->setObjectName(QStringLiteral("snapList"));
    snapList->setSelectionMode(QAbstractItemView::SingleSelection);
    snapList->setFocusPolicy(Qt::NoFocus);
    snapList->setContextMenuPolicy(Qt::CustomContextMenu);
    rbody->addWidget(snapList, 1);

    snapEmptyHint = new QLabel(
                QStringLiteral("这个目录还没有快照\n点上方「立即快照」开始第一次备份"), rcard);
    snapEmptyHint->setObjectName(QStringLiteral("bodyText"));
    snapEmptyHint->setAlignment(Qt::AlignCenter);
    snapEmptyHint->setWordWrap(true);
    rbody->addWidget(snapEmptyHint);
    cols->addWidget(rcard, 1);

    wv->addLayout(cols, 1);
    v->addWidget(colsWidget, 1);

    // ---- 交互
    connect(srcList, &QListWidget::itemSelectionChanged, this, [this]() {
        if (m_updatingTable) return;
        refreshSourceSelection();
        QString h, u, p;
        if (!currentSource(&h, &u, &p)) { updateButtons(); return; }
        if (api->selectedPath() != p)
            api->selectSource(h, u, p);      // 内部会顺带加载这条源的快照
        updateButtons();
    });

    connect(srcList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QListWidgetItem* it = srcList->itemAt(pos);
        if (!it) return;
        srcList->setCurrentRow(srcList->row(it));
        QString h, u, p;
        if (!currentSource(&h, &u, &p)) return;

        const int row = srcList->currentRow();
        const int last = srcList->count() - 1;

        QMenu menu(this);
        QAction* aMoveUp = menu.addAction(QStringLiteral("上移一位"));
        QAction* aMoveDown = menu.addAction(QStringLiteral("下移一位"));
        menu.addSeparator();
        QAction* aMoveTop = menu.addAction(QStringLiteral("移到最上面（置顶）"));
        QAction* aMoveBottom = menu.addAction(QStringLiteral("移到最下面（置底）"));
        aMoveUp->setEnabled(row > 0);
        aMoveTop->setEnabled(row > 0);
        aMoveDown->setEnabled(row < last);
        aMoveBottom->setEnabled(row < last);
        menu.addSeparator();
        QAction* aSnap = menu.addAction(QStringLiteral("立即快照"));
        QAction* aCheck = menu.addAction(QStringLiteral("检查变化"));
        QAction* aRules = menu.addAction(QStringLiteral("排除规则…"));
        QAction* aPick = menu.addAction(QStringLiteral("勾选要备份的子目录…"));
        menu.addSeparator();
        QAction* aRemove = menu.addAction(QStringLiteral("移除这个备份目录"));

        QAction* chosen = menu.exec(srcList->viewport()->mapToGlobal(pos));
        if (!chosen) return;
        if (chosen == aMoveUp) api->moveSource(p, 0);
        else if (chosen == aMoveDown) api->moveSource(p, 1);
        else if (chosen == aMoveTop) api->moveSource(p, 2);
        else if (chosen == aMoveBottom) api->moveSource(p, 3);
        else if (chosen == aSnap) snapNowBtn->click();
        else if (chosen == aCheck) openCheckDialog();
        else if (chosen == aRules) openRulesDialog();
        else if (chosen == aPick) openLocalPicker();
        else if (chosen == aRemove) delSrcBtn->click();
    });

    connect(snapList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QListWidgetItem* it = snapList->itemAt(pos);
        if (!it) return;
        snapList->setCurrentRow(snapList->row(it));
        QMenu menu(this);
        QAction* aAll = menu.addAction(QStringLiteral("恢复整个快照…"));
        QAction* aPart = menu.addAction(QStringLiteral("浏览并恢复部分文件…"));
        menu.addSeparator();
        QAction* aDel = menu.addAction(QStringLiteral("删除这条快照"));
        QAction* chosen = menu.exec(snapList->viewport()->mapToGlobal(pos));
        if (!chosen) return;
        if (chosen == aAll) restoreWhole(currentSnapshotRootId());
        else if (chosen == aPart) openBrowseDialog();
        else if (chosen == aDel) deleteSnapshotById(currentSnapshotId());
    });

    // 卡头动作
    connect(checkBtn, &QPushButton::clicked, this, [this]() { openCheckDialog(); });
    connect(rulesBtn, &QPushButton::clicked, this, [this]() { openRulesDialog(); });
    connect(renameBtn, &QPushButton::clicked, this, [this]() {
        QString h, u, p;
        if (!currentSource(&h, &u, &p)) return;
        const QString dir = QFileDialog::getExistingDirectory(
            this, QStringLiteral("选择新的备份文件夹"), p);
        if (dir.isEmpty()) return;
        // 对齐 QML：旧路径连同它的历史快照一起从列表移除，先讲清楚再动手
        if (!Ui::confirm(this, QStringLiteral("修改备份目录"),
                         QStringLiteral("改成新的路径后，旧路径会连同它的历史快照一起从列表移除（不可恢复），"
                                        "新路径需要重新做第一次备份。\n\n%1\n  →  %2\n\n确认修改？")
                             .arg(QDir::toNativeSeparators(p), dir),
                         QStringLiteral("修改"), true))
            return;
        api->changeSourcePath(h, u, p, QDir::fromNativeSeparators(dir));
    });
    connect(delSrcBtn, &QPushButton::clicked, this, [this]() {
        QString h, u, p;
        if (!currentSource(&h, &u, &p)) return;
        const int snaps = api->snapshots().size();
        const QString text = snaps > 0
            ? QStringLiteral("该目录还有 %1 个历史快照，移除会一起删掉，删掉后无法恢复。\n"
                             "只想清理历史、保留目录的话，请先在右侧逐个删除快照。\n\n%2")
                  .arg(snaps).arg(QDir::toNativeSeparators(p))
            : QStringLiteral("该目录还没有快照，移除后只是从备份列表里去掉，不影响任何文件。\n\n%1")
                  .arg(QDir::toNativeSeparators(p));
        if (!Ui::confirm(this,
                         snaps > 0 ? QStringLiteral("移除并删除快照") : QStringLiteral("移除备份目录"),
                         text, QStringLiteral("移除"), true))
            return;
        api->removeSource(h, u, p);
    });
    connect(snapNowBtn, &QPushButton::clicked, this, [this]() {
        QString h, u, p;
        if (!currentSource(&h, &u, &p)) {
            QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先在列表里选一个目录。"));
            return;
        }
        api->snapshotNow(h, u, p);
    });

    updateButtons();
    return page;
}

// ---------------------------------------------------------------- 策略页

// 保留最近快照数（对齐 qml-ui 的 PolicyPage）：− / + 即时保存
QWidget* BackupDialog::buildPolicyPage() {
    QWidget* page = new QWidget(this);
    QVBoxLayout* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(16);

    v->addWidget(newPageHeader(page, QStringLiteral("策略"),
                               QStringLiteral("控制每个目录保留多少份历史版本")));

    QVBoxLayout* body = nullptr;
    QFrame* card = newCard(page, &body, "card", 24, 18);
    v->addWidget(card, 1);

    polBody = new QWidget(card);
    QVBoxLayout* pv = new QVBoxLayout(polBody);
    pv->setContentsMargins(0, 0, 0, 0);
    pv->setSpacing(18);

    polPath = new ElideLabel(Qt::ElideMiddle, polBody);
    polPath->setObjectName(QStringLiteral("polPath"));
    polPath->setFont(pixelFont(polPath, 15, true));
    pv->addWidget(polPath);

    QFrame* sep = new QFrame(polBody);
    sep->setObjectName(QStringLiteral("sep"));
    sep->setFixedHeight(1);
    pv->addWidget(sep);

    QHBoxLayout* row = new QHBoxLayout;
    row->setSpacing(10);
    QVBoxLayout* lc = new QVBoxLayout;
    lc->setSpacing(4);
    QLabel* kl = new QLabel(QStringLiteral("保留最近快照数"), polBody);
    kl->setFont(pixelFont(kl, 13, true));
    QLabel* ks = new QLabel(QStringLiteral("超过这个数量的旧快照会被自动清理"), polBody);
    ks->setObjectName(QStringLiteral("cardSub"));
    lc->addWidget(kl);
    lc->addWidget(ks);
    row->addLayout(lc, 1);

    polMinus = makeBtn(QStringLiteral("−"), polBody);
    polMinus->setFixedSize(34, 34);
    polMinus->setToolTip(QStringLiteral("减少一份"));
    polValue = new QLabel(QStringLiteral("3"), polBody);
    polValue->setObjectName(QStringLiteral("polValue"));
    polValue->setAlignment(Qt::AlignCenter);
    polValue->setFixedSize(62, 34);
    polPlus = makeBtn(QStringLiteral("+"), polBody);
    polPlus->setFixedSize(34, 34);
    polPlus->setToolTip(QStringLiteral("增加一份"));
    row->addWidget(polMinus, 0, Qt::AlignVCenter);
    row->addSpacing(8);
    row->addWidget(polValue, 0, Qt::AlignVCenter);
    row->addSpacing(8);
    row->addWidget(polPlus, 0, Qt::AlignVCenter);
    pv->addLayout(row);

    QFrame* tipBox = new QFrame(polBody);
    tipBox->setObjectName(QStringLiteral("tipBox"));
    QVBoxLayout* tv = new QVBoxLayout(tipBox);
    tv->setContentsMargins(14, 14, 14, 14);
    QLabel* tip = new QLabel(QStringLiteral(
        "Kopia 采用块级去重：同一份文件即使出现在多个快照里也只存一份。所以保留 5 份通常只比保留 1 份多占几个百分点，"
        "建议保留 5 份，遇到误删或文件损坏时能回退到更早的版本。"), tipBox);
    tip->setObjectName(QStringLiteral("tipText"));
    tip->setWordWrap(true);
    tv->addWidget(tip);
    pv->addWidget(tipBox);

    QHBoxLayout* foot = new QHBoxLayout;
    foot->setSpacing(10);
    QPushButton* saveBtn = makeBtn(QStringLiteral("保存"), polBody, "primary");
    connect(saveBtn, &QPushButton::clicked, this, [this]() {
        api->saveRetention(api->keepLatest());
        setStatusText(QStringLiteral("正在保存保留策略：最近 %1 份").arg(api->keepLatest()));
    });
    QLabel* fe = new QLabel(QStringLiteral("修改后立即生效"), polBody);
    fe->setObjectName(QStringLiteral("dim"));
    foot->addWidget(saveBtn);
    foot->addStretch(1);
    foot->addWidget(fe);
    pv->addLayout(foot);
    pv->addStretch(1);
    body->addWidget(polBody);

    connect(polMinus, &QPushButton::clicked, this, [this]() {
        if (api->keepLatest() > 1) api->saveRetention(api->keepLatest() - 1);
    });
    connect(polPlus, &QPushButton::clicked, this, [this]() {
        if (api->keepLatest() < 50) api->saveRetention(api->keepLatest() + 1);
    });

    // 未选源时的空态
    polEmpty = new QWidget(card);
    QVBoxLayout* ev = new QVBoxLayout(polEmpty);
    ev->setContentsMargins(0, 0, 0, 0);
    ev->setSpacing(8);
    QLabel* e1 = new QLabel(QStringLiteral("还没有选择目录"), polEmpty);
    e1->setObjectName(QStringLiteral("bodyText"));
    QLabel* e2 = new QLabel(QStringLiteral("请先到「快照」页选中一个备份目录"), polEmpty);
    e2->setObjectName(QStringLiteral("dim"));
    for (QWidget* w : { static_cast<QWidget*>(e1), static_cast<QWidget*>(e2) })
        ev->addWidget(w, 0, Qt::AlignHCenter | Qt::AlignVCenter);
    ev->addStretch(1);
    ev->insertStretch(0);
    body->addWidget(polEmpty);

    return page;
}

// ---------------------------------------------------------------- 任务页

QWidget* BackupDialog::buildTasksPage() {
    QWidget* page = new QWidget(this);
    QVBoxLayout* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(16);

    QHBoxLayout* head = new QHBoxLayout;
    head->setSpacing(12);
    head->addWidget(newPageHeader(page, QStringLiteral("任务"),
                                  QStringLiteral("备份、恢复和校验的实时进度")), 1);
    maintBtn = makeIconBtn(QStringLiteral("broom"), QStringLiteral("清理无用数据：删掉仓库里不再被快照引用的数据"), page);
    QPushButton* rBtn = makeIconBtn(QStringLiteral("refresh"), QStringLiteral("刷新任务列表"), page);
    connect(rBtn, &QPushButton::clicked, this, [this]() {
        api->refreshTasks();
        setStatusText(QStringLiteral("正在刷新任务列表…"));
    });
    head->addWidget(maintBtn);
    head->addWidget(rBtn);
    v->addLayout(head);

    QVBoxLayout* body = nullptr;
    QFrame* card = newCard(page, &body, "card", 12, 0);
    v->addWidget(card, 1);

    taskList = new QListWidget(card);
    taskList->setObjectName(QStringLiteral("taskList"));
    taskList->setSelectionMode(QAbstractItemView::NoSelection);
    taskList->setFocusPolicy(Qt::NoFocus);
    body->addWidget(taskList, 1);

    taskEmpty = new QWidget(card);
    QVBoxLayout* ev = new QVBoxLayout(taskEmpty);
    ev->setContentsMargins(0, 0, 0, 0);
    ev->setSpacing(8);
    ev->addStretch(1);
    QLabel* e1 = new QLabel(QStringLiteral("当前没有任务"), taskEmpty);
    e1->setObjectName(QStringLiteral("bodyText"));
    QLabel* e2 = new QLabel(QStringLiteral("点「立即快照」后会在这里看到进度"), taskEmpty);
    e2->setObjectName(QStringLiteral("dim"));
    for (QWidget* w : { static_cast<QWidget*>(e1), static_cast<QWidget*>(e2) })
        ev->addWidget(w, 0, Qt::AlignHCenter);
    ev->addStretch(1);
    body->addWidget(taskEmpty);

    connect(maintBtn, &QPushButton::clicked, this, [this]() {
        if (!api->connected()) {
            QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先连接仓库。"));
            return;
        }
        bool ok = false;
        const QString pw = QInputDialog::getText(
            this, QStringLiteral("清理无用数据"),
            QStringLiteral("会把仓库里没有被任何快照引用的数据块彻底删除，回收磁盘空间。\n删掉之后无法还原，请确认不再需要。\n\n仓库密码："),
            QLineEdit::Password, QString(), &ok);
        if (!ok) return;
        if (pw.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请输入仓库密码。"));
            return;
        }
        api->runMaintenance(pw);
        setStatusText(QStringLiteral("正在清理无用数据…"));
    });

    taskTimer = new QTimer(this);
    taskTimer->setInterval(1500);
    connect(taskTimer, &QTimer::timeout, this, [this]() {
        if (api->connected()) api->refreshTasks();
    });

    return page;
}

// ---------------------------------------------------------------- 数据填充

bool BackupDialog::currentSource(QString* host, QString* user, QString* path) const {
    if (!srcList) return false;
    QListWidgetItem* it = srcList->currentItem();
    if (!it) return false;
    if (host) *host = it->data(Qt::UserRole).toString();
    if (user) *user = it->data(Qt::UserRole + 1).toString();
    if (path) *path = it->data(Qt::UserRole + 2).toString();
    return path == nullptr || !path->isEmpty();
}

QString BackupDialog::currentSnapshotId() const {
    if (!snapList) return QString();
    QListWidgetItem* it = snapList->currentItem();
    return it ? it->data(Qt::UserRole).toString() : QString();
}

QString BackupDialog::currentSnapshotRootId() const {
    if (!snapList) return QString();
    QListWidgetItem* it = snapList->currentItem();
    return it ? it->data(Qt::UserRole + 1).toString() : QString();
}

// 源卡片：主行粗体路径 + 状态胶囊，副行 上次时间 · 大小 · 文件数 + 排序小方块
QWidget* BackupDialog::makeSourceCard(const QVariantMap& m, int index) {
    QFrame* card = new QFrame;
    card->setObjectName(QStringLiteral("srcCard"));
    card->setProperty("hoverable", true);
    card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    QVBoxLayout* v = new QVBoxLayout(card);
    v->setContentsMargins(12, 10, 12, 8);
    v->setSpacing(5);

    const QString fullPath = m.value(kKeyPath).toString();
    const bool isFirst = index == 0;
    const bool isLast = index == m.value(QStringLiteral("listSize")).toInt() - 1;

    QHBoxLayout* row1 = new QHBoxLayout;
    row1->setSpacing(8);
    ElideLabel* name = new ElideLabel(Qt::ElideRight, card);
    name->setObjectName(QStringLiteral("srcName"));
    name->setFullText(shortSrcPath(fullPath));
    name->setFont(pixelFont(name, 13, true));
    row1->addWidget(name, 1);

    const qint64 lastTime = m.value(QStringLiteral("lastTime")).toLongLong();
    QLabel* pill = makePill(card, lastTime > 0 ? QStringLiteral("green") : QStringLiteral("gray"),
                            lastTime > 0 ? QStringLiteral("已备份") : QStringLiteral("未备份"));
    pill->setProperty("backupTone", pill->property("tone"));
    pill->setProperty("backupText", pill->text());
    row1->addWidget(pill);
    v->addLayout(row1);

    QHBoxLayout* row2 = new QHBoxLayout;
    row2->setSpacing(4);
    ElideLabel* sub = new ElideLabel(Qt::ElideRight, card);
    sub->setObjectName(QStringLiteral("cardSub"));
    sub->setFullText(lastTime > 0
        ? QStringLiteral("上次 %1 · %2 · %3 个文件")
              .arg(m.value(QStringLiteral("lastAgo")).toString(),
                   m.value(QStringLiteral("sizeText")).toString())
              .arg(m.value(QStringLiteral("files")).toInt())
        : QStringLiteral("还没有备份记录"));
    row2->addWidget(sub, 1);

    // 排序小方块：上移 / 下移 / 置顶 / 置底（首尾对应方向置灰）
    const struct { const char* icon; int action; QString tip; bool top; } acts[] = {
        { "chev-up",   0, QStringLiteral("上移一位"),   true  },
        { "chev-down", 1, QStringLiteral("下移一位"),   false },
        { "top",       2, QStringLiteral("移到最上面"), true  },
        { "bottom",    3, QStringLiteral("移到最下面"), false },
    };
    for (const auto& a : acts) {
        QPushButton* b = new QPushButton;
        b->setObjectName(QStringLiteral("sortBtn"));
        b->setFixedSize(20, 20);
        b->setCursor(Qt::PointingHandCursor);
        b->setIcon(Ui::icon(QLatin1String(a.icon), QColor(0x4c, 0x5b, 0x70), 12));
        b->setToolTip(a.tip);
        b->setEnabled(a.top ? !isFirst : !isLast);
        const int action = a.action;
        connect(b, &QPushButton::clicked, this, [this, fullPath, action]() {
            api->moveSource(fullPath, action);
        });
        row2->addWidget(b);
    }
    v->addLayout(row2);
    trackHover(card, this);
    return card;
}

// 快照行：蓝色竖条 + 相对时间粗体 + 时间胶囊 + 大小文件数 + 浏览 / 恢复 / 删除
QWidget* BackupDialog::makeSnapshotCard(const QVariantMap& m) {
    QFrame* card = new QFrame;
    card->setObjectName(QStringLiteral("snapCard"));
    card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    QHBoxLayout* h = new QHBoxLayout(card);
    h->setContentsMargins(14, 8, 10, 8);
    h->setSpacing(8);

    QWidget* bar = new QWidget(card);
    bar->setFixedSize(3, 30);
    bar->setStyleSheet(QStringLiteral("background:#2b6ef2;border-radius:2px;"));
    h->addWidget(bar);

    QVBoxLayout* col = new QVBoxLayout;
    col->setSpacing(3);

    QHBoxLayout* r1 = new QHBoxLayout;
    r1->setSpacing(8);
    QLabel* ago = new QLabel(m.value(QStringLiteral("ago")).toString());
    ago->setFont(pixelFont(ago, 13, true));
    r1->addWidget(ago);
    r1->addWidget(makePill(card, QStringLiteral("gray"),
                           m.value(QStringLiteral("timeText")).toString()));
    if (m.value(QStringLiteral("pinned")).toBool())
        r1->addWidget(makePill(card, QStringLiteral("blue"), QStringLiteral("已固定")));
    r1->addStretch(1);
    col->addLayout(r1);

    QLabel* sub = new QLabel(QStringLiteral("%1 · %2 个文件")
                                 .arg(m.value(QStringLiteral("sizeText")).toString())
                                 .arg(m.value(QStringLiteral("files")).toInt()));
    sub->setObjectName(QStringLiteral("cardSub"));
    col->addWidget(sub);
    h->addLayout(col, 1);

    const QString snapId = m.value(QStringLiteral("id")).toString();
    const QString rootId = m.value(QStringLiteral("rootId")).toString();
    QPushButton* browseBtn = makeIconBtn(QStringLiteral("folder"), QStringLiteral("浏览快照内容，挑文件恢复"), card, "", "xs");
    QPushButton* restoreBtn = makeIconBtn(QStringLiteral("undo"), QStringLiteral("整条恢复到指定文件夹"), card, "", "xs");
    QPushButton* delBtn = makeIconBtn(QStringLiteral("trash"), QStringLiteral("删除这条快照"), card, "danger", "xs");
    connect(browseBtn, &QPushButton::clicked, this, [this, snapId, rootId]() {
        openBrowseDialogFor(snapId, rootId);
    });
    connect(restoreBtn, &QPushButton::clicked, this, [this, rootId]() {
        restoreWhole(rootId);
    });
    connect(delBtn, &QPushButton::clicked, this, [this, snapId]() {
        deleteSnapshotById(snapId);
    });
    h->addWidget(browseBtn);
    h->addWidget(restoreBtn);
    h->addWidget(delBtn);
    return card;
}

// 任务卡片：类型粗体 + 状态胶囊 + 开始时间；描述；进度 / 错误；行内取消
QWidget* BackupDialog::makeTaskCard(const QVariantMap& m) {
    QFrame* card = new QFrame;
    card->setObjectName(QStringLiteral("taskCard"));
    card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    QHBoxLayout* h = new QHBoxLayout(card);
    h->setContentsMargins(14, 9, 12, 9);
    h->setSpacing(12);

    QVBoxLayout* col = new QVBoxLayout;
    col->setSpacing(4);

    const QString status = m.value(QStringLiteral("status")).toString();
    QString tone = QStringLiteral("amber");
    if (status == QStringLiteral("进行中")) tone = QStringLiteral("blue");
    else if (status == QStringLiteral("已完成")) tone = QStringLiteral("green");
    else if (status == QStringLiteral("失败")) tone = QStringLiteral("red");
    else if (status == QStringLiteral("已取消")) tone = QStringLiteral("gray");

    QHBoxLayout* r1 = new QHBoxLayout;
    r1->setSpacing(8);
    QLabel* kind = new QLabel(m.value(QStringLiteral("kind")).toString());
    kind->setFont(pixelFont(kind, 13, true));
    r1->addWidget(kind);
    r1->addWidget(makePill(card, tone, status));
    QLabel* st = new QLabel(m.value(QStringLiteral("startText")).toString());
    st->setObjectName(QStringLiteral("dim"));
    r1->addWidget(st);
    r1->addStretch(1);
    col->addLayout(r1);

    const QString err = m.value(QStringLiteral("error")).toString();
    ElideLabel* desc = new ElideLabel(Qt::ElideMiddle, card);
    desc->setObjectName(QStringLiteral("introText"));
    const QString descText = m.value(QStringLiteral("desc")).toString();
    desc->setFullText(descText.isEmpty() ? m.value(QStringLiteral("id")).toString() : descText);
    col->addWidget(desc);

    ElideLabel* line = new ElideLabel(Qt::ElideRight, card);
    line->setObjectName(QStringLiteral("cardSub"));
    line->setFullText(err.isEmpty() ? m.value(QStringLiteral("progress")).toString() : err);
    if (!err.isEmpty()) {
        line->setStyleSheet(QStringLiteral("color:#c94a37; font-size:11px;"));
    }
    col->addWidget(line);
    h->addLayout(col, 1);
    h->setAlignment(col, Qt::AlignVCenter);

    if (status == QStringLiteral("进行中") || status == QStringLiteral("等待中")) {
        const QString id = m.value(QStringLiteral("id")).toString();
        QPushButton* cancel = makeIconBtn(QStringLiteral("x-circle"), QStringLiteral("取消这个任务"), card, "danger", "xs");
        connect(cancel, &QPushButton::clicked, this, [this, id]() {
            api->cancelTask(id);
            setStatusText(QStringLiteral("已请求取消任务…"));
        });
        h->addWidget(cancel, 0, Qt::AlignVCenter);
    }
    return card;
}

void BackupDialog::refreshSourceSelection() {
    if (!srcList) return;
    for (int i = 0; i < srcList->count(); ++i) {
        QWidget* w = srcList->itemWidget(srcList->item(i));
        if (!w) continue;
        const bool selected = i == srcList->currentRow();
        w->setProperty("selected", selected);
        w->style()->unpolish(w);
        w->style()->polish(w);
        // 选中时胶囊换成「已选中」（蓝色）；退出选中恢复原来的 已备份/未备份
        QLabel* pill = w->findChild<QLabel*>(QStringLiteral("pill"));
        if (pill) {
            if (selected)
                setPill(pill, QStringLiteral("blue"), QStringLiteral("已选中"));
            else
                setPill(pill, pill->property("backupTone").toString(),
                        pill->property("backupText").toString());
        }
    }
}

void BackupDialog::refreshSourceTable() {
    QString keepPath;
    currentSource(nullptr, nullptr, &keepPath);

    m_updatingTable = true;
    srcList->clear();
    QVariantList list = api->sources();
    for (int i = 0; i < list.size(); ++i) {
        QVariantMap m = list.at(i).toMap();
        m[QStringLiteral("listSize")] = list.size();
        QListWidgetItem* item = new QListWidgetItem(srcList);
        item->setData(Qt::UserRole, m.value(kKeyHost));
        item->setData(Qt::UserRole + 1, m.value(kKeyUser));
        item->setData(Qt::UserRole + 2, m.value(kKeyPath));
        item->setSizeHint(QSize(10, 74));
        srcList->setItemWidget(item, makeSourceCard(m, i));
    }
    m_updatingTable = false;

    if (srcList->count() > 0) {
        if (!keepPath.isEmpty()) selectRowByPath(keepPath);
        if (srcList->currentRow() < 0) srcList->setCurrentRow(0);
    }
    if (srcEmptyHint) srcEmptyHint->setVisible(srcList->count() == 0);
    refreshSourceSelection();
    updateButtons();
}

void BackupDialog::selectRowByPath(const QString& path) {
    for (int i = 0; i < srcList->count(); ++i) {
        QListWidgetItem* it = srcList->item(i);
        if (it && it->data(Qt::UserRole + 2).toString() == path) {
            srcList->setCurrentRow(i);
            return;
        }
    }
}

void BackupDialog::refreshSnapshotTable() {
    m_updatingTable = true;
    snapList->clear();
    QVariantList list = api->snapshots();
    for (int i = 0; i < list.size(); ++i) {
        const QVariantMap m = list.at(i).toMap();
        QListWidgetItem* item = new QListWidgetItem(snapList);
        item->setData(Qt::UserRole, m.value(QStringLiteral("id")));
        item->setData(Qt::UserRole + 1, m.value(QStringLiteral("rootId")));
        item->setSizeHint(QSize(10, 62));
        snapList->setItemWidget(item, makeSnapshotCard(m));
    }
    m_updatingTable = false;

    if (snapList->count() > 0 && snapList->currentRow() < 0)
        snapList->setCurrentRow(0);
    if (snapEmptyHint) snapEmptyHint->setVisible(snapList->count() == 0);
    updateButtons();
}

void BackupDialog::refreshTaskTable() {
    m_updatingTable = true;
    taskList->clear();
    const QVariantList list = api->tasks();
    for (int i = 0; i < list.size(); ++i) {
        QListWidgetItem* item = new QListWidgetItem(taskList);
        item->setSizeHint(QSize(10, 78));
        taskList->setItemWidget(item, makeTaskCard(list.at(i).toMap()));
    }
    m_updatingTable = false;
    if (taskEmpty) taskEmpty->setVisible(taskList->count() == 0);
}

// ---------------------------------------------------------------- 状态刷新

void BackupDialog::setStatusText(const QString& text, bool error) {
    if (!m_toast) return;
    if (text.isEmpty()) {
        m_toastTimer->stop();
        m_toast->hide();
        return;
    }
    // 提示条（对齐 QML 的 toast）：深色圆角胶囊，前面一颗圆点；报错留久一点让人看完
    m_toast->setProperty("bad", error);
    m_toast->style()->unpolish(m_toast);
    m_toast->style()->polish(m_toast);
    m_toast->setText(QStringLiteral("<span style=\"color:%1\">●</span>&nbsp;&nbsp;%2")
                         .arg(error ? QStringLiteral("#e2604a") : QStringLiteral("#12b981"),
                              text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>"))));
    m_toast->show();
    m_toast->raise();
    m_toastTimer->start(error ? 9000 : 4200);
}

void BackupDialog::updateSidebar() {
    const bool on = api->connected();
    const bool ready = api->serverReady();
    const bool failed = api->serverFailed();

    QString color;
    QString state;
    if (on) {
        color = QStringLiteral("#12b981");
        state = QStringLiteral("已连接仓库");
        const QString loc = api->repoLocation();
        setFullText(repoPathLabel, loc);
    } else if (failed) {
        // 服务起不来（多半是找不到 kopia.exe）：别一直显示“启动中”，把原因摆出来
        color = QStringLiteral("#e5484d");
        state = QStringLiteral("备份服务启动失败");
        setFullText(repoPathLabel, api->serverError().section(QLatin1Char('\n'), 0, 0));
    } else if (ready) {
        color = QStringLiteral("#8494a8");
        state = QStringLiteral("未连接仓库");
        setFullText(repoPathLabel, QStringLiteral("请先连接一个仓库"));
    } else {
        color = QStringLiteral("#e8a33d");
        state = QStringLiteral("服务启动中…");
        setFullText(repoPathLabel, QStringLiteral("正在拉起备份服务"));
    }
    repoDot->setStyleSheet(QStringLiteral("background:%1;border-radius:3px;").arg(color));
    repoStateLabel->setText(state);
    disconnectBtn->setVisible(on);

    for (int i = 0; i < navButtons.size(); ++i)
        navButtons.at(i)->setEnabled(i == 0 || on);

    if (connectHost) connectHost->setVisible(!on);
    if (colsWidget) colsWidget->setVisible(on);
    if (connectStatusLabel) {
        connectStatusLabel->setStyleSheet(failed ? QStringLiteral("color:#c94a37;") : QString());
        if (api->busy())
            setFullText(connectStatusLabel, QStringLiteral("正在连接，请稍候…"));
        else if (failed)
            setFullText(connectStatusLabel, QStringLiteral("备份服务启动失败"));
        else if (!ready)
            setFullText(connectStatusLabel, QStringLiteral("备份服务启动中，请稍候…"));
        else
            setFullText(connectStatusLabel, QString());
    }
    // 对齐 QML：服务没就绪或正忙时先不给点，免得点了只报“服务未就绪”
    const bool clickable = ready && !failed && !api->busy();
    if (repoCreateBtn) repoCreateBtn->setEnabled(clickable);
    if (repoConnectBtn) repoConnectBtn->setEnabled(clickable);
    if (m_busy) m_busy->setVisible(api->busy());

    updateButtons();
}

void BackupDialog::updateButtons() {
    QString h, u, p;
    const bool hasSrc = currentSource(&h, &u, &p);
    const bool working = api->busy() || api->snapshotRunning();

    if (snapNowBtn) {
        snapNowBtn->setEnabled(hasSrc && !working);
        snapNowBtn->setText(api->snapshotRunning() ? QStringLiteral("备份中…") : QStringLiteral("立即快照"));
    }
    if (checkBtn) checkBtn->setEnabled(hasSrc && !api->changeRunning() && !api->snapshotRunning());
    if (renameBtn) renameBtn->setEnabled(hasSrc && !working);
    if (delSrcBtn) delSrcBtn->setEnabled(hasSrc && !working);
    if (rulesBtn) rulesBtn->setEnabled(hasSrc);
    if (addBtn) addBtn->setEnabled(api->connected() && !working);
    if (maintBtn) maintBtn->setEnabled(api->connected() && !api->maintenanceRunning());
}

void BackupDialog::updateProgressCards() {
    if (!bakCard || !rstCard) return;
    const QString sel = api->selectedPath();

    const bool bakRunning = api->snapshotRunning();
    // 「上次备份」只在这条源自己的页面上显示
    const QString bakDone = (!api->lastBackupPath().isEmpty() && api->lastBackupPath() == sel
                             && !api->lastBackupText().isEmpty())
                            ? api->lastBackupText() : QString();
    bakCard->setProperty("running", bakRunning);
    bakCard->style()->unpolish(bakCard);
    bakCard->style()->polish(bakCard);
    bakKind->setText(bakRunning ? QStringLiteral("正在备份") : QStringLiteral("上次备份"));
    setFullText(bakText, bakRunning ? api->snapshotProgress() : bakDone);
    bakBar->setVisible(bakRunning);
    bakCard->setVisible(bakRunning || !bakDone.isEmpty());

    const bool rstRunning = api->restoreRunning();
    const QString rstDone = api->lastRestoreText();
    rstCard->setProperty("running", rstRunning);
    rstCard->style()->unpolish(rstCard);
    rstCard->style()->polish(rstCard);
    rstKind->setText(rstRunning ? QStringLiteral("正在恢复") : QStringLiteral("上次恢复"));
    setFullText(rstText, rstRunning ? api->restoreProgress() : rstDone);
    rstBar->setVisible(rstRunning);
    rstCard->setVisible(rstRunning || !rstDone.isEmpty());
}

void BackupDialog::updatePolicyPage() {
    if (!polBody || !polEmpty) return;
    const QString p = api->selectedPath();
    const bool has = !p.isEmpty() && api->connected();
    polBody->setVisible(has);
    polEmpty->setVisible(!has);
    if (!has) return;
    setFullText(polPath, QDir::toNativeSeparators(p));
    polValue->setText(QString::number(api->keepLatest()));
}

void BackupDialog::switchPage(int index) {
    if (index < 0 || index >= navButtons.size()) return;
    stack->setCurrentIndex(index);
    for (int i = 0; i < navButtons.size(); ++i)
        navButtons.at(i)->setChecked(i == index);

    if (index == 2) {
        if (api->connected()) api->refreshTasks();
        if (taskTimer) taskTimer->start();
    } else {
        if (taskTimer) taskTimer->stop();
    }
    positionOverlays();
}

// ---------------------------------------------------------------- 信号连线

void BackupDialog::wireApi() {
    connect(api, &KopiaApi::serverReadyChanged, this, [this]() {
        updateSidebar();
        if (!api->serverReady()) return;
        setStatusText(QStringLiteral("备份服务已就绪"));
        api->refreshSources();     // 已配置过仓库的话，这里会直接把源读出来
    });

    connect(api, &KopiaApi::serverFailedChanged, this, [this]() { updateSidebar(); });
    connect(api, &KopiaApi::busyChanged, this, [this]() { updateSidebar(); });

    connect(api, &KopiaApi::connectedChanged, this, [this]() {
        const bool on = api->connected();
        if (on) {
            setStatusText(QStringLiteral("已连接仓库"));
            connError->clear();
            connError->hide();
            if (api->sources().isEmpty())
                api->refreshSources();       // 列表已经有内容就别重复拉
            saveAppValue(QStringLiteral("backupRepoPath"), api->repoLocation());
            if (taskTimer && stack->currentIndex() == 2) taskTimer->start();
        } else {
            srcList->clear();
            snapList->clear();
            taskList->clear();
            setStatusText(QStringLiteral("已断开仓库"));
            if (taskTimer) taskTimer->stop();
        }
        updateSidebar();
        updatePolicyPage();
        updateProgressCards();
    });

    connect(api, &KopiaApi::sourcesChanged, this, [this]() {
        refreshSourceTable();
        updatePolicyPage();
    });
    connect(api, &KopiaApi::snapshotsChanged, this, [this]() { refreshSnapshotTable(); });
    connect(api, &KopiaApi::tasksChanged, this, [this]() { refreshTaskTable(); });

    connect(api, &KopiaApi::selectionChanged, this, [this]() {
        const QString p = api->selectedPath();
        setFullText(snapTitle, p.isEmpty() ? QStringLiteral("快照历史") : QDir::toNativeSeparators(p));
        setFullText(snapSub, p.isEmpty() ? QStringLiteral("先在左侧选择一个备份目录")
                                         : QStringLiteral("%1 个历史快照").arg(api->snapshots().size()));
        updateButtons();
        updatePolicyPage();
        updateProgressCards();
    });

    connect(api, &KopiaApi::maintenanceChanged, this, [this]() {
        if (maintBtn) maintBtn->setEnabled(api->connected() && !api->maintenanceRunning());
        if (api->maintenanceRunning()) setStatusText(QStringLiteral("正在清理无用数据…"));
    });

    connect(api, &KopiaApi::snapshotProgressChanged, this, [this]() {
        updateProgressCards();
        updateButtons();
    });

    connect(api, &KopiaApi::restoreChanged, this, [this]() { updateProgressCards(); });

    connect(api, &KopiaApi::message, this, [this](const QString& text) {
        // 备份/恢复的结果显示在右卡的进度卡里，这里不用再弹一遍
        if (text.startsWith(QStringLiteral("恢复完成")) || text.startsWith(QStringLiteral("备份完成")))
            return;
        setStatusText(text);
    });

    connect(api, &KopiaApi::errorOccurred, this, [this](const QString& text) {
        setStatusText(text, true);
    });

    // 连接卡里的错误行（对齐 QML 的 api.lastError）：只在没连上仓库时显示
    connect(api, &KopiaApi::lastErrorChanged, this, [this]() {
        if (!connError) return;
        const QString e = api->lastError();
        connError->setText(e);
        connError->setVisible(!e.isEmpty() && !api->connected());
    });

    connect(api, &KopiaApi::policySaved, this, [this](const QString& text, bool ok) {
        setStatusText(text, !ok);
    });
}

// ---------------------------------------------------------------- 对话框入口

void BackupDialog::openRulesDialog() {
    QString h, u, p;
    if (currentSource(&h, &u, &p)) {
        if (api->selectedPath() != p) api->selectSource(h, u, p);
    } else {
        p = api->selectedPath();
    }
    if (p.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("请先在列表里选一个备份目录。"));
        return;
    }
    if (m_rulesDlg) {
        m_rulesDlg->raise();
        m_rulesDlg->activateWindow();
        return;
    }
    api->loadIgnoreRules(h, u, p);
    m_rulesDlg = new RulesDialog(api, h, u, p, this);
    connect(m_rulesDlg, &RulesDialog::pickRequested, this, [this]() {
        openLocalPicker(m_rulesDlg);
    });
    m_rulesDlg->setAttribute(Qt::WA_DeleteOnClose);
    m_rulesDlg->show();
    m_rulesDlg->raise();
    m_rulesDlg->activateWindow();
}

void BackupDialog::openCheckDialog() {
    QString h, u, p;
    if (!currentSource(&h, &u, &p)) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("请先在列表里选一个目录。"));
        return;
    }
    api->checkChanges(p);

    CheckDialog dlg(api, this);
    const int ret = dlg.exec();
    if (ret == 2) openRulesDialog();
    else if (ret == 3) api->snapshotNow(h, u, p);
}

void BackupDialog::openBrowseDialog() {
    const QString id = currentSnapshotId();
    const QString root = currentSnapshotRootId();
    if (id.isEmpty() || root.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先在列表里选一条快照。"));
        return;
    }
    openBrowseDialogFor(id, root);
}

void BackupDialog::openBrowseDialogFor(const QString& snapId, const QString& rootId) {
    SnapshotBrowseDialog* dlg = new SnapshotBrowseDialog(api, snapId, rootId, this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void BackupDialog::restoreWhole(const QString& rootId) {
    if (rootId.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先在列表里选一条快照。"));
        return;
    }
    QString start = m_lastRestoreDir;
    if (start.isEmpty() || !QFileInfo(start).exists()) start.clear();
    const QString target = QFileDialog::getExistingDirectory(
        this, QStringLiteral("选择恢复到哪个文件夹（必须是空文件夹）"), start);
    if (target.isEmpty()) return;

    const QStringList sub = QDir(target).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    if (!sub.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("目标不是空文件夹"),
                             QStringLiteral("Kopia 不会覆盖已有内容，请选一个空文件夹，或新建一个再选。\n\n%1").arg(target));
        return;
    }
    if (!Ui::confirm(this, QStringLiteral("开始恢复"),
                     QStringLiteral("把整条快照恢复到\n%1\n\n开始？").arg(target),
                     QStringLiteral("开始恢复"))) {
        return;
    }
    m_lastRestoreDir = target;
    saveAppValue(QStringLiteral("backupLastRestoreDir"), target);
    api->restoreSnapshot(rootId, QDir::fromNativeSeparators(target));
}

void BackupDialog::deleteSnapshotById(const QString& snapId) {
    if (snapId.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先在列表里选一条快照。"));
        return;
    }
    if (!Ui::confirm(this, QStringLiteral("删除快照"),
                     QStringLiteral("删除后该时间点的版本将无法恢复，其他快照不受影响。确定删除？"),
                     QStringLiteral("删除"), true))
        return;
    api->deleteSnapshot(snapId);
}

// 勾选对话框（对齐 QML 的 pickerDlg）：勾上 = 备份。规则直接改在 KopiaApi 的
// 排除规则列表里，回到「排除规则」对话框点「保存规则」才写入仓库
void BackupDialog::openLocalPicker(QWidget* parent) {
    QString h, u, p;
    if (currentSource(&h, &u, &p)) {
        if (api->selectedPath() != p) api->selectSource(h, u, p);
    } else {
        p = api->selectedPath();
    }
    if (p.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先选一个备份目录。"));
        return;
    }
    api->openLocalPicker(p);

    QDialog* dlg = new QDialog(parent ? parent : this);
    dlg->setObjectName(QStringLiteral("sheet"));
    dlg->setWindowTitle(QStringLiteral("勾选要备份的内容"));
    dlg->setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    dlg->setFixedWidth(660);

    QVBoxLayout* v = new QVBoxLayout(dlg);
    v->setContentsMargins(24, 20, 24, 18);
    v->setSpacing(8);

    QLabel* tip = new QLabel(QStringLiteral(
        "勾上 = 备份，取消勾选 = 不备份（不扫描、不上传、不占空间）。默认全部勾选，点文件夹名可以进到里面继续勾。"), dlg);
    tip->setObjectName(QStringLiteral("introText"));
    tip->setWordWrap(true);
    v->addWidget(tip);

    ElideLabel* pathLabel = new ElideLabel(Qt::ElideMiddle, dlg);
    pathLabel->setFont(pixelFont(pathLabel, 13, true));
    v->addWidget(pathLabel);

    QFrame* box = new QFrame(dlg);
    box->setObjectName(QStringLiteral("listBox"));
    box->setFixedHeight(380);
    QGridLayout* gl = new QGridLayout(box);
    gl->setContentsMargins(6, 6, 6, 6);
    QListWidget* list = new QListWidget(box);
    list->setObjectName(QStringLiteral("pickList"));
    list->setSelectionMode(QAbstractItemView::NoSelection);
    list->setFocusPolicy(Qt::NoFocus);
    gl->addWidget(list, 0, 0);
    QLabel* empty = new QLabel(QStringLiteral("这个文件夹是空的"), box);
    empty->setObjectName(QStringLiteral("dim"));
    empty->setAlignment(Qt::AlignCenter);
    empty->hide();
    gl->addWidget(empty, 0, 0);
    v->addWidget(box);

    QHBoxLayout* row = new QHBoxLayout;
    row->setSpacing(8);
    QPushButton* upB = makeBtn(QStringLiteral("返回上级"), dlg);
    QPushButton* allB = makeBtn(QStringLiteral("本层全选"), dlg);
    QPushButton* noneB = makeBtn(QStringLiteral("本层全不选"), dlg);
    QPushButton* doneB = makeBtn(QStringLiteral("完成"), dlg, "primary");
    row->addWidget(upB);
    row->addWidget(allB);
    row->addWidget(noneB);
    row->addStretch(1);
    row->addWidget(doneB);
    v->addLayout(row);

    // 单击切换、双击进入：clickTimer 等 220ms，期间来了双击就取消这次切换
    auto st = std::make_shared<PickClickState>();
    QTimer* clickTimer = new QTimer(dlg);
    clickTimer->setSingleShot(true);
    clickTimer->setInterval(220);
    QObject::connect(clickTimer, &QTimer::timeout, dlg, [=]() {
        if (st->pendRel.isEmpty()) return;
        api->toggleLocalEntry(st->pendRel, st->pendDir, st->pendWant);
        st->pendRel.clear();
    });

    std::function<void()> reload = [=]() {
        const int keep = list->verticalScrollBar()->value();
        list->clear();
        setFullText(pathLabel, api->localPathText());
        const QVariantList entries = api->localEntries();
        for (const QVariant& ve : entries) {
            const QVariantMap m = ve.toMap();
            const QString name = m.value(QStringLiteral("name")).toString();
            const QString rel = m.value(QStringLiteral("rel")).toString();
            const bool isDir = m.value(QStringLiteral("isDir")).toBool();
            const bool blocked = m.value(QStringLiteral("blocked")).toBool();
            const bool on = m.value(QStringLiteral("checked")).toBool();

            QListWidgetItem* item = new QListWidgetItem(list);
            item->setSizeHint(QSize(10, 36));

            // ---- 一行：勾选框 + 名称 + （上级已排除）+ 大小 + 进入
            PickRow* prow = new PickRow("pickRow", list);
            prow->setProperty("blocked", blocked);
            if (blocked) prow->setCursor(Qt::ArrowCursor);
            QHBoxLayout* rh = new QHBoxLayout(prow);
            rh->setContentsMargins(10, 0, 10, 0);
            rh->setSpacing(8);

            TickBox* tick = new TickBox(prow);
            tick->setChecked(on);
            rh->addWidget(tick, 0, Qt::AlignVCenter);

            ElideLabel* nameLabel = new ElideLabel(Qt::ElideRight, prow);
            nameLabel->setObjectName(QStringLiteral("pickName"));
            nameLabel->setFullText(name);
            nameLabel->setMinimumWidth(40);
            rh->addWidget(nameLabel, 1);

            if (blocked) {
                QLabel* bl = new QLabel(QStringLiteral("上级已排除"), prow);
                bl->setObjectName(QStringLiteral("dim"));
                rh->addWidget(bl);
            }
            QLabel* sizeLabel = new QLabel(m.value(QStringLiteral("sizeText")).toString(), prow);
            sizeLabel->setObjectName(QStringLiteral("cardSub"));
            rh->addWidget(sizeLabel);

            if (isDir && !blocked) {
                QPushButton* enterB = makeIconBtn(QStringLiteral("chev-right"), QStringLiteral("进入这个文件夹"), prow, "", "tiny");
                rh->addWidget(enterB, 0, Qt::AlignVCenter);
                connect(enterB, &QPushButton::clicked, this, [this, st, clickTimer, name]() {
                    clickTimer->stop();
                    st->pendRel.clear();
                    api->localEnter(name);
                });
            }
            trackHover(prow, this);

            // 勾选框：点了立刻切换
            connect(tick, &QAbstractButton::toggled, this, [this, rel, isDir](bool on) {
                api->toggleLocalEntry(rel, isDir, on);
            });
            // 整行：单击切换（等一下看是不是双击），双击文件夹进入
            prow->onClick = [this, st, clickTimer, rel, isDir, on]() {
                st->pendRel = rel;
                st->pendDir = isDir;
                st->pendWant = !on;
                clickTimer->start();
            };
            prow->onDouble = [this, st, clickTimer, isDir, blocked, name]() {
                clickTimer->stop();
                st->pendRel.clear();
                if (isDir && !blocked) api->localEnter(name);
            };
            list->setItemWidget(item, prow);
        }
        empty->setVisible(entries.isEmpty());
        upB->setEnabled(!api->localAtRoot());
        // 列表重建后把滚动位置放回去（要等滚动范围更新完）
        QTimer::singleShot(0, list, [list, keep]() {
            list->verticalScrollBar()->setValue(keep);
        });
    };

    connect(upB, &QPushButton::clicked, this, [=]() { api->localBack(); });
    connect(allB, &QPushButton::clicked, this, [=]() { api->setLocalAll(true); });
    connect(noneB, &QPushButton::clicked, this, [=]() { api->setLocalAll(false); });
    connect(doneB, &QPushButton::clicked, dlg, &QDialog::accept);

    QMetaObject::Connection conn = connect(api, &KopiaApi::localChanged, dlg, [=]() { reload(); });

    reload();
    dlg->exec();

    disconnect(conn);
    delete dlg;

    setStatusText(QStringLiteral("勾选结果已写进排除规则，到「排除规则…」里点「保存规则」才真正生效。"));
}

// ---------------------------------------------------------------- 排除规则对话框

RulesDialog::RulesDialog(KopiaApi* api_, const QString& host, const QString& user,
                         const QString& path, QWidget* parent)
    : QDialog(parent), api(api_), m_host(host), m_user(user), m_path(path) {
    setObjectName(QStringLiteral("sheet"));
    setWindowTitle(QStringLiteral("排除规则"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setWindowModality(Qt::WindowModal);
    setFixedWidth(700);
    resize(700, 560);

    QVBoxLayout* v = new QVBoxLayout(this);
    v->setContentsMargins(24, 20, 24, 18);
    v->setSpacing(8);

    // 对哪个目录生效：窗口是模态的，主窗口被挡着，这里得写清楚
    ElideLabel* pathLabel = new ElideLabel(Qt::ElideMiddle, this);
    pathLabel->setFont(pixelFont(pathLabel, 13, true));
    pathLabel->setFullText(QStringLiteral("对 %1 生效").arg(QDir::toNativeSeparators(path)));
    v->addWidget(pathLabel);

    QLabel* intro = new QLabel(QStringLiteral(
        "命中的文件不会被备份，也不算占用仓库空间。规则写法与 .gitignore 一致：「build/」是排除任意层级的 build 文件夹，"
        "「*.tmp」是排除任意层级的该后缀文件，「/temp」是只排除根目录下的 temp。"), this);
    intro->setObjectName(QStringLiteral("introText"));
    intro->setWordWrap(true);
    v->addWidget(intro);

    v->addSpacing(4);

    // 常用预设
    struct Preset { QString label; QStringList rules; };
    const QList<Preset> presets = {
        { QStringLiteral("C/C++ 编译产物"), QStringList()
            << QStringLiteral("build/") << QStringLiteral("build-*/") << QStringLiteral("CMakeFiles/")
            << QStringLiteral("CMakeCache.txt") << QStringLiteral("*.o") << QStringLiteral("*.obj")
            << QStringLiteral("*.pdb") << QStringLiteral("*.ilk") << QStringLiteral("*.exp")
            << QStringLiteral("*.lib") << QStringLiteral("*.a") << QStringLiteral("*.ninja")
            << QStringLiteral("*.tlog") << QStringLiteral("Debug/") << QStringLiteral("Release/")
            << QStringLiteral("x64/") << QStringLiteral("Win32/") << QStringLiteral("ipch/") },
        { QStringLiteral("版本库与依赖"), QStringList()
            << QStringLiteral(".git/") << QStringLiteral("node_modules/") << QStringLiteral("__pycache__/")
            << QStringLiteral("*.pyc") << QStringLiteral(".venv/") << QStringLiteral("venv/")
            << QStringLiteral("target/") << QStringLiteral(".gradle/") << QStringLiteral(".nuget/") },
        { QStringLiteral("临时与日志"), QStringList()
            << QStringLiteral("*.tmp") << QStringLiteral("*.temp") << QStringLiteral("*.log")
            << QStringLiteral("*.bak") << QStringLiteral("*.old") << QStringLiteral("*.cache")
            << QStringLiteral("~$*") << QStringLiteral(".DS_Store") << QStringLiteral("Thumbs.db")
            << QStringLiteral("*.swp") },
        { QStringLiteral("IDE 缓存"), QStringList()
            << QStringLiteral(".idea/") << QStringLiteral(".vscode/") << QStringLiteral(".vs/")
            << QStringLiteral("*.suo") << QStringLiteral("*.user") << QStringLiteral(".clangd/") },
    };
    QHBoxLayout* presetRow = new QHBoxLayout;
    presetRow->setSpacing(6);
    for (const Preset& pre : presets) {
        QPushButton* b = makeBtn(pre.label, this, "", "tiny");
        const QStringList rules = pre.rules;
        connect(b, &QPushButton::clicked, this, [this, rules]() {
            for (const QString& r : rules)
                api->addIgnoreRule(r);      // 内部去重；每加一条会发 policyFilesChanged → reload
            showMsg(QStringLiteral("已加入预设规则，记得点「保存规则」。"), false);
        });
        presetRow->addWidget(b);
    }
    presetRow->addStretch(1);
    v->addLayout(presetRow);

    // 规则列表
    QFrame* box = new QFrame(this);
    box->setObjectName(QStringLiteral("listBox"));
    box->setMinimumHeight(190);
    QGridLayout* gl = new QGridLayout(box);
    gl->setContentsMargins(6, 6, 6, 6);
    list = new QListWidget(box);
    list->setObjectName(QStringLiteral("ruleList"));
    list->setSelectionMode(QAbstractItemView::NoSelection);
    list->setFocusPolicy(Qt::NoFocus);
    gl->addWidget(list, 0, 0);
    listEmpty = new QLabel(QStringLiteral("还没有规则，点上面四个按钮快速加入，或在下面自己写"), box);
    listEmpty->setObjectName(QStringLiteral("dim"));
    listEmpty->setAlignment(Qt::AlignCenter);
    gl->addWidget(listEmpty, 0, 0);
    v->addWidget(box, 1);

    // 添加一行
    QHBoxLayout* addRow = new QHBoxLayout;
    addRow->setSpacing(8);
    addEdit = new QLineEdit(this);
    addEdit->setPlaceholderText(QStringLiteral("例如 build/ 或 *.tmp"));
    connect(addEdit, &QLineEdit::returnPressed, this, [this]() { addRule(addEdit->text()); });
    QPushButton* addBtn = makeIconBtn(QStringLiteral("plus"), QStringLiteral("添加这条排除规则"), this);
    connect(addBtn, &QPushButton::clicked, this, [this]() { addRule(addEdit->text()); });
    addRow->addWidget(addEdit, 1);
    addRow->addWidget(addBtn);
    v->addLayout(addRow);

    // 单文件上限
    QHBoxLayout* maxRow = new QHBoxLayout;
    maxRow->setSpacing(8);
    QLabel* ml = new QLabel(QStringLiteral("跳过大于"), this);
    ml->setObjectName(QStringLiteral("formLabel"));
    maxEdit = new QLineEdit(this);
    maxEdit->setFixedWidth(90);
    maxEdit->setPlaceholderText(QStringLiteral("不限"));
    maxEdit->setToolTip(QStringLiteral("超过这个大小的单个文件不备份；留空表示不限"));
    QLabel* mh = new QLabel(
        QStringLiteral("MB 的单个文件（留空表示不限，可用来跳过镜像、安装包这类大文件）"), this);
    mh->setObjectName(QStringLiteral("bodyText"));
    maxRow->addWidget(ml);
    maxRow->addWidget(maxEdit);
    maxRow->addWidget(mh, 1);
    v->addLayout(maxRow);

    // 预估大小
    QFrame* estRow = new QFrame(this);
    estRow->setObjectName(QStringLiteral("softRow"));
    estRow->setFixedHeight(46);
    QHBoxLayout* el = new QHBoxLayout(estRow);
    el->setContentsMargins(12, 0, 10, 0);
    el->setSpacing(8);
    estText = new ElideLabel(Qt::ElideRight, estRow);
    estText->setObjectName(QStringLiteral("tipText"));
    estBtn = makeBtn(QStringLiteral("预估大小"), estRow, "", "xs");
    connect(estBtn, &QPushButton::clicked, this, [this]() { runEstimate(); });
    el->addWidget(estText, 1);
    el->addWidget(estBtn);
    v->addWidget(estRow);

    msg = new QLabel(this);
    msg->setWordWrap(true);
    msg->hide();
    v->addWidget(msg);

    // 底部按钮
    QHBoxLayout* foot = new QHBoxLayout;
    foot->setSpacing(8);
    QPushButton* pickB = makeBtn(QStringLiteral("勾选内容…"), this);
    pickB->setToolTip(QStringLiteral("勾上的子目录才备份，取消勾选的不扫描、不上传"));
    QPushButton* exportB = makeBtn(QStringLiteral("导出规则…"), this);
    QPushButton* importB = makeBtn(QStringLiteral("导入规则…"), this);
    QPushButton* closeB = makeBtn(QStringLiteral("关闭"), this);
    QPushButton* saveB = makeBtn(QStringLiteral("保存规则"), this, "primary");
    foot->addWidget(pickB);
    foot->addWidget(exportB);
    foot->addWidget(importB);
    foot->addStretch(1);
    foot->addWidget(closeB);
    foot->addWidget(saveB);
    v->addLayout(foot);

    connect(pickB, &QPushButton::clicked, this, [this]() { emit pickRequested(); });
    connect(exportB, &QPushButton::clicked, this, [this]() { exportRules(); });
    connect(importB, &QPushButton::clicked, this, [this]() { importRules(); });
    connect(closeB, &QPushButton::clicked, this, &QDialog::close);
    connect(saveB, &QPushButton::clicked, this, [this]() { save(); });

    // 数据来了自己填，不用主窗口转发
    connect(api, &KopiaApi::policyFilesChanged, this, [this]() { reload(); });
    connect(api, &KopiaApi::policySaved, this, [this](const QString& text, bool ok) {
        showMsg(text, !ok);
    });
    connect(api, &KopiaApi::rulesImported, this, [this](int count, double maxMB) {
        if (maxMB > 0) maxEdit->setText(QString::number(maxMB, 'f', 0));
        showMsg(QStringLiteral("导入成功：%1 条排除规则。还没写入仓库，记得点「保存规则」。").arg(count), false);
    });
    connect(api, &KopiaApi::estimateChanged, this, [this]() { updateEstimateRow(); });
    connect(api, &KopiaApi::errorOccurred, this, [this](const QString& text) {
        // 保存/导入是模态对话框发起的，报错落在主窗口底部会被这扇窗挡住，这里也得显示一份
        showMsg(text, true);
    });

    updateEstimateRow();
}

void RulesDialog::showMsg(const QString& text, bool bad) {
    msg->setStyleSheet(bad ? QStringLiteral("color:#c94a37; font-size:12px;")
                           : QStringLiteral("color:#0e9c6e; font-size:12px;"));
    msg->setText(text);
    msg->show();
}

void RulesDialog::reload() {
    if (!list) return;
    const int keep = list->verticalScrollBar()->value();
    list->clear();
    const QVariantList rules = api->ignoreRules();
    for (const QVariant& rv : rules) {
        const QString rule = rv.toString();
        QListWidgetItem* item = new QListWidgetItem(list);
        item->setSizeHint(QSize(10, 28));

        QFrame* row = new QFrame(list);
        row->setObjectName(QStringLiteral("ruleRow"));
        QHBoxLayout* rh = new QHBoxLayout(row);
        rh->setContentsMargins(10, 2, 4, 2);
        rh->setSpacing(6);
        ElideLabel* text = new ElideLabel(Qt::ElideRight, row);
        QFont mono(QStringLiteral("Consolas"));
        mono.setPixelSize(12);
        text->setFont(mono);
        text->setFullText(rule);
        QPushButton* del = makeIconBtn(QStringLiteral("trash"), QStringLiteral("删掉这条规则"), row, "danger", "xxs");
        connect(del, &QPushButton::clicked, this, [this, rule]() { removeRule(rule); });
        rh->addWidget(text, 1);
        rh->addWidget(del);
        list->setItemWidget(item, row);
    }
    listEmpty->setVisible(rules.isEmpty());
    // 单文件上限跟着仓库里读回来的值（只认第一次，之后以用户输入为准）
    if (!m_maxLoaded) {
        m_maxLoaded = true;
        if (api->ignoreMaxFileMB() > 0)
            maxEdit->setText(QString::number(api->ignoreMaxFileMB(), 'f', 0));
    }
    QTimer::singleShot(0, list, [this, keep]() {
        list->verticalScrollBar()->setValue(keep);
    });
}

void RulesDialog::addRule(const QString& rule) {
    if (rule.trimmed().isEmpty()) return;
    api->addIgnoreRule(rule);      // 内部去重；加了会发 policyFilesChanged → reload
    addEdit->clear();
}

void RulesDialog::removeRule(const QString& rule) {
    api->removeIgnoreRule(rule);
}

QVariantList RulesDialog::currentRules() const {
    QVariantList rules;
    for (const QVariant& v : api->ignoreRules()) {
        const QString s = v.toString().trimmed();
        if (!s.isEmpty() && !s.startsWith(QLatin1Char('#'))) rules.append(s);
    }
    return rules;
}

void RulesDialog::save() {
    const QVariantList rules = currentRules();
    if (rules.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("提示"),
                                 QStringLiteral("规则是空的，没有可保存的内容。"));
        return;
    }
    api->saveIgnoreRules(m_host, m_user, m_path, rules, maxMbValue());
    showMsg(QStringLiteral("正在保存 %1 条规则…").arg(rules.size()), false);
}

void RulesDialog::runEstimate() {
    api->estimateSource(m_path, api->ignoreRules(), maxMbValue());
    updateEstimateRow();
}

void RulesDialog::updateEstimateRow() {
    const bool running = api->estimateRunning();
    estBtn->setText(running ? QStringLiteral("扫描中…") : QStringLiteral("预估大小"));
    estBtn->setEnabled(!running);
    const QString t = api->estimateText();
    setFullText(estText, running
        ? QStringLiteral("正在按当前规则扫描目录，目录大的话要等一会儿…")
        : (t.isEmpty() ? QStringLiteral("先保存规则，再点「预估」看这套规则能省多少") : t));
    estText->setStyleSheet(running ? QStringLiteral("color:#2b6ef2; font-size:12px;")
                                   : QStringLiteral("color:#41506a; font-size:12px;"));
}

void RulesDialog::exportRules() {
    const QString suggest = QDir(api->rulesDir()).filePath(QStringLiteral("备份排除规则-%1.json")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd"))));
    const QString file = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出排除规则"), suggest, QStringLiteral("JSON 规则 (*.json)"));
    if (file.isEmpty()) return;
    api->exportRules(file, currentRules(), maxMbValue());
    showMsg(QStringLiteral("已导出到 %1").arg(QDir::toNativeSeparators(file)), false);
}

void RulesDialog::importRules() {
    const QString file = QFileDialog::getOpenFileName(
        this, QStringLiteral("导入排除规则"), api->rulesDir(),
        QStringLiteral("规则文件 (*.json *.kopiaignore *.txt);;所有文件 (*.*)"));
    if (file.isEmpty()) return;
    api->importRules(file);
}

double RulesDialog::maxMbValue() const {
    bool ok = false;
    const double v = maxEdit->text().trimmed().toDouble(&ok);
    return ok ? v : 0.0;
}

// ---------------------------------------------------------------- 变化检测对话框

CheckDialog::CheckDialog(KopiaApi* api_, QWidget* parent)
    : QDialog(parent), api(api_) {
    setObjectName(QStringLiteral("sheet"));
    setWindowTitle(QStringLiteral("变化检测"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setFixedWidth(600);

    QVBoxLayout* v = new QVBoxLayout(this);
    v->setContentsMargins(24, 20, 24, 16);
    v->setSpacing(10);

    pathLabel = new ElideLabel(Qt::ElideMiddle, this);
    pathLabel->setFont(pixelFont(pathLabel, 13, true));
    v->addWidget(pathLabel);

    verdictBox = new QFrame(this);
    verdictBox->setObjectName(QStringLiteral("verdictBox"));
    QVBoxLayout* bv = new QVBoxLayout(verdictBox);
    bv->setContentsMargins(11, 11, 11, 11);
    verdict = new QLabel(QStringLiteral("正在扫描…"), verdictBox);
    verdict->setWordWrap(true);
    bv->addWidget(verdict);
    v->addWidget(verdictBox);

    detail = new QLabel(this);
    detail->setObjectName(QStringLiteral("bodyText"));
    detail->setWordWrap(true);
    detail->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(detail);

    bar = new QProgressBar(this);
    bar->setRange(0, 0);
    bar->setTextVisible(false);
    bar->setFixedHeight(3);
    v->addWidget(bar);

    QLabel* note = new QLabel(QStringLiteral(
        "说明：这里比的是「文件数量、总体积、最新修改时间」三项，能给到明确结论但不逐条列文件名。"
        "想 100% 确认就点「立即快照」，没改动的文件不会重复上传。"), this);
    note->setObjectName(QStringLiteral("dim"));
    note->setWordWrap(true);
    v->addWidget(note);

    v->addStretch(1);

    QHBoxLayout* foot = new QHBoxLayout;
    foot->setSpacing(8);
    QPushButton* waitBtn = makeBtn(QStringLiteral("先不备份"), this);
    QPushButton* rulesB = makeBtn(QStringLiteral("看排除规则…"), this, "ghost");
    snapBtn = makeBtn(QStringLiteral("立即快照"), this, "primary");
    foot->addStretch(1);
    foot->addWidget(waitBtn);
    foot->addWidget(rulesB);
    foot->addWidget(snapBtn);
    v->addLayout(foot);

    connect(waitBtn, &QPushButton::clicked, this, [this]() { done(QDialog::Rejected); });
    connect(rulesB, &QPushButton::clicked, this, [this]() { done(2); });
    connect(snapBtn, &QPushButton::clicked, this, [this]() { done(3); });
    connect(api, &KopiaApi::changeChanged, this, [this]() { refresh(); });

    refresh();
}

void CheckDialog::refresh() {
    setFullText(pathLabel, QDir::toNativeSeparators(api->selectedPath()));

    const bool running = api->changeRunning();
    // 扫描中一律显示“进行中”，不拿上一次的结论充数
    const QString tone = running ? QStringLiteral("blue")
                                 : (api->changeHasChange() ? QStringLiteral("amber")
                                                            : QStringLiteral("green"));
    verdictBox->setProperty("tone", tone);
    verdictBox->style()->unpolish(verdictBox);
    verdictBox->style()->polish(verdictBox);
    verdict->setText(running ? QStringLiteral("正在扫描，目录多的话要等一会儿…")
                             : api->changeVerdict());
    detail->setText(running ? QString() : api->changeDetail());
    detail->setVisible(!running && !api->changeDetail().isEmpty());
    bar->setVisible(running);
    snapBtn->setEnabled(!running && !api->snapshotRunning() && !api->selectedPath().isEmpty());

    // 结论出来后内容变多，窗口只长不缩
    if (sizeHint().height() > height())
        resize(width(), sizeHint().height());
}

// ---------------------------------------------------------------- 浏览 / 部分恢复

SnapshotBrowseDialog::SnapshotBrowseDialog(KopiaApi* api_, const QString& snapshotId,
                                           const QString& rootObj, QWidget* parent)
    : QDialog(parent), api(api_) {
    setObjectName(QStringLiteral("sheet"));
    setWindowTitle(QStringLiteral("浏览备份内容"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setFixedWidth(640);
    resize(640, 560);

    m_lastDir = appValue(QStringLiteral("backupLastRestoreDir"));

    QVBoxLayout* v = new QVBoxLayout(this);
    v->setContentsMargins(24, 20, 24, 18);
    v->setSpacing(8);

    pathLabel = new ElideLabel(Qt::ElideMiddle, this);
    pathLabel->setFont(pixelFont(pathLabel, 13, true));
    v->addWidget(pathLabel);

    summaryLabel = new QLabel(this);
    summaryLabel->setObjectName(QStringLiteral("hint"));
    v->addWidget(summaryLabel);

    QFrame* box = new QFrame(this);
    box->setObjectName(QStringLiteral("listBox"));
    box->setMinimumHeight(360);
    QGridLayout* gl = new QGridLayout(box);
    gl->setContentsMargins(6, 6, 6, 6);
    list = new QListWidget(box);
    list->setObjectName(QStringLiteral("browseList"));
    list->setSelectionMode(QAbstractItemView::NoSelection);
    list->setFocusPolicy(Qt::NoFocus);
    gl->addWidget(list, 0, 0);
    listEmpty = new QLabel(QStringLiteral("这个文件夹是空的"), box);
    listEmpty->setObjectName(QStringLiteral("dim"));
    listEmpty->setAlignment(Qt::AlignCenter);
    gl->addWidget(listEmpty, 0, 0);
    v->addWidget(box, 1);

    QHBoxLayout* row = new QHBoxLayout;
    row->setSpacing(8);
    upBtn = makeBtn(QStringLiteral("返回上级"), this);
    QPushButton* restoreHereBtn = makeBtn(QStringLiteral("恢复当前文件夹"), this, "primary");
    QPushButton* closeBtn = makeBtn(QStringLiteral("关闭"), this);
    row->addWidget(upBtn);
    row->addWidget(restoreHereBtn);
    row->addStretch(1);
    row->addWidget(closeBtn);
    v->addLayout(row);

    connect(upBtn, &QPushButton::clicked, this, [this]() { api->browseBack(); });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::close);
    connect(restoreHereBtn, &QPushButton::clicked, this, [this]() { restoreItem(QString(), false); });
    connect(api, &KopiaApi::browseChanged, this, [this]() { reload(); });

    api->browseSnapshot(snapshotId, rootObj);
}

SnapshotBrowseDialog::~SnapshotBrowseDialog() {
    // 关掉浏览时清空浏览状态，避免影响主窗口下一次操作
    if (api) api->browseClose();
}

QWidget* SnapshotBrowseDialog::makeRow(const QVariantMap& m) {
    const QString name = m.value(QStringLiteral("name")).toString();
    const QString obj = m.value(QStringLiteral("obj")).toString();
    const bool isDir = m.value(QStringLiteral("isDir")).toBool();

    PickRow* row = new PickRow("browseRow", list);
    QHBoxLayout* rh = new QHBoxLayout(row);
    rh->setContentsMargins(10, 0, 8, 0);
    rh->setSpacing(8);
    rh->addWidget(makePill(row, isDir ? QStringLiteral("blue") : QStringLiteral("gray"),
                            isDir ? QStringLiteral("目录") : QStringLiteral("文件")));
    ElideLabel* nameLabel = new ElideLabel(Qt::ElideRight, row);
    nameLabel->setFullText(name);
    nameLabel->setMinimumWidth(60);
    rh->addWidget(nameLabel, 1);
    QLabel* sizeLabel = new QLabel(m.value(QStringLiteral("sizeText")).toString(), row);
    sizeLabel->setObjectName(QStringLiteral("cardSub"));
    rh->addWidget(sizeLabel);

    if (isDir) {
        QPushButton* enterB = makeIconBtn(QStringLiteral("chev-right"), QStringLiteral("进入这个文件夹"), row, "", "tiny");
        connect(enterB, &QPushButton::clicked, this, [this, name, obj]() {
            api->browseEnter(name, obj);
        });
        rh->addWidget(enterB, 0, Qt::AlignVCenter);
    }
    QPushButton* restoreB = makeBtn(isDir ? QStringLiteral("恢复此文件夹")
                                          : QStringLiteral("恢复这个文件"), row, "", "tiny");
    connect(restoreB, &QPushButton::clicked, this, [this, name, isDir]() {
        restoreItem(name, isDir);
    });
    rh->addWidget(restoreB, 0, Qt::AlignVCenter);
    trackHover(row, this);

    // 点整行：文件夹进入（对齐 QML）；文件没有整行动作
    if (isDir) {
        row->onClick = [this, name, obj]() { api->browseEnter(name, obj); };
    } else {
        row->setCursor(Qt::ArrowCursor);
    }
    return row;
}

void SnapshotBrowseDialog::reload() {
    setFullText(pathLabel, api->browsePathText().isEmpty() ? QStringLiteral("根目录")
                                                           : api->browsePathText());
    summaryLabel->setText(api->browseLoading() ? QStringLiteral("正在读取…") : api->browseSummary());
    upBtn->setEnabled(!api->browseAtRoot());

    const int keep = list->verticalScrollBar()->value();
    list->clear();
    const QVariantList entries = api->browseEntries();
    for (const QVariant& ve : entries) {
        QListWidgetItem* item = new QListWidgetItem(list);
        item->setSizeHint(QSize(10, 40));
        list->setItemWidget(item, makeRow(ve.toMap()));
    }
    // 空态标签和列表叠在同一个格子里，谁该显示就显示谁
    listEmpty->setVisible(entries.isEmpty() && !api->browseLoading());
    QTimer::singleShot(0, list, [this, keep]() {
        list->verticalScrollBar()->setValue(keep);
    });
}

void SnapshotBrowseDialog::restoreItem(const QString& name, bool isDir) {
    // 先讲清楚会落到哪、重名了怎么办，再去选文件夹
    const QString tip = isDir
        ? QStringLiteral("把「%1」这个文件夹整份恢复到指定位置，落地为 目标\\%1；"
                         "目标里已有同名文件夹时会自动加「-还原-时间」后缀，不会覆盖。").arg(name)
        : QStringLiteral("把这个文件恢复到你指定的文件夹；如果里面已有同名文件，会自动改名，不会覆盖。");
    if (!Ui::confirm(this, isDir ? QStringLiteral("恢复这个文件夹") : QStringLiteral("恢复单个文件"),
                     tip + QStringLiteral("\n\n选择目标文件夹？"), QStringLiteral("选择文件夹"))) {
        return;
    }
    QString start = m_lastDir;
    if (start.isEmpty() || !QFileInfo(start).exists()) start.clear();
    const QString target = QFileDialog::getExistingDirectory(this, QStringLiteral("恢复到哪个文件夹"), start);
    if (target.isEmpty()) return;

    m_lastDir = target;
    saveAppValue(QStringLiteral("backupLastRestoreDir"), target);
    api->restorePartial(QDir::fromNativeSeparators(target), !isDir, name);
    close();   // 恢复进度在主窗口右卡的进度卡里看
}
