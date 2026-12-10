#include "BackupDialog.h"
#include "kopiaapi.h"
#include "version.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QStackedWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QProgressBar>
#include <QListWidget>
#include <QComboBox>
#include <QScrollBar>
#include <QFrame>
#include <QTimer>
#include <QFileDialog>
#include <QMessageBox>
#include <QInputDialog>
#include <QFontMetrics>
#include <QMenu>
#include <QAction>
#include <QSettings>
#include <QDir>
#include <QFileInfo>
#include <QDateTime>
#include <QApplication>
#include <QPixmap>
#include <QStringList>
#include <QColor>
#include <functional>
#include <memory>

// 界面里列路径的地方都窄，完整路径塞不下；只留最后两段，靠 tooltip 看全路径
static QString shortSrcPath(const QString& p) {
    const QStringList parts = p.split(QLatin1Char('/'), QString::SkipEmptyParts);
    if (parts.size() <= 3)
        return p;
    return QStringLiteral("…/%1/%2").arg(parts.at(parts.size() - 2), parts.last());
}

// ---------------------------------------------------------------- 常量

static const char* kRoleHost = "host";
static const char* kRoleUser = "user";
static const char* kRolePath = "path";
static const char* kRoleSnapId = "snapId";
static const char* kRoleRootId = "rootId";

static QString appValue(const QString& key) {
    QSettings st(QStringLiteral("MyCompany"), QStringLiteral("RestReminderApp"));
    return st.value(key).toString();
}

static void saveAppValue(const QString& key, const QString& value) {
    QSettings st(QStringLiteral("MyCompany"), QStringLiteral("RestReminderApp"));
    st.setValue(key, value);
}

// 造一张白卡片，body 是卡片内部纵向布局，外面自己往里塞控件
static QFrame* newCard(QWidget* parent, QVBoxLayout** body) {
    QFrame* card = new QFrame(parent);
    card->setObjectName(QStringLiteral("card"));
    QVBoxLayout* v = new QVBoxLayout(card);
    v->setContentsMargins(14, 14, 14, 12);
    v->setSpacing(10);
    if (body) *body = v;
    return card;
}

// 页头：大标题 + 一句副标题
static QWidget* newPageHeader(QWidget* parent, const QString& title, const QString& sub) {
    QWidget* head = new QWidget(parent);
    QVBoxLayout* v = new QVBoxLayout(head);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(3);
    QLabel* t = new QLabel(title, head);
    t->setObjectName(QStringLiteral("pageTitle"));
    QLabel* s = new QLabel(sub, head);
    s->setObjectName(QStringLiteral("pageSub"));
    v->addWidget(t);
    v->addWidget(s);
    return head;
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
    setMinimumSize(1150, 760);
    resize(1340, 890);

    api = new KopiaApi(this);

    applyTheme();
    buildUi();
    wireApi();

    // 上次恢复到的文件夹，下次直接从这里开始
    m_lastRestoreDir = appValue(QStringLiteral("backupLastRestoreDir"));

    updateSidebar();
    setStatusText(QStringLiteral("正在启动备份服务…"));

    api->boot();   // 拉起源码里的 kopia server（127.0.0.1 随机端口）

    // 调试钩子：RR_BACKUP_PAGE=1/2 打开后直接切到规则页 / 任务页，不设置就没有任何影响
    const int startPage = qEnvironmentVariableIntValue("RR_BACKUP_PAGE");
    if (startPage > 0)
        QTimer::singleShot(2500, this, [this, startPage]() { switchPage(startPage); });
}

BackupDialog::~BackupDialog() = default;

// ---------------------------------------------------------------- 主题

void BackupDialog::applyTheme() {
    setStyleSheet(QStringLiteral(R"QSS(
QDialog { background:#f4f6fa; }
QWidget#content { background:#f4f6fa; }
QLabel { color:#1c2430; font-family:"Microsoft YaHei"; font-size:16px; }
QLabel#pageTitle { font-size:26px; font-weight:bold; color:#1c2430; }
QLabel#pageSub { font-size:15px; color:#8494a8; }
QLabel#cardTitle { font-size:19px; font-weight:bold; }
QLabel#hint { font-size:15px; color:#8494a8; }
QLabel#mono { font-family:Consolas; font-size:15px; color:#41506a; }
QFrame#card { background:#ffffff; border:1px solid #e4eaf3; border-radius:12px; }
QFrame#side { background:#101a2b; border:none; }
QFrame#statusCard { background:#16233a; border:none; border-radius:9px; }
QFrame#softRow { background:#f7f9fc; border:1px solid #e6ecf6; border-radius:9px; }
QFrame#sep { background:#eef2f8; border:none; }
QLabel#sideTitle { color:#ffffff; font-size:18px; font-weight:bold; }
QLabel#sideSub { color:#66799a; font-size:13px; }
QLabel#sideState { color:#dbe4f0; font-size:15px; }
QLabel#sidePath { color:#66799a; font-size:13px; }
QLabel#sideVer { color:#3f4f68; font-size:12px; }
QPushButton#nav { background:transparent; border:none; border-radius:8px; text-align:left;
                  padding-left:22px; color:#9fb0c8; font-size:17px; font-family:"Microsoft YaHei"; }
QPushButton#nav:hover { background:#16233a; }
QPushButton#nav:checked { background:#1b2b45; color:#ffffff; font-weight:bold; }
QPushButton#nav:disabled { color:#3f4f68; }
QPushButton { background:#ffffff; border:1px solid #dbe3ee; border-radius:7px;
              padding:9px 20px; color:#2b3a4d; font-family:"Microsoft YaHei"; font-size:16px; }
QPushButton:hover { background:#f2f6fd; }
QPushButton:pressed { background:#e8f0fd; }
QPushButton:disabled { background:#eef1f6; color:#a4b0c0; border-color:#e9edf3; }
QPushButton#primary { background:#2b6ef2; border:1px solid #2b6ef2; color:#ffffff; }
QPushButton#primary:hover { background:#1f5fdb; border-color:#1f5fdb; }
QPushButton#primary:disabled { background:#c4d6f8; border-color:#c4d6f8; color:#ffffff; }
QPushButton#danger { color:#d24b47; border-color:#f0c9c7; }
QPushButton#danger:hover { background:#fdf0f0; }
QPushButton#danger:disabled { color:#cdb8b6; border-color:#f2e7e6; background:#fbf9f9; }
QPushButton#ghost { background:transparent; border:1px solid transparent; color:#9fb0c8; }
QPushButton#ghost:hover { background:#16233a; color:#ffffff; }
QPushButton#tiny { padding:4px 12px; font-size:14px; }
QPushButton#iconBtn { padding:0; font-size:19px; }
QLineEdit, QPlainTextEdit, QSpinBox, QDoubleSpinBox {
    background:#ffffff; border:1px solid #dbe3ee; border-radius:7px;
    padding:8px 12px; color:#1c2430; font-family:"Microsoft YaHei"; font-size:16px;
    selection-background-color:#cfe0fd; selection-color:#1c2430; }
QLineEdit:focus, QPlainTextEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus { border-color:#2b6ef2; }
QComboBox { background:#ffffff; border:1px solid #dbe3ee; border-radius:7px;
            padding:7px 10px; color:#1c2430; font-family:"Microsoft YaHei"; font-size:16px; }
QComboBox:hover { border-color:#c3d2e8; }
QComboBox:focus { border-color:#2b6ef2; }
QComboBox:disabled { background:#eef1f6; color:#a4b0c0; }
QComboBox::drop-down { border:none; width:32px; }
QComboBox::down-arrow { image:url(:/RestReminder/Resources/arrow-down.png); width:12px; height:12px; }
QComboBox QAbstractItemView { background:#ffffff; border:1px solid #e4eaf3; border-radius:8px;
                              selection-background-color:#eef4ff; selection-color:#1c2430;
                              outline:none; padding:5px; font-family:"Microsoft YaHei"; font-size:16px; }
QTableWidget { background:#ffffff; border:1px solid #e4eaf3; border-radius:10px;
               gridline-color:transparent; font-family:"Microsoft YaHei"; font-size:16px;
               alternate-background-color:#fafbfd;
               selection-background-color:#eef4ff; selection-color:#1c2430; }
QTableWidget::item { padding-left:10px; padding-right:8px; border-bottom:1px solid #f4f7fb; }
QHeaderView::section { background:#f7f9fd; border:none; border-bottom:1px solid #eef2f8;
                       padding:9px 12px; color:#6b7a8d; font-size:15px; font-weight:bold; }
QTableCornerButton::section { background:#f7f9fd; border:none; }
QListWidget { background:#ffffff; border:1px solid #e4eaf3; border-radius:10px;
              font-family:"Microsoft YaHei"; font-size:16px;
              selection-background-color:#eef4ff; selection-color:#1c2430; }
QListWidget::item { padding:8px 12px; border-bottom:1px solid #f4f7fb; }
QProgressBar { background:#eef2f8; border:none; border-radius:3px; }
QProgressBar::chunk { background:#2b6ef2; border-radius:3px; }
QScrollBar:vertical { background:transparent; width:9px; margin:0; }
QScrollBar::handle:vertical { background:#cfd8e6; border-radius:4px; min-height:26px; }
QScrollBar::handle:vertical:hover { background:#b3c0d4; }
QScrollBar::add-line, QScrollBar::sub-line { height:0; width:0; }
QScrollBar::add-page, QScrollBar::sub-page { background:transparent; }
QCheckBox { font-family:"Microsoft YaHei"; font-size:16px; color:#1c2430; }
QMenu { background:#ffffff; border:1px solid #e4eaf3; border-radius:8px; padding:6px; }
QMenu::item { padding:7px 24px; border-radius:6px; color:#1c2430; font-family:"Microsoft YaHei"; font-size:16px; }
QMenu::item:selected { background:#eef4ff; }
QMenu::separator { height:1px; background:#eef2f8; margin:5px 8px; }
QToolTip { background:#1b2b45; color:#ffffff; border:none; padding:4px 8px; }
)QSS"));
}

// ---------------------------------------------------------------- 搭界面

void BackupDialog::buildUi() {
    QHBoxLayout* root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    root->addWidget(buildSidebar());
    root->addWidget(buildContent(), 1);
}

QWidget* BackupDialog::buildSidebar() {
    QFrame* side = new QFrame(this);
    side->setObjectName(QStringLiteral("side"));
    side->setFixedWidth(268);

    QVBoxLayout* v = new QVBoxLayout(side);
    v->setContentsMargins(18, 18, 18, 16);
    v->setSpacing(0);

    // 品牌行
    QHBoxLayout* head = new QHBoxLayout;
    head->setSpacing(10);
    QLabel* logo = new QLabel(side);
    logo->setFixedSize(38, 38);
    QPixmap pm(QStringLiteral(":/RestReminder/Resources/backup-logo.png"));
    if (!pm.isNull())
        logo->setPixmap(pm.scaled(38, 38, Qt::KeepAspectRatio, Qt::SmoothTransformation));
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

    // 导航
    const QStringList names = QStringList()
        << QStringLiteral("备份") << QStringLiteral("排除规则") << QStringLiteral("任务");

    for (int i = 0; i < names.size(); ++i) {
        if (i > 0) v->addSpacing(4);
        QPushButton* b = new QPushButton(names.at(i), side);
        b->setObjectName(QStringLiteral("nav"));
        b->setCheckable(true);
        b->setFixedHeight(46);
        b->setCursor(Qt::PointingHandCursor);
        if (i > 0) b->setToolTip(QStringLiteral("先连接仓库才能打开"));
        connect(b, &QPushButton::clicked, this, [this, i]() { switchPage(i); });
        v->addWidget(b);
        navButtons.append(b);
    }
    navButtons.at(0)->setChecked(true);

    v->addStretch(1);

    // 状态卡
    QFrame* sc = new QFrame(side);
    sc->setObjectName(QStringLiteral("statusCard"));
    sc->setFixedHeight(106);
    QVBoxLayout* sv = new QVBoxLayout(sc);
    sv->setContentsMargins(12, 10, 12, 10);
    sv->setSpacing(5);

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

    repoPathLabel = new QLabel(QStringLiteral("请先连接一个仓库"), sc);
    repoPathLabel->setObjectName(QStringLiteral("sidePath"));
    repoPathLabel->setWordWrap(false);
    repoPathLabel->setFixedHeight(40);
    repoPathLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    sv->addWidget(repoPathLabel);
    v->addWidget(sc);

    v->addSpacing(10);

    disconnectBtn = new QPushButton(QStringLiteral("断开连接"), side);
    disconnectBtn->setObjectName(QStringLiteral("ghost"));
    disconnectBtn->setFixedHeight(38);
    disconnectBtn->setCursor(Qt::PointingHandCursor);
    connect(disconnectBtn, &QPushButton::clicked, this, [this]() {
        api->disconnectRepository();
        setStatusText(QStringLiteral("正在断开仓库…"));
    });
    v->addWidget(disconnectBtn);

    v->addSpacing(6);

    QLabel* ver = new QLabel(QStringLiteral("v" APP_VERSION_STR), side);
    ver->setObjectName(QStringLiteral("sideVer"));
    ver->setAlignment(Qt::AlignCenter);
    v->addWidget(ver);

    return side;
}

QWidget* BackupDialog::buildContent() {
    QWidget* content = new QWidget(this);
    content->setObjectName(QStringLiteral("content"));

    QVBoxLayout* v = new QVBoxLayout(content);
    v->setContentsMargins(22, 18, 22, 14);
    v->setSpacing(10);

    stack = new QStackedWidget(content);
    stack->addWidget(buildBackupPage());
    stack->addWidget(buildRulesPage());
    stack->addWidget(buildTasksPage());
    v->addWidget(stack, 1);

    opBar = new QProgressBar(content);
    opBar->setRange(0, 0);
    opBar->setTextVisible(false);
    opBar->setFixedHeight(6);
    opBar->hide();
    v->addWidget(opBar);

    opLabel = new QLabel(QString(), content);
    opLabel->setWordWrap(true);
    opLabel->hide();
    v->addWidget(opLabel);

    srcHint = new QLabel(QStringLiteral("准备就绪"), content);
    srcHint->setObjectName(QStringLiteral("hint"));
    srcHint->setWordWrap(true);
    srcHint->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(srcHint);

    return content;
}

QWidget* BackupDialog::buildConnectCard() {
    QVBoxLayout* body = nullptr;
    QFrame* card = newCard(this, &body);

    QLabel* t = new QLabel(QStringLiteral("连接仓库"), card);
    t->setObjectName(QStringLiteral("cardTitle"));
    body->addWidget(t);

    QLabel* sub = new QLabel(QStringLiteral("仓库可以放在网络共享，也可以放在本地磁盘"), card);
    sub->setObjectName(QStringLiteral("pageSub"));
    body->addWidget(sub);

    QGridLayout* g = new QGridLayout;
    g->setHorizontalSpacing(10);
    g->setVerticalSpacing(9);

    QLabel* l1 = new QLabel(QStringLiteral("位置"), card);
    l1->setFixedWidth(48);
    repoEdit = new QLineEdit(card);
    repoEdit->setPlaceholderText(QStringLiteral("\\\\DESKTOP-A09CSQC\\资料备份 或 D:\\备份仓库"));
    QString lastRepo = appValue(QStringLiteral("backupRepoPath"));
    if (!lastRepo.isEmpty()) repoEdit->setText(lastRepo);

    QPushButton* browseBtn = new QPushButton(QStringLiteral("浏览…"), card);
    browseBtn->setToolTip(QStringLiteral("选一个文件夹作为仓库位置，网络共享也能选"));
    browseBtn->setFixedWidth(96);

    g->addWidget(l1, 0, 0);
    g->addWidget(repoEdit, 0, 1);
    g->addWidget(browseBtn, 0, 2);

    connect(browseBtn, &QPushButton::clicked, this, [this]() {
        QString start = appValue(QStringLiteral("backupRepoDir"));
        if (start.isEmpty() || !QDir(start).exists()) start = QDir::homePath();
        const QString dir = QFileDialog::getExistingDirectory(
                    this, QStringLiteral("选择仓库所在的文件夹"), start);
        if (dir.isEmpty()) return;
        repoEdit->setText(QDir::toNativeSeparators(dir));
        saveAppValue(QStringLiteral("backupRepoDir"), dir);
    });

    QLabel* l2 = new QLabel(QStringLiteral("密码"), card);
    l2->setFixedWidth(48);
    passEdit = new QLineEdit(card);
    passEdit->setEchoMode(QLineEdit::Password);
    passEdit->setPlaceholderText(QStringLiteral("密码只用于这次连接，不会写进配置"));
    g->addWidget(l2, 1, 0);
    g->addWidget(passEdit, 1, 1, 1, 2);   // 跨到浏览按钮那一列的右边，两行右边缘对齐
    body->addLayout(g);

    QHBoxLayout* btns = new QHBoxLayout;
    btns->setSpacing(8);
    QPushButton* connectBtn = new QPushButton(QStringLiteral("连接已有仓库"), card);
    connectBtn->setObjectName(QStringLiteral("primary"));
    connectBtn->setDefault(true);
    // 在位置框或密码框里按回车都能直接连
    connect(repoEdit, &QLineEdit::returnPressed, connectBtn, &QPushButton::click);
    connect(passEdit, &QLineEdit::returnPressed, connectBtn, &QPushButton::click);
    QPushButton* createBtn = new QPushButton(QStringLiteral("初始化新仓库"), card);
    btns->addWidget(connectBtn);
    btns->addWidget(createBtn);
    btns->addStretch(1);
    body->addLayout(btns);

    QLabel* tip = new QLabel(QStringLiteral("提示：网络共享地址要写 UNC 形式（两个反斜杠开头）；初始化会在该目录建一套新的备份仓库，不影响目录里其它文件。"), card);
    tip->setObjectName(QStringLiteral("hint"));
    tip->setWordWrap(true);
    body->addWidget(tip);

    connect(connectBtn, &QPushButton::clicked, this, [this]() {
        const QString path = repoEdit->text().trimmed();
        const QString pass = passEdit->text();
        if (path.isEmpty() || pass.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("提示"),
                                     QStringLiteral("仓库位置和密码都要填。"));
            return;
        }
        beginOp(QStringLiteral("正在连接仓库…"));
        api->connectRepository(path, pass);
        passEdit->clear();
    });

    connect(createBtn, &QPushButton::clicked, this, [this]() {
        const QString path = repoEdit->text().trimmed();
        const QString pass = passEdit->text();
        if (path.isEmpty() || pass.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("提示"),
                                     QStringLiteral("仓库位置和密码都要填。"));
            return;
        }
        if (QMessageBox::question(this, QStringLiteral("初始化新仓库"),
                                  QStringLiteral("将在\n%1\n新建一套备份仓库，目录里原有的其它文件不受影响。继续？").arg(path))
            != QMessageBox::Yes) {
            return;
        }
        beginOp(QStringLiteral("正在初始化仓库…"));
        api->createRepository(path, pass);
        passEdit->clear();
    });

    return card;
}

// 备份页：左边挑要备份的目录，右边看这个目录的快照并直接恢复
// （跟 QML 版把它们放一页是一个思路，省得来回切页）
QWidget* BackupDialog::buildBackupPage() {
    QWidget* page = new QWidget(this);
    QVBoxLayout* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(12);

    // 仓库没连上时才显示，连上后由 updateSidebar() 隐藏
    connectCard = buildConnectCard();
    v->addWidget(connectCard);

    QWidget* left = buildSourcePage();
    QWidget* right = buildSnapshotPage();
    left->setMinimumWidth(480);

    QHBoxLayout* cols = new QHBoxLayout;
    cols->setSpacing(14);
    cols->addWidget(left, 5);
    cols->addWidget(right, 5);
    v->addLayout(cols, 1);

    return page;
}

QWidget* BackupDialog::buildSourcePage() {
    QWidget* page = new QWidget(this);
    QVBoxLayout* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);

    // 页头
    QHBoxLayout* head = new QHBoxLayout;
    head->addWidget(newPageHeader(page, QStringLiteral("备份源"),
                                  QStringLiteral("勾选要备份的目录，顺序就是备份顺序")), 1);
    refreshBtn = new QPushButton(QStringLiteral("刷新"), page);
    refreshBtn->setToolTip(QStringLiteral("重新读取备份源和快照列表"));
    head->addWidget(refreshBtn, 0, Qt::AlignBottom);
    v->addLayout(head);

    connect(refreshBtn, &QPushButton::clicked, this, [this]() {
        api->refreshSources();
        setStatusText(QStringLiteral("正在刷新列表…"));
    });

    QVBoxLayout* body = nullptr;
    QFrame* card = newCard(page, &body);
    v->addWidget(card, 1);

    srcTable = new QTableWidget(card);
    srcTable->setColumnCount(4);
    srcTable->setHorizontalHeaderLabels(QStringList()
        << QStringLiteral("要备份的目录") << QStringLiteral("上次备份")
        << QStringLiteral("大小") << QStringLiteral("文件数"));
    srcTable->verticalHeader()->setVisible(false);
    srcTable->verticalHeader()->setDefaultSectionSize(44);
    srcTable->horizontalHeader()->setFixedHeight(40);
    srcTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    srcTable->setSelectionMode(QAbstractItemView::SingleSelection);
    srcTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    srcTable->setAlternatingRowColors(true);
    srcTable->setShowGrid(false);
    srcTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    // 后三列按内容自适应会把目录列压没，改成固定宽度，宁可路径省略也不让列跳动
    srcTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    srcTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    srcTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
    srcTable->setColumnWidth(1, 112);
    srcTable->setColumnWidth(2, 82);
    srcTable->setColumnWidth(3, 88);
    // 数字右对齐，表头也跟着右对齐，不然表头和数据错位
    srcTable->horizontalHeaderItem(2)->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    srcTable->horizontalHeaderItem(3)->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    srcTable->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    srcTable->setContextMenuPolicy(Qt::CustomContextMenu);
    body->addWidget(srcTable, 1);

    // 空列表时给一句话，不然整片留白不知道下一步点哪
    srcEmptyHint = new QLabel(
        QStringLiteral("还没有备份源。点下面的「添加目录…」，挑一个要备份的文件夹。"), card);
    srcEmptyHint->setObjectName(QStringLiteral("hint"));
    srcEmptyHint->setAlignment(Qt::AlignCenter);
    srcEmptyHint->setWordWrap(true);
    body->addWidget(srcEmptyHint);

    checkLabel = new QLabel(page);
    checkLabel->setWordWrap(true);
    checkLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    checkLabel->setStyleSheet(QStringLiteral(
        "color:#3c4a5e; background:#f4f9ff; border:1px solid #dbe9fd; border-radius:9px; padding:9px;"));
    checkLabel->hide();
    body->addWidget(checkLabel);

    checkBar = new QProgressBar(page);
    checkBar->setRange(0, 0);
    checkBar->setTextVisible(false);
    checkBar->setFixedHeight(6);
    checkBar->hide();
    body->addWidget(checkBar);

    // 左栏窄，按钮分两行：上排是动作，下排是排序和删除
    QHBoxLayout* row1 = new QHBoxLayout;
    row1->setSpacing(8);
    addBtn = new QPushButton(QStringLiteral("添加目录…"), page);
    snapNowBtn = new QPushButton(QStringLiteral("立即备份"), page);
    snapNowBtn->setObjectName(QStringLiteral("primary"));
    checkBtn = new QPushButton(QStringLiteral("检查变化"), page);
    row1->addWidget(addBtn, 1);
    row1->addWidget(snapNowBtn, 1);
    row1->addWidget(checkBtn, 1);
    body->addLayout(row1);

    QHBoxLayout* row = new QHBoxLayout;
    row->setSpacing(8);
    delSrcBtn = new QPushButton(QStringLiteral("删除源"), page);
    delSrcBtn->setObjectName(QStringLiteral("danger"));

    upBtn = new QPushButton(QStringLiteral("↑"), page);
    downBtn = new QPushButton(QStringLiteral("↓"), page);
    topBtn = new QPushButton(QStringLiteral("置顶"), page);
    bottomBtn = new QPushButton(QStringLiteral("置底"), page);
    upBtn->setObjectName(QStringLiteral("iconBtn"));
    downBtn->setObjectName(QStringLiteral("iconBtn"));
    upBtn->setFixedWidth(42);
    downBtn->setFixedWidth(42);
    upBtn->setToolTip(QStringLiteral("上移一位"));
    downBtn->setToolTip(QStringLiteral("下移一位"));
    topBtn->setToolTip(QStringLiteral("移到最上面"));
    bottomBtn->setToolTip(QStringLiteral("移到最下面"));

    row->addWidget(upBtn);
    row->addWidget(downBtn);
    row->addWidget(topBtn);
    row->addWidget(bottomBtn);
    row->addStretch(1);
    row->addWidget(delSrcBtn);
    body->addLayout(row);

    // ---- 交互
    connect(addBtn, &QPushButton::clicked, this, [this]() {
        const QString dir = QFileDialog::getExistingDirectory(
            this, QStringLiteral("选择要备份的目录"),
            appValue(QStringLiteral("backupAddDir")));
        if (dir.isEmpty()) return;
        saveAppValue(QStringLiteral("backupAddDir"), dir);
        api->addSource(QDir::fromNativeSeparators(dir));
        setStatusText(QStringLiteral("已添加备份源：%1").arg(dir));
    });

    connect(srcTable, &QTableWidget::itemSelectionChanged, this, [this]() {
        if (m_updatingTable) return;
        QString h, u, p;
        if (!currentSource(&h, &u, &p)) { updateButtons(); return; }

        // 规则页的下拉框跟着走，两边始终指着同一个源
        if (rulesSourceCombo) {
            for (int i = 0; i < rulesSourceCombo->count(); ++i) {
                if (rulesSourceCombo->itemData(i).toMap().value(QStringLiteral("path")).toString() == p) {
                    if (rulesSourceCombo->currentIndex() != i) {
                        m_fillingRulesCombo = true;
                        rulesSourceCombo->setCurrentIndex(i);
                        m_fillingRulesCombo = false;
                        m_rulesComboPrev = i;
                    }
                    break;
                }
            }
        }

        if (api->selectedPath() == p) {
            // KopiaApi 拉完源列表后自己会选中第一条并加载快照，这里只补规则，避免重复请求
            api->loadIgnoreRules(h, u, p);
            snapTitle->setText(QStringLiteral("当前快照源：%1").arg(p));
            updateButtons();
            return;
        }
        api->selectSource(h, u, p);      // 内部会顺带加载这条源的快照
        api->loadIgnoreRules(h, u, p);
        snapTitle->setText(QStringLiteral("当前快照源：%1").arg(p));
        updateButtons();
    });

    connect(srcTable, &QTableWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QTableWidgetItem* it = srcTable->itemAt(pos);
        if (!it) return;
        srcTable->selectRow(it->row());
        QString h, u, p;
        if (!currentSource(&h, &u, &p)) return;

        const int row = srcTable->currentRow();
        const int last = srcTable->rowCount() - 1;

        QMenu menu(this);
        QAction* aMoveUp = menu.addAction(QStringLiteral("上移一位"));
        QAction* aMoveDown = menu.addAction(QStringLiteral("下移一位"));
        QAction* aMoveTop = menu.addAction(QStringLiteral("移到最上面"));
        QAction* aMoveBottom = menu.addAction(QStringLiteral("移到最下面"));
        aMoveUp->setEnabled(row > 0);
        aMoveTop->setEnabled(row > 0);
        aMoveDown->setEnabled(row < last);
        aMoveBottom->setEnabled(row < last);
        menu.addSeparator();
        QAction* aSnap = menu.addAction(QStringLiteral("立即备份"));
        QAction* aCheck = menu.addAction(QStringLiteral("检查变化"));
        QAction* aRules = menu.addAction(QStringLiteral("编辑排除规则"));
        QAction* aPick = menu.addAction(QStringLiteral("勾选要备份的子目录…"));
        menu.addSeparator();
        QAction* aRemove = menu.addAction(QStringLiteral("删除这个源"));

        QAction* chosen = menu.exec(srcTable->viewport()->mapToGlobal(pos));
        if (!chosen) return;
        if (chosen == aMoveUp) api->moveSource(p, 0);
        else if (chosen == aMoveDown) api->moveSource(p, 1);
        else if (chosen == aMoveTop) api->moveSource(p, 2);
        else if (chosen == aMoveBottom) api->moveSource(p, 3);
        else if (chosen == aSnap) {
            beginOp(QStringLiteral("正在备份 %1 …").arg(p));
            api->snapshotNow(h, u, p);
        } else if (chosen == aCheck) {
            checkLabel->setText(QStringLiteral("正在扫描 %1 ，目录多的话要等一会儿…").arg(p));
            checkLabel->show();
            checkBar->show();
            api->checkChanges(p);
        } else if (chosen == aRules) {
            switchPage(1);
        } else if (chosen == aPick) {
            switchPage(1);
            openLocalPicker();
        } else if (chosen == aRemove) {
            if (QMessageBox::question(this, QStringLiteral("删除备份源"),
                                      QStringLiteral("从备份列表里移除\n%1\n\n已备份的快照不会删除。继续？").arg(p))
                == QMessageBox::Yes) {
                api->removeSource(h, u, p);
            }
        }
    });

    connect(snapNowBtn, &QPushButton::clicked, this, [this]() {
        QString h, u, p;
        if (!currentSource(&h, &u, &p)) {
            QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先在列表里选一个目录。"));
            return;
        }
        beginOp(QStringLiteral("正在备份 %1 …").arg(p));
        api->snapshotNow(h, u, p);
    });

    connect(checkBtn, &QPushButton::clicked, this, [this]() {
        QString h, u, p;
        if (!currentSource(&h, &u, &p)) {
            QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先在列表里选一个目录。"));
            return;
        }
        checkLabel->setText(QStringLiteral("正在扫描 %1 ，目录多的话要等一会儿…").arg(p));
        checkLabel->show();
        checkBar->show();
        api->checkChanges(p);
    });

    connect(delSrcBtn, &QPushButton::clicked, this, [this]() {
        QString h, u, p;
        if (!currentSource(&h, &u, &p)) return;
        if (QMessageBox::question(this, QStringLiteral("删除备份源"),
                                  QStringLiteral("从备份列表里移除\n%1\n\n已备份的快照不会删除。继续？").arg(p))
            != QMessageBox::Yes) return;
        api->removeSource(h, u, p);
    });

    connect(upBtn, &QPushButton::clicked, this, [this]() {
        QString h, u, p; if (!currentSource(&h, &u, &p)) return; api->moveSource(p, 0);
    });
    connect(downBtn, &QPushButton::clicked, this, [this]() {
        QString h, u, p; if (!currentSource(&h, &u, &p)) return; api->moveSource(p, 1);
    });
    connect(topBtn, &QPushButton::clicked, this, [this]() {
        QString h, u, p; if (!currentSource(&h, &u, &p)) return; api->moveSource(p, 2);
    });
    connect(bottomBtn, &QPushButton::clicked, this, [this]() {
        QString h, u, p; if (!currentSource(&h, &u, &p)) return; api->moveSource(p, 3);
    });

    updateButtons();
    return page;
}

QWidget* BackupDialog::buildSnapshotPage() {
    QWidget* page = new QWidget(this);
    QVBoxLayout* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);

    v->addWidget(newPageHeader(page, QStringLiteral("快照与恢复"),
                               QStringLiteral("挑一条历史版本，整条恢复或只找回几个文件")));

    QVBoxLayout* body = nullptr;
    QFrame* card = newCard(page, &body);
    v->addWidget(card, 1);

    snapTitle = new QLabel(QStringLiteral("当前快照源：—"), card);
    snapTitle->setObjectName(QStringLiteral("cardTitle"));
    snapTitle->setTextInteractionFlags(Qt::TextSelectableByMouse);
    body->addWidget(snapTitle);

    snapTable = new QTableWidget(card);
    snapTable->setColumnCount(4);
    snapTable->setHorizontalHeaderLabels(QStringList()
        << QStringLiteral("备份时间") << QStringLiteral("大小")
        << QStringLiteral("文件数") << QStringLiteral("说明"));
    snapTable->verticalHeader()->setVisible(false);
    snapTable->verticalHeader()->setDefaultSectionSize(44);
    snapTable->horizontalHeader()->setFixedHeight(40);
    snapTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    snapTable->setSelectionMode(QAbstractItemView::SingleSelection);
    snapTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    snapTable->setAlternatingRowColors(true);
    snapTable->setShowGrid(false);
    snapTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    snapTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    snapTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    snapTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    snapTable->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    snapTable->horizontalHeaderItem(1)->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    snapTable->horizontalHeaderItem(2)->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    snapTable->setContextMenuPolicy(Qt::CustomContextMenu);
    body->addWidget(snapTable, 1);

    snapEmptyHint = new QLabel(
        QStringLiteral("左边选中一个备份源，这里会列出它的历史快照。"), card);
    snapEmptyHint->setObjectName(QStringLiteral("hint"));
    snapEmptyHint->setAlignment(Qt::AlignCenter);
    snapEmptyHint->setWordWrap(true);
    body->addWidget(snapEmptyHint);

    QHBoxLayout* row = new QHBoxLayout;
    row->setSpacing(8);
    restoreAllBtn = new QPushButton(QStringLiteral("恢复整个快照…"), page);
    restoreAllBtn->setObjectName(QStringLiteral("primary"));
    restorePartBtn = new QPushButton(QStringLiteral("部分恢复…"), page);
    restorePartBtn->setToolTip(QStringLiteral("打开快照，只找回其中几个文件"));
    delSnapBtn = new QPushButton(QStringLiteral("删除快照"), page);
    delSnapBtn->setObjectName(QStringLiteral("danger"));
    row->addWidget(restoreAllBtn);
    row->addWidget(restorePartBtn);
    row->addStretch(1);
    row->addWidget(delSnapBtn);
    body->addLayout(row);

    QLabel* tip = new QLabel(QStringLiteral(
        "恢复：目标文件夹必须是空的，Kopia 不会覆盖已有内容。"), page);
    tip->setObjectName(QStringLiteral("hint"));
    tip->setWordWrap(true);
    body->addWidget(tip);

    // 保留份数
    QFrame* sep = new QFrame(page);
    sep->setObjectName(QStringLiteral("sep"));
    sep->setFixedHeight(1);
    body->addWidget(sep);

    QHBoxLayout* keepRow = new QHBoxLayout;
    keepRow->setSpacing(9);
    QLabel* kl = new QLabel(QStringLiteral("保留最近"), page);
    keepSpin = new QSpinBox(page);
    keepSpin->setRange(1, 50);
    keepSpin->setFixedWidth(72);
    keepSpin->setToolTip(QStringLiteral("超过这个数量的旧快照会被自动清理"));
    QLabel* ku = new QLabel(QStringLiteral("份快照"), page);
    saveKeepBtn = new QPushButton(QStringLiteral("保存"), page);
    QLabel* kh = new QLabel(QStringLiteral("块级去重：同一文件在多个快照里只存一份，多留几份不占多少空间"), page);
    kh->setObjectName(QStringLiteral("hint"));
    kh->setWordWrap(true);
    keepRow->addWidget(kl);
    keepRow->addWidget(keepSpin);
    keepRow->addWidget(ku);
    keepRow->addWidget(saveKeepBtn);
    keepRow->addStretch(1);
    body->addLayout(keepRow);
    body->addWidget(kh);

    connect(saveKeepBtn, &QPushButton::clicked, this, [this]() {
        if (!api->connected()) {
            QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先连接仓库。"));
            return;
        }
        api->saveRetention(keepSpin->value());
        setStatusText(QStringLiteral("正在保存保留策略：最近 %1 份").arg(keepSpin->value()));
    });

    connect(snapTable, &QTableWidget::itemSelectionChanged, this, [this]() { updateButtons(); });

    connect(snapTable, &QTableWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QTableWidgetItem* it = snapTable->itemAt(pos);
        if (!it) return;
        snapTable->selectRow(it->row());
        QMenu menu(this);
        QAction* aAll = menu.addAction(QStringLiteral("恢复整个快照…"));
        QAction* aPart = menu.addAction(QStringLiteral("浏览并恢复部分文件…"));
        menu.addSeparator();
        QAction* aDel = menu.addAction(QStringLiteral("删除这条快照"));
        QAction* chosen = menu.exec(snapTable->viewport()->mapToGlobal(pos));
        if (!chosen) return;
        if (chosen == aAll) restoreAllBtn->click();
        else if (chosen == aPart) restorePartBtn->click();
        else if (chosen == aDel) delSnapBtn->click();
    });

    connect(restoreAllBtn, &QPushButton::clicked, this, [this]() {
        const QString rootId = currentSnapshotRootId();
        if (rootId.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先在列表里选一条快照。"));
            return;
        }
        QString start = m_lastRestoreDir;
        if (start.isEmpty() || !QFileInfo(start).exists()) start.clear();
        const QString target = QFileDialog::getExistingDirectory(
            this, QStringLiteral("选择恢复到哪个文件夹（必须是空文件夹）"), start);
        if (target.isEmpty()) return;

        QStringList sub = QDir(target).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
        if (!sub.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("目标不是空文件夹"),
                                 QStringLiteral("Kopia 不会覆盖已有内容，请选一个空文件夹，或新建一个再选。\n\n%1").arg(target));
            return;
        }
        if (QMessageBox::question(this, QStringLiteral("开始恢复"),
                                  QStringLiteral("把整条快照恢复到\n%1\n\n开始？").arg(target)) != QMessageBox::Yes) {
            return;
        }
        m_lastRestoreDir = target;
        saveAppValue(QStringLiteral("backupLastRestoreDir"), target);
        beginOp(QStringLiteral("正在准备恢复…"));
        api->restoreSnapshot(rootId, QDir::fromNativeSeparators(target));
    });

    connect(restorePartBtn, &QPushButton::clicked, this, &BackupDialog::openBrowseDialog);

    connect(delSnapBtn, &QPushButton::clicked, this, [this]() {
        const QString id = currentSnapshotId();
        if (id.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先在列表里选一条快照。"));
            return;
        }
        if (QMessageBox::question(this, QStringLiteral("删除快照"),
                                  QStringLiteral("删除这条快照？删除后这份备份内容就找不回来了。"))
            != QMessageBox::Yes) return;
        api->deleteSnapshot(id);
    });

    updateButtons();
    return page;
}

QWidget* BackupDialog::buildRulesPage() {
    QWidget* page = new QWidget(this);
    QVBoxLayout* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);

    v->addWidget(newPageHeader(page, QStringLiteral("排除规则"),
                               QStringLiteral("命中的文件不备份，也不占仓库空间")));

    QVBoxLayout* body = nullptr;
    QFrame* card = newCard(page, &body);
    v->addWidget(card, 1);

    // 规则是按源存的，先让人看清在给哪个源配
    QHBoxLayout* srcRow = new QHBoxLayout;
    srcRow->setSpacing(10);
    QLabel* srcLabel = new QLabel(QStringLiteral("备份源"), page);
    srcLabel->setObjectName(QStringLiteral("cardTitle"));
    rulesSourceCombo = new QComboBox(page);
    rulesSourceCombo->setMinimumWidth(420);
    rulesSourceCombo->setMaximumWidth(620);
    rulesSourceCombo->setToolTip(QStringLiteral("每个备份源的排除规则是独立的，先在这里挑一个"));
    srcRow->addWidget(srcLabel);
    srcRow->addWidget(rulesSourceCombo);
    srcRow->addStretch(1);
    body->addLayout(srcRow);

    connect(rulesSourceCombo, QOverload<int>::of(&QComboBox::activated), this, [this](int) {
        if (m_fillingRulesCombo) return;
        if (m_rulesDirty) {
            const QMessageBox::StandardButton ret = QMessageBox::question(
                this, QStringLiteral("切换备份源"),
                QStringLiteral("这个源的规则还没点「保存规则」，切换后改动会丢掉。要继续吗？"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (ret != QMessageBox::Yes) {
                m_fillingRulesCombo = true;
                rulesSourceCombo->setCurrentIndex(m_rulesComboPrev);
                m_fillingRulesCombo = false;
                return;
            }
        }
        m_rulesComboPrev = rulesSourceCombo->currentIndex();
        QString h, u, p;
        if (!rulesSource(&h, &u, &p)) return;
        m_rulesDirty = false;
        api->loadIgnoreRules(h, u, p);
        setStatusText(QStringLiteral("正在读取 %1 的排除规则…").arg(shortSrcPath(p)));
    });

    rulesHint = new QLabel(QStringLiteral(
        "一行一条规则，对当前选中的备份源生效，写法与 .gitignore 一致：\n"
        "build/  排除任意层级下叫 build 的文件夹　　/xxx/  只排除源根目录下的 xxx　　*.tmp  排除所有 .tmp 文件"), page);
    rulesHint->setObjectName(QStringLiteral("hint"));
    rulesHint->setWordWrap(true);
    body->addWidget(rulesHint);

    // 常用预设
    QHBoxLayout* presetRow = new QHBoxLayout;
    presetRow->setSpacing(6);
    auto preset = [this](const QStringList& list) {
        QString text = rulesEdit->toPlainText();
        for (const QString& r : list) {
            bool exists = false;
            const QStringList cur = text.split(QLatin1Char('\n'));
            for (const QString& c : cur) {
                if (c.trimmed() == r) { exists = true; break; }
            }
            if (exists) continue;
            if (!text.isEmpty() && !text.endsWith(QLatin1Char('\n'))) text += QLatin1Char('\n');
            text += r;
        }
        rulesEdit->setPlainText(text);
        m_rulesDirty = true;
        setStatusText(QStringLiteral("已加入预设规则，记得点「保存规则」。"));
    };

    struct Preset { QString label; QStringList rules; };
    QList<Preset> presets;
    presets.append({ QStringLiteral("C/C++ 编译产物"), QStringList()
        << QStringLiteral("build/") << QStringLiteral("build-*/") << QStringLiteral("CMakeFiles/")
        << QStringLiteral("CMakeCache.txt") << QStringLiteral("*.o") << QStringLiteral("*.obj")
        << QStringLiteral("*.pdb") << QStringLiteral("*.ilk") << QStringLiteral("*.exp")
        << QStringLiteral("*.lib") << QStringLiteral("*.a") << QStringLiteral("*.ninja")
        << QStringLiteral("*.tlog") << QStringLiteral("Debug/") << QStringLiteral("Release/")
        << QStringLiteral("x64/") << QStringLiteral("Win32/") << QStringLiteral("ipch/") });
    presets.append({ QStringLiteral("版本库与依赖"), QStringList()
        << QStringLiteral(".git/") << QStringLiteral("node_modules/") << QStringLiteral("__pycache__/")
        << QStringLiteral("*.pyc") << QStringLiteral(".venv/") << QStringLiteral("venv/")
        << QStringLiteral("target/") << QStringLiteral(".gradle/") << QStringLiteral(".nuget/") });
    presets.append({ QStringLiteral("临时与日志"), QStringList()
        << QStringLiteral("*.tmp") << QStringLiteral("*.temp") << QStringLiteral("*.log")
        << QStringLiteral("*.bak") << QStringLiteral("*.old") << QStringLiteral("*.cache")
        << QStringLiteral("~$*") << QStringLiteral(".DS_Store") << QStringLiteral("Thumbs.db")
        << QStringLiteral("*.swp") });
    presets.append({ QStringLiteral("IDE 缓存"), QStringList()
        << QStringLiteral(".idea/") << QStringLiteral(".vscode/") << QStringLiteral(".vs/")
        << QStringLiteral("*.suo") << QStringLiteral("*.user") << QStringLiteral(".clangd/") });

    for (const Preset& p : presets) {
        QPushButton* b = new QPushButton(p.label, page);
        b->setObjectName(QStringLiteral("tiny"));
        const QStringList rules = p.rules;
        connect(b, &QPushButton::clicked, this, [preset, rules]() { preset(rules); });
        presetRow->addWidget(b);
    }
    presetRow->addStretch(1);
    body->addLayout(presetRow);

    rulesEdit = new QPlainTextEdit(page);
    rulesEdit->setPlaceholderText(QStringLiteral("每行一条排除规则，例如 build/  或  *.tmp"));
    rulesEdit->setLineWrapMode(QPlainTextEdit::NoWrap);
    QFont mono(QStringLiteral("Consolas"));
    mono.setPointSize(11);
    rulesEdit->setFont(mono);
    connect(rulesEdit, &QPlainTextEdit::textChanged, this, [this]() {
        if (m_fillingRules) return;      // 程序自己填的，不算用户改动
        m_rulesDirty = true;
    });
    body->addWidget(rulesEdit, 1);

    QHBoxLayout* row = new QHBoxLayout;
    row->setSpacing(8);
    QLabel* ml = new QLabel(QStringLiteral("跳过大于"), page);
    maxFileSpin = new QDoubleSpinBox(page);
    maxFileSpin->setRange(0, 1024.0 * 100);
    maxFileSpin->setDecimals(1);
    maxFileSpin->setSingleStep(50);
    maxFileSpin->setSuffix(QStringLiteral(" MB"));
    maxFileSpin->setFixedWidth(120);
    maxFileSpin->setToolTip(QStringLiteral("超过这个大小的单个文件不备份；0 表示不限制"));
    QLabel* mh = new QLabel(QStringLiteral("MB 的单个文件（0 表示不限，可跳过镜像、安装包这类大文件）"), page);
    mh->setObjectName(QStringLiteral("hint"));
    row->addWidget(ml);
    row->addWidget(maxFileSpin);
    row->addWidget(mh, 1);
    body->addLayout(row);

    // 预估大小
    QFrame* est = new QFrame(page);
    est->setObjectName(QStringLiteral("softRow"));
    QHBoxLayout* el = new QHBoxLayout(est);
    el->setContentsMargins(12, 8, 10, 8);
    el->setSpacing(10);
    estimateLabel = new QLabel(QStringLiteral("先保存规则，再点「预估」看这套规则能省下多少"), est);
    estimateLabel->setObjectName(QStringLiteral("hint"));
    estimateLabel->setWordWrap(true);
    estimateBtn = new QPushButton(QStringLiteral("预估大小"), est);
    el->addWidget(estimateLabel, 1);
    el->addWidget(estimateBtn);
    body->addWidget(est);

    connect(estimateBtn, &QPushButton::clicked, this, &BackupDialog::runEstimate);

    QHBoxLayout* foot = new QHBoxLayout;
    foot->setSpacing(8);
    pickBtn = new QPushButton(QStringLiteral("勾选内容…"), page);
    pickBtn->setToolTip(QStringLiteral("勾上的子目录才备份，取消勾选的不扫描、不上传"));
    importRulesBtn = new QPushButton(QStringLiteral("导入规则…"), page);
    exportRulesBtn = new QPushButton(QStringLiteral("导出规则…"), page);
    saveRulesBtn = new QPushButton(QStringLiteral("保存规则"), page);
    saveRulesBtn->setObjectName(QStringLiteral("primary"));
    foot->addWidget(pickBtn);
    foot->addWidget(importRulesBtn);
    foot->addWidget(exportRulesBtn);
    foot->addStretch(1);
    foot->addWidget(saveRulesBtn);
    body->addLayout(foot);

    connect(saveRulesBtn, &QPushButton::clicked, this, [this]() {
        QString h, u, p;
        if (!rulesSource(&h, &u, &p)) {
            QMessageBox::information(this, QStringLiteral("提示"),
                                     QStringLiteral("上面还没有选备份源。"));
            return;
        }
        QStringList lines;
        for (const QString& line : rulesEdit->toPlainText().split(QLatin1Char('\n'))) {
            const QString s = line.trimmed();
            if (s.isEmpty() || s.startsWith(QLatin1Char('#'))) continue;
            if (!lines.contains(s)) lines.append(s);
        }
        if (lines.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("提示"),
                                     QStringLiteral("规则是空的，没有可保存的内容。"));
            return;
        }
        QVariantList rules;
        for (const QString& s : lines) rules.append(s);
        api->saveIgnoreRules(h, u, p, rules, maxFileSpin->value());
        m_rulesDirty = false;
        setStatusText(QStringLiteral("正在保存 %1 条排除规则…").arg(lines.size()));
    });

    connect(pickBtn, &QPushButton::clicked, this, &BackupDialog::openLocalPicker);

    connect(importRulesBtn, &QPushButton::clicked, this, [this]() {
        const QString file = QFileDialog::getOpenFileName(
            this, QStringLiteral("导入排除规则"), api->rulesDir(),
            QStringLiteral("规则文件 (*.json *.txt);;所有文件 (*.*)"));
        if (file.isEmpty()) return;
        api->importRules(file);
        setStatusText(QStringLiteral("正在导入 %1 …").arg(QFileInfo(file).fileName()));
    });

    connect(exportRulesBtn, &QPushButton::clicked, this, [this]() {
        QStringList lines;
        for (const QString& line : rulesEdit->toPlainText().split(QLatin1Char('\n'))) {
            const QString s = line.trimmed();
            if (!s.isEmpty() && !s.startsWith(QLatin1Char('#'))) lines.append(s);
        }
        QVariantList rules;
        for (const QString& s : lines) rules.append(s);

        const QString suggest = QDir(api->rulesDir()).filePath(
            QStringLiteral("备份排除规则-%1.json").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd"))));
        const QString file = QFileDialog::getSaveFileName(
            this, QStringLiteral("导出排除规则"), suggest, QStringLiteral("JSON 规则 (*.json)"));
        if (file.isEmpty()) return;
        api->exportRules(file, rules, maxFileSpin->value());
        setStatusText(QStringLiteral("规则已导出到 %1").arg(QDir::toNativeSeparators(file)));
    });

    updateButtons();
    return page;
}

QWidget* BackupDialog::buildTasksPage() {
    QWidget* page = new QWidget(this);
    QVBoxLayout* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);

    QHBoxLayout* head = new QHBoxLayout;
    head->addWidget(newPageHeader(page, QStringLiteral("任务"),
                                  QStringLiteral("备份、恢复和校验的实时进度，1.5 秒自动刷新")), 1);
    maintBtn = new QPushButton(QStringLiteral("清理无用数据"), page);
    QPushButton* rBtn = new QPushButton(QStringLiteral("刷新"), page);
    head->addWidget(maintBtn, 0, Qt::AlignBottom);
    head->addWidget(rBtn, 0, Qt::AlignBottom);
    v->addLayout(head);

    QVBoxLayout* body = nullptr;
    QFrame* card = newCard(page, &body);
    v->addWidget(card, 1);

    taskTable = new QTableWidget(card);
    taskTable->setColumnCount(4);
    taskTable->setHorizontalHeaderLabels(QStringList()
        << QStringLiteral("类型") << QStringLiteral("状态")
        << QStringLiteral("开始时间") << QStringLiteral("进度 / 说明"));
    taskTable->verticalHeader()->setVisible(false);
    taskTable->verticalHeader()->setDefaultSectionSize(44);
    taskTable->horizontalHeader()->setFixedHeight(40);
    taskTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    taskTable->setSelectionMode(QAbstractItemView::SingleSelection);
    taskTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    taskTable->setAlternatingRowColors(true);
    taskTable->setShowGrid(false);
    taskTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    taskTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    taskTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    taskTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    taskTable->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    body->addWidget(taskTable, 1);

    QHBoxLayout* row = new QHBoxLayout;
    row->setSpacing(8);
    cancelTaskBtn = new QPushButton(QStringLiteral("取消选中的任务"), page);
    cancelTaskBtn->setObjectName(QStringLiteral("danger"));
    QLabel* tip = new QLabel(QStringLiteral("任务由 kopia 后台执行，关掉这个窗口不会中断已开始的备份"), page);
    tip->setObjectName(QStringLiteral("hint"));
    row->addWidget(cancelTaskBtn);
    row->addSpacing(8);
    row->addWidget(tip, 1);
    body->addLayout(row);

    connect(taskTable, &QTableWidget::itemSelectionChanged, this, [this]() { updateButtons(); });

    connect(cancelTaskBtn, &QPushButton::clicked, this, [this]() {
        const int row = taskTable->currentRow();
        if (row < 0 || !taskTable->item(row, 0)) return;
        const QString id = taskTable->item(row, 0)->data(Qt::UserRole).toString();
        if (id.isEmpty()) return;
        api->cancelTask(id);
        setStatusText(QStringLiteral("已请求取消任务…"));
    });

    connect(rBtn, &QPushButton::clicked, this, [this]() {
        api->refreshTasks();
        setStatusText(QStringLiteral("正在刷新任务列表…"));
    });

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
    if (!srcTable) return false;
    const int row = srcTable->currentRow();
    if (row < 0 || !srcTable->item(row, 0)) return false;
    QTableWidgetItem* it = srcTable->item(row, 0);
    if (host) *host = it->data(Qt::UserRole).toString();
    if (user) *user = it->data(Qt::UserRole + 1).toString();
    if (path) *path = it->data(Qt::UserRole + 2).toString();
    return path == nullptr || !path->isEmpty();
}

bool BackupDialog::rulesSource(QString* host, QString* user, QString* path) const {
    if (!rulesSourceCombo || rulesSourceCombo->count() == 0 || rulesSourceCombo->currentIndex() < 0)
        return false;
    const QVariantMap m = rulesSourceCombo->currentData().toMap();
    if (host) *host = m.value(QStringLiteral("host")).toString();
    if (user) *user = m.value(QStringLiteral("user")).toString();
    if (path) *path = m.value(QStringLiteral("path")).toString();
    return path == nullptr || !path->isEmpty();
}

// 把仓库里的源填进规则页下拉框，尽量保持原来选中的那个
void BackupDialog::refreshRulesSourceCombo() {
    if (!rulesSourceCombo) return;

    QString keep;
    const QVariantMap cur = rulesSourceCombo->currentData().toMap();
    keep = cur.value(QStringLiteral("path")).toString();
    if (keep.isEmpty()) {
        QString p;
        if (currentSource(nullptr, nullptr, &p)) keep = p;
    }

    m_fillingRulesCombo = true;
    rulesSourceCombo->clear();
    const QVariantList list = api ? api->sources() : QVariantList();
    int pick = -1;
    for (int i = 0; i < list.size(); ++i) {
        const QVariantMap m = list.at(i).toMap();
        const QString path = m.value(QStringLiteral("path")).toString();
        const QString size = m.value(QStringLiteral("sizeText")).toString();
        const QString text = size.isEmpty()
                                 ? QStringLiteral("%1").arg(shortSrcPath(path))
                                 : QStringLiteral("%1　·　%2").arg(shortSrcPath(path), size);
        rulesSourceCombo->addItem(text, m);
        rulesSourceCombo->setItemData(i, path, Qt::ToolTipRole);
        if (path == keep) pick = i;
    }
    if (!list.isEmpty()) rulesSourceCombo->setCurrentIndex(pick >= 0 ? pick : 0);
    m_fillingRulesCombo = false;
    m_rulesComboPrev = rulesSourceCombo->currentIndex();

    if (rulesEdit) rulesEdit->setEnabled(!list.isEmpty());
    if (list.isEmpty()) {
        rulesSourceCombo->addItem(QStringLiteral("（仓库里还没有备份源）"), QVariant());
        rulesSourceCombo->setEnabled(false);
    } else {
        rulesSourceCombo->setEnabled(true);
    }
}

QString BackupDialog::currentSnapshotId() const {
    const int row = snapTable ? snapTable->currentRow() : -1;
    if (row < 0 || !snapTable->item(row, 0)) return QString();
    return snapTable->item(row, 0)->data(Qt::UserRole).toString();
}

QString BackupDialog::currentSnapshotRootId() const {
    const int row = snapTable ? snapTable->currentRow() : -1;
    if (row < 0 || !snapTable->item(row, 0)) return QString();
    return snapTable->item(row, 0)->data(Qt::UserRole + 1).toString();
}

void BackupDialog::refreshSourceTable() {
    QString keepPath;
    currentSource(nullptr, nullptr, &keepPath);

    m_updatingTable = true;
    srcTable->setRowCount(0);
    const QVariantList list = api->sources();
    for (int i = 0; i < list.size(); ++i) {
        const QVariantMap m = list.at(i).toMap();
        srcTable->insertRow(i);

        const QString fullPath = m.value(QStringLiteral("path")).toString();
        QTableWidgetItem* c0 = new QTableWidgetItem(shortSrcPath(fullPath));
        c0->setToolTip(fullPath);
        c0->setData(Qt::UserRole, m.value(QStringLiteral("host")));
        c0->setData(Qt::UserRole + 1, m.value(QStringLiteral("user")));
        c0->setData(Qt::UserRole + 2, m.value(QStringLiteral("path")));
        QString status = m.value(QStringLiteral("status")).toString();
        if (!status.isEmpty() && status != QLatin1String("Idle"))
            c0->setToolTip(QStringLiteral("%1\n状态：%2").arg(fullPath, status));
        srcTable->setItem(i, 0, c0);

        // 完整时间 16 个字符放不下，去掉年份
        QString timeText = m.value(QStringLiteral("lastTimeText")).toString();
        if (timeText.size() > 11)
            timeText = timeText.mid(5);
        QTableWidgetItem* c1 = new QTableWidgetItem(timeText);
        c1->setToolTip(m.value(QStringLiteral("lastTimeText")).toString());
        QTableWidgetItem* c2 = new QTableWidgetItem(m.value(QStringLiteral("sizeText")).toString());
        QTableWidgetItem* c3 = new QTableWidgetItem(QString::number(m.value(QStringLiteral("files")).toInt()));
        c1->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        c2->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        c3->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        srcTable->setItem(i, 1, c1);
        srcTable->setItem(i, 2, c2);
        srcTable->setItem(i, 3, c3);
    }
    m_updatingTable = false;

    if (srcTable->rowCount() > 0) {
        if (!keepPath.isEmpty()) selectRowByPath(keepPath);
        if (srcTable->currentRow() < 0) srcTable->selectRow(0);
    }
    if (srcEmptyHint) srcEmptyHint->setVisible(srcTable->rowCount() == 0);
    refreshRulesSourceCombo();
    updateButtons();
}

void BackupDialog::selectRowByPath(const QString& path) {
    for (int i = 0; i < srcTable->rowCount(); ++i) {
        QTableWidgetItem* it = srcTable->item(i, 0);
        if (it && it->data(Qt::UserRole + 2).toString() == path) {
            srcTable->selectRow(i);
            return;
        }
    }
}

void BackupDialog::refreshSnapshotTable() {
    m_updatingTable = true;
    snapTable->setRowCount(0);
    const QVariantList list = api->snapshots();
    bool anyDesc = false;
    for (int i = 0; i < list.size(); ++i) {
        const QVariantMap m = list.at(i).toMap();
        snapTable->insertRow(i);

        QTableWidgetItem* c0 = new QTableWidgetItem(
            QStringLiteral("%1（%2）").arg(m.value(QStringLiteral("timeText")).toString(),
                                           m.value(QStringLiteral("ago")).toString()));
        c0->setData(Qt::UserRole, m.value(QStringLiteral("id")));
        c0->setData(Qt::UserRole + 1, m.value(QStringLiteral("rootId")));
        if (m.value(QStringLiteral("pinned")).toBool())
            c0->setText(c0->text() + QStringLiteral(" · 已固定"));

        QTableWidgetItem* c1 = new QTableWidgetItem(m.value(QStringLiteral("sizeText")).toString());
        QTableWidgetItem* c2 = new QTableWidgetItem(QString::number(m.value(QStringLiteral("files")).toInt()));
        QTableWidgetItem* c3 = new QTableWidgetItem(m.value(QStringLiteral("desc")).toString());
        if (!c3->text().isEmpty()) anyDesc = true;
        c1->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        c2->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        snapTable->setItem(i, 0, c0);
        snapTable->setItem(i, 1, c1);
        snapTable->setItem(i, 2, c2);
        snapTable->setItem(i, 3, c3);
    }
    m_updatingTable = false;

    // 都没写说明就别留一列空白，把宽度让给时间
    snapTable->setColumnHidden(3, !anyDesc);
    snapTable->horizontalHeader()->setSectionResizeMode(
        0, anyDesc ? QHeaderView::ResizeToContents : QHeaderView::Stretch);

    if (snapTable->rowCount() > 0 && snapTable->currentRow() < 0)
        snapTable->selectRow(0);
    if (snapEmptyHint) snapEmptyHint->setVisible(snapTable->rowCount() == 0);
    updateButtons();
}

void BackupDialog::refreshTaskTable() {
    if (!taskTable) return;
    const QString keepId = (taskTable->currentRow() >= 0 && taskTable->item(taskTable->currentRow(), 0))
                               ? taskTable->item(taskTable->currentRow(), 0)->data(Qt::UserRole).toString()
                               : QString();

    m_updatingTable = true;
    taskTable->setRowCount(0);
    const QVariantList list = api->tasks();
    for (int i = 0; i < list.size(); ++i) {
        const QVariantMap m = list.at(i).toMap();
        taskTable->insertRow(i);

        QTableWidgetItem* c0 = new QTableWidgetItem(m.value(QStringLiteral("kind")).toString());
        c0->setData(Qt::UserRole, m.value(QStringLiteral("id")));
        const QString status = m.value(QStringLiteral("status")).toString();
        c0->setData(Qt::UserRole + 1, status);
        taskTable->setItem(i, 0, c0);

        QTableWidgetItem* c1 = new QTableWidgetItem(status);
        QColor tone(QStringLiteral("#8494a8"));
        if (status.contains(QStringLiteral("运行")))      tone = QColor(QStringLiteral("#2b6ef2"));
        else if (status.contains(QStringLiteral("完成")))  tone = QColor(QStringLiteral("#12a05c"));
        else if (status.contains(QStringLiteral("失败")))  tone = QColor(QStringLiteral("#c0392b"));
        else if (status.contains(QStringLiteral("等待")))  tone = QColor(QStringLiteral("#e8a33d"));
        c1->setForeground(QBrush(tone));
        taskTable->setItem(i, 1, c1);

        QTableWidgetItem* c2 = new QTableWidgetItem(m.value(QStringLiteral("startText")).toString());
        taskTable->setItem(i, 2, c2);

        const QString err = m.value(QStringLiteral("error")).toString();
        const QString desc = m.value(QStringLiteral("desc")).toString();
        const QString prog = m.value(QStringLiteral("progress")).toString();
        QString detail;
        if (!err.isEmpty())       detail = err;
        else if (!prog.isEmpty()) detail = desc.isEmpty() ? prog : (desc + QStringLiteral("　·　") + prog);
        else                      detail = desc;
        QTableWidgetItem* c3 = new QTableWidgetItem(detail);
        if (!err.isEmpty()) c3->setForeground(QBrush(QColor(QStringLiteral("#c0392b"))));
        taskTable->setItem(i, 3, c3);

        if (!keepId.isEmpty() && m.value(QStringLiteral("id")).toString() == keepId)
            taskTable->selectRow(i);
    }
    m_updatingTable = false;

    if (api->tasks().isEmpty()) {
        // 空列表也给一句说明，不要让人以为卡住了
        if (taskTable->rowCount() == 0) {
            taskTable->insertRow(0);
            QTableWidgetItem* c0 = new QTableWidgetItem(QStringLiteral("—"));
            QTableWidgetItem* c1 = new QTableWidgetItem(QStringLiteral("暂无任务"));
            QTableWidgetItem* c2 = new QTableWidgetItem(QString());
            QTableWidgetItem* c3 = new QTableWidgetItem(QStringLiteral("点「立即备份」后会在这里看到进度"));
            c1->setForeground(QBrush(QColor(QStringLiteral("#a4b0c0"))));
            c3->setForeground(QBrush(QColor(QStringLiteral("#a4b0c0"))));
            taskTable->setItem(0, 0, c0);
            taskTable->setItem(0, 1, c1);
            taskTable->setItem(0, 2, c2);
            taskTable->setItem(0, 3, c3);
            taskTable->clearSelection();
        }
    }
    updateButtons();
}

void BackupDialog::fillRulesEditor(bool force) {
    if (!rulesEdit) return;
    if (!force && m_rulesDirty) return;

    QStringList lines;
    const QVariantList rules = api->ignoreRules();
    for (const QVariant& v : rules) lines << v.toString();
    m_fillingRules = true;
    rulesEdit->setPlainText(lines.join(QLatin1Char('\n')));
    maxFileSpin->setValue(api->ignoreMaxFileMB());
    m_fillingRules = false;
    m_rulesDirty = false;
}

void BackupDialog::updateButtons() {
    QString h, u, p;
    const bool hasSrc = currentSource(&h, &u, &p);
    const bool hasSnap = !currentSnapshotId().isEmpty();
    int row = srcTable ? srcTable->currentRow() : -1;
    const int last = srcTable ? srcTable->rowCount() - 1 : -1;
    if (row >= 0 && srcTable->item(row, 0) && srcTable->item(row, 0)->data(Qt::UserRole).toString().isEmpty())
        row = -1;   // 空列表占位行

    if (snapNowBtn) snapNowBtn->setEnabled(hasSrc);
    if (checkBtn) checkBtn->setEnabled(hasSrc);
    if (delSrcBtn) delSrcBtn->setEnabled(hasSrc);
    if (addBtn) addBtn->setEnabled(api->connected());
    if (upBtn) upBtn->setEnabled(row > 0);
    if (topBtn) topBtn->setEnabled(row > 0);
    if (downBtn) downBtn->setEnabled(row >= 0 && row < last);
    if (bottomBtn) bottomBtn->setEnabled(row >= 0 && row < last);

    if (restoreAllBtn) restoreAllBtn->setEnabled(hasSnap);
    if (restorePartBtn) restorePartBtn->setEnabled(hasSnap);
    if (delSnapBtn) delSnapBtn->setEnabled(hasSnap);
    QString rh, ru, rp;
    const bool hasRulesSrc = rulesSource(&rh, &ru, &rp);

    if (saveRulesBtn) saveRulesBtn->setEnabled(hasRulesSrc);
    if (pickBtn) pickBtn->setEnabled(hasRulesSrc);
    if (saveKeepBtn) saveKeepBtn->setEnabled(hasSrc);
    if (keepSpin) keepSpin->setEnabled(hasSrc);
    if (estimateBtn) estimateBtn->setEnabled(hasRulesSrc && !api->estimateRunning());

    if (cancelTaskBtn) {
        bool can = false;
        const int trow = taskTable ? taskTable->currentRow() : -1;
        if (trow >= 0 && taskTable->item(trow, 1)) {
            const QString st = taskTable->item(trow, 1)->text();
            can = st.contains(QStringLiteral("运行")) || st.contains(QStringLiteral("等待"));
        }
        cancelTaskBtn->setEnabled(can);
    }
    if (maintBtn) maintBtn->setEnabled(api->connected() && !api->maintenanceRunning());
}

void BackupDialog::updateSidebar() {
    const bool on = api->connected();
    const bool ready = api->serverReady();

    QString color;
    QString state;
    if (on) {
        color = QStringLiteral("#12b981");
        state = QStringLiteral("已连接仓库");
        const QString loc = api->repoLocation();
        QFont f = repoPathLabel->font();
        f.setPixelSize(11);
        repoPathLabel->setText(QFontMetrics(f).elidedText(loc, Qt::ElideMiddle, 196));
        repoPathLabel->setToolTip(loc);
    } else if (ready) {
        color = QStringLiteral("#e8a33d");
        state = QStringLiteral("未连接仓库");
        repoPathLabel->setText(QStringLiteral("请先连接一个仓库"));
        repoPathLabel->setToolTip(QString());
    } else {
        color = QStringLiteral("#8494a8");
        state = QStringLiteral("服务启动中…");
        repoPathLabel->setText(QStringLiteral("正在拉起备份服务"));
        repoPathLabel->setToolTip(QString());
    }
    repoDot->setStyleSheet(QStringLiteral("background:%1;border-radius:3px;").arg(color));
    repoStateLabel->setText(state);
    disconnectBtn->setVisible(on || ready);

    for (int i = 0; i < navButtons.size(); ++i)
        navButtons.at(i)->setEnabled(i == 0 || on);

    if (connectCard) connectCard->setVisible(!on);
}

void BackupDialog::updateEstimateRow() {
    if (!estimateBtn || !estimateLabel) return;
    const bool running = api->estimateRunning();
    estimateBtn->setText(running ? QStringLiteral("扫描中…") : QStringLiteral("预估大小"));
    estimateBtn->setEnabled(!running && api->connected());
    if (running) {
        estimateLabel->setText(QStringLiteral("正在按当前规则扫描目录，目录大的话要等一会儿…"));
        return;
    }
    const QString t = api->estimateText();
    estimateLabel->setText(t.isEmpty()
        ? QStringLiteral("先保存规则，再点「预估」看这套规则能省下多少")
        : t);
}

void BackupDialog::switchPage(int index) {
    if (index < 0 || index >= navButtons.size()) return;
    // 上一页的操作结果别带到新页面，进行中的任务除外
    if (opLabel && !api->snapshotRunning() && !api->restoreRunning()) {
        opLabel->hide();
        opBar->hide();
    }
    stack->setCurrentIndex(index);
    for (int i = 0; i < navButtons.size(); ++i)
        navButtons.at(i)->setChecked(i == index);

    if (index == 2) {
        if (api->connected()) api->refreshTasks();
        if (taskTimer) taskTimer->start();
    } else {
        if (taskTimer) taskTimer->stop();
    }
}

// ---------------------------------------------------------------- 信号连线

void BackupDialog::wireApi() {
    connect(api, &KopiaApi::serverReadyChanged, this, [this]() {
        updateSidebar();
        if (!api->serverReady()) return;
        setStatusText(QStringLiteral("备份服务已就绪"));
        api->refreshSources();     // 已配置过仓库的话，这里会直接把源读出来
    });

    connect(api, &KopiaApi::connectedChanged, this, [this]() {
        const bool on = api->connected();
        if (on) {
            setStatusText(QStringLiteral("已连接仓库"));
            if (api->sources().isEmpty())
                api->refreshSources();       // 列表已经有内容就别重复拉
            saveAppValue(QStringLiteral("backupRepoPath"), api->repoLocation());
            if (taskTimer && stack->currentIndex() == 2) taskTimer->start();
        } else {
            srcTable->setRowCount(0);
            snapTable->setRowCount(0);
            if (taskTable) taskTable->setRowCount(0);
            m_fillingRules = true;
            rulesEdit->clear();
            m_fillingRules = false;
            m_rulesDirty = false;
            refreshRulesSourceCombo();
            if (taskTimer) taskTimer->stop();
        }
        updateSidebar();
        updateButtons();
    });

    connect(api, &KopiaApi::sourcesChanged, this, &BackupDialog::refreshSourceTable);
    connect(api, &KopiaApi::snapshotsChanged, this, &BackupDialog::refreshSnapshotTable);
    connect(api, &KopiaApi::tasksChanged, this, &BackupDialog::refreshTaskTable);
    connect(api, &KopiaApi::policyFilesChanged, this, [this]() { fillRulesEditor(true); });

    connect(api, &KopiaApi::selectionChanged, this, [this]() {
        if (keepSpin) keepSpin->setValue(api->keepLatest());
        updateButtons();
    });

    connect(api, &KopiaApi::estimateChanged, this, [this]() { updateEstimateRow(); });

    connect(api, &KopiaApi::maintenanceChanged, this, [this]() {
        if (maintBtn) maintBtn->setEnabled(api->connected() && !api->maintenanceRunning());
        if (api->maintenanceRunning()) setStatusText(QStringLiteral("正在清理无用数据…"));
    });

    connect(api, &KopiaApi::snapshotProgressChanged, this, [this]() {
        if (api->snapshotRunning()) {
            beginOp(api->snapshotProgress().isEmpty() ? QStringLiteral("正在备份…") : api->snapshotProgress());
            return;
        }
        const QString done = api->lastBackupText();
        if (!done.isEmpty() && done != m_lastShownBackup) {
            m_lastShownBackup = done;
            endOp(done);
        }
        opBar->hide();
        updateButtons();
    });

    connect(api, &KopiaApi::restoreChanged, this, [this]() {
        if (api->restoreRunning()) {
            beginOp(api->restoreProgress().isEmpty() ? QStringLiteral("正在恢复…") : api->restoreProgress());
            return;
        }
        const QString done = api->lastRestoreText();
        if (!done.isEmpty()) endOp(QStringLiteral("恢复") + done);
        opBar->hide();
    });

    connect(api, &KopiaApi::changeChanged, this, [this]() {
        if (api->changeRunning()) {
            checkBar->show();
            checkLabel->show();
            return;
        }
        checkBar->hide();
        const QString v = api->changeVerdict();
        const QString d = api->changeDetail();
        if (v.isEmpty() && d.isEmpty()) return;
        checkLabel->setText(d.isEmpty() ? v : (v + QStringLiteral("\n") + d));
        checkLabel->show();
        setStatusText(QStringLiteral("变化检测完成"));
    });

    connect(api, &KopiaApi::message, this, [this](const QString& text) {
        if (text.startsWith(QStringLiteral("恢复完成"))) return;   // 恢复结果已经显示在进度行，别重复
        if (text.startsWith(QStringLiteral("备份完成"))) return;   // 备份结果同上
        setStatusText(text);
    });

    connect(api, &KopiaApi::errorOccurred, this, [this](const QString& text) {
        setStatusText(text, true);
        opBar->hide();
        opLabel->hide();
    });

    connect(api, &KopiaApi::policySaved, this, [this](const QString& text, bool ok) {
        if (ok) {
            setStatusText(text);
            QMessageBox::information(this, QStringLiteral("排除规则"), text);
        } else {
            setStatusText(text, true);
            QMessageBox::warning(this, QStringLiteral("排除规则保存失败"), text);
        }
    });

    connect(api, &KopiaApi::rulesImported, this, [this](int count, double maxMB) {
        fillRulesEditor(true);
        QMessageBox::information(this, QStringLiteral("导入规则"),
                                 QStringLiteral("导入成功：%1 条排除规则，单文件上限 %2 MB。\n还没写入仓库时，记得点「保存规则」。")
                                 .arg(count).arg(QString::number(maxMB, 'f', 1)));
        setStatusText(QStringLiteral("已导入 %1 条规则").arg(count));
    });
}

// ---------------------------------------------------------------- 小工具

void BackupDialog::setStatusText(const QString& text, bool error) {
    if (!srcHint) return;
    srcHint->setStyleSheet(error
        ? QStringLiteral("color:#c0392b; font-size:13px;")
        : QStringLiteral("color:#8494a8; font-size:13px;"));
    srcHint->setText(text);
    if (error) srcHint->show();
}

void BackupDialog::beginOp(const QString& text) {
    opLabel->setStyleSheet(QStringLiteral("color:#1c2430; font-size:13px;"));
    opLabel->setText(text);
    opLabel->show();
    opBar->setRange(0, 0);
    opBar->show();
}

void BackupDialog::endOp(const QString& text) {
    opLabel->setStyleSheet(QStringLiteral("color:#12a05c; font-size:13px;"));
    opLabel->setText(text);
    opLabel->show();
    opBar->hide();
}

void BackupDialog::openBrowseDialog() {
    const QString id = currentSnapshotId();
    const QString root = currentSnapshotRootId();
    if (id.isEmpty() || root.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先在列表里选一条快照。"));
        return;
    }
    SnapshotBrowseDialog* dlg = new SnapshotBrowseDialog(api, id, root, this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void BackupDialog::runEstimate() {
    QString h, u, p;
    if (!rulesSource(&h, &u, &p)) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("上面还没有选备份源。"));
        return;
    }
    QStringList lines;
    for (const QString& line : rulesEdit->toPlainText().split(QLatin1Char('\n'))) {
        const QString s = line.trimmed();
        if (s.isEmpty() || s.startsWith(QLatin1Char('#'))) continue;
        lines.append(s);
    }
    QVariantList rules;
    for (const QString& s : lines) rules.append(s);
    api->estimateSource(p, rules, maxFileSpin->value());
    updateEstimateRow();
    setStatusText(QStringLiteral("正在按当前规则预估体积…"));
}

void BackupDialog::openLocalPicker() {
    QString h, u, p;
    if (!rulesSource(&h, &u, &p)) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("上面还没有选备份源。"));
        return;
    }
    if (api->selectedPath() != p) api->selectSource(h, u, p);
    api->openLocalPicker(p);

    // ---- 勾选对话框
    QDialog* dlg = new QDialog(this);
    dlg->setWindowTitle(QStringLiteral("勾选要备份的内容"));
    dlg->setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    dlg->setMinimumSize(820, 700);
    dlg->resize(910, 770);

    QVBoxLayout* v = new QVBoxLayout(dlg);
    v->setContentsMargins(18, 16, 18, 14);
    v->setSpacing(10);

    QLabel* title = new QLabel(QStringLiteral("勾选要备份的内容"), dlg);
    title->setObjectName(QStringLiteral("pageTitle"));
    v->addWidget(title);

    QLabel* tip = new QLabel(QStringLiteral(
        "勾上 = 备份，取消勾选 = 不备份（不扫描、不上传、不占空间）。默认全部勾上；点一下那一行就能勾选或取消，双击文件夹可以进去继续勾。"), dlg);
    tip->setObjectName(QStringLiteral("hint"));
    tip->setWordWrap(true);
    v->addWidget(tip);

    QLabel* pathLabel = new QLabel(dlg);
    pathLabel->setObjectName(QStringLiteral("mono"));
    pathLabel->setWordWrap(true);
    v->addWidget(pathLabel);

    QVBoxLayout* body = nullptr;
    QFrame* card = newCard(dlg, &body);
    QListWidget* list = new QListWidget(card);
    body->addWidget(list);
    v->addWidget(card, 1);

    QLabel* summary = new QLabel(dlg);
    summary->setObjectName(QStringLiteral("hint"));
    v->addWidget(summary);

    QHBoxLayout* row = new QHBoxLayout;
    row->setSpacing(8);
    QPushButton* upB = new QPushButton(QStringLiteral("返回上级"), dlg);
    QPushButton* allB = new QPushButton(QStringLiteral("本层全选"), dlg);
    QPushButton* noneB = new QPushButton(QStringLiteral("本层全不选"), dlg);
    QPushButton* doneB = new QPushButton(QStringLiteral("完成"), dlg);
    doneB->setObjectName(QStringLiteral("primary"));
    row->addWidget(upB);
    row->addWidget(allB);
    row->addWidget(noneB);
    row->addStretch(1);
    row->addWidget(doneB);
    v->addLayout(row);

    // 勾选状态：updating 防刷新回调，lastRel/lastMs 用来区分"点勾选框"和"点整行"
    struct LcState {
        QString lastRel;
        qint64 lastMs = 0;
        QString pendRel;
        bool pendDir = false;
        bool pendWant = false;
        bool updating = false;
    };
    auto st = std::make_shared<LcState>();
    QTimer* clickTimer = new QTimer(dlg);
    clickTimer->setSingleShot(true);
    clickTimer->setInterval(220);

    // 刷新列表（保持滚动位置，避免每勾一下跳回顶部）
    std::function<void()> reload = [=]() {
        const int keep = list->verticalScrollBar()->value();
        st->updating = true;
        list->clear();
        pathLabel->setText(api->localPathText());
        const QVariantList entries = api->localEntries();
        int total = 0, checked = 0;
        for (const QVariant& ve : entries) {
            const QVariantMap m = ve.toMap();
            const QString name = m.value(QStringLiteral("name")).toString();
            const bool isDir = m.value(QStringLiteral("isDir")).toBool();
            const bool blocked = m.value(QStringLiteral("blocked")).toBool();
            const bool on = m.value(QStringLiteral("checked")).toBool();
            const QString size = m.value(QStringLiteral("sizeText")).toString();

            QString text = name;
            if (isDir) text += QStringLiteral("/");
            if (!size.isEmpty()) text += QStringLiteral("      ") + size;
            if (blocked) text += QStringLiteral("      （上级已排除）");

            QListWidgetItem* it = new QListWidgetItem(text, list);
            it->setData(Qt::UserRole, m.value(QStringLiteral("rel")));
            it->setData(Qt::UserRole + 1, isDir);
            it->setData(Qt::UserRole + 2, name);
            it->setData(Qt::UserRole + 3, blocked);

            Qt::ItemFlags f = it->flags() | Qt::ItemIsUserCheckable;
            if (blocked) f &= ~Qt::ItemIsUserCheckable;
            it->setFlags(f);
            it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
            if (blocked) it->setForeground(QBrush(QColor(QStringLiteral("#a8b4c4"))));

            total++;
            if (on) checked++;
        }
        st->updating = false;
        list->verticalScrollBar()->setValue(keep);
        upB->setEnabled(!api->localAtRoot());
        summary->setText(QStringLiteral("本层 %1 项，已勾选 %2 项").arg(total).arg(checked));
        if (total == 0) summary->setText(QStringLiteral("这个文件夹是空的，没有可勾选的内容"));
    };

    connect(list, &QListWidget::itemChanged, this, [=](QListWidgetItem* it) {
        if (st->updating || !it) return;
        if (it->data(Qt::UserRole + 3).toBool()) return;
        st->lastRel = it->data(Qt::UserRole).toString();
        st->lastMs = QDateTime::currentMSecsSinceEpoch();
        api->toggleLocalEntry(st->lastRel,
                              it->data(Qt::UserRole + 1).toBool(),
                              it->checkState() == Qt::Checked);
    });

    // 点在行上（不一定正好点在勾选框里）也算勾选，避免"点了没反应"
    connect(list, &QListWidget::itemClicked, this, [=](QListWidgetItem* it) {
        if (!it) return;
        if (it->data(Qt::UserRole + 3).toBool()) return;
        st->pendRel = it->data(Qt::UserRole).toString();
        st->pendDir = it->data(Qt::UserRole + 1).toBool();
        st->pendWant = (it->checkState() != Qt::Checked);
        clickTimer->start();   // 220ms 内没有第二次点击才执行，双击不算勾选
    });

    connect(clickTimer, &QTimer::timeout, this, [=]() {
        if (st->pendRel.isEmpty()) return;
        const QString rel = st->pendRel;
        const bool dir = st->pendDir;
        const bool want = st->pendWant;
        st->pendRel.clear();
        if (rel == st->lastRel &&
            QDateTime::currentMSecsSinceEpoch() - st->lastMs < 700) {
            return;   // 刚才点的是勾选框，itemChanged 已经处理过
        }
        api->toggleLocalEntry(rel, dir, want);
    });

    connect(list, &QListWidget::itemDoubleClicked, this, [=](QListWidgetItem* it) {
        clickTimer->stop();
        st->pendRel.clear();
        if (!it || !it->data(Qt::UserRole + 1).toBool()) return;
        if (it->data(Qt::UserRole + 3).toBool()) return;
        api->localEnter(it->data(Qt::UserRole + 2).toString());
    });

    connect(upB, &QPushButton::clicked, this, [=]() { api->localBack(); });
    connect(allB, &QPushButton::clicked, this, [=]() { api->setLocalAll(true); });
    connect(noneB, &QPushButton::clicked, this, [=]() { api->setLocalAll(false); });
    connect(doneB, &QPushButton::clicked, dlg, &QDialog::accept);

    QMetaObject::Connection conn = connect(api, &KopiaApi::localChanged, dlg, [=]() { reload(); });

    reload();
    dlg->exec();

    disconnect(conn);
    delete dlg;

    setStatusText(QStringLiteral("勾选结果已写进排除规则，记得点「保存规则」才真正生效。"));
}

// ---------------------------------------------------------------- 浏览 / 部分恢复

SnapshotBrowseDialog::SnapshotBrowseDialog(KopiaApi* api_, const QString& snapshotId,
                                           const QString& rootObj, QWidget* parent)
    : QDialog(parent), api(api_) {
    setWindowTitle(QStringLiteral("浏览备份内容"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setMinimumSize(840, 580);
    resize(970, 700);

    m_lastDir = appValue(QStringLiteral("backupLastRestoreDir"));

    QVBoxLayout* v = new QVBoxLayout(this);
    v->setContentsMargins(18, 16, 18, 14);
    v->setSpacing(10);

    QLabel* title = new QLabel(QStringLiteral("浏览备份内容"), this);
    title->setObjectName(QStringLiteral("pageTitle"));
    v->addWidget(title);

    pathLabel = new QLabel(QStringLiteral("根目录"), this);
    pathLabel->setObjectName(QStringLiteral("mono"));
    pathLabel->setWordWrap(true);
    v->addWidget(pathLabel);

    QVBoxLayout* body = nullptr;
    QFrame* card = newCard(this, &body);
    list = new QListWidget(card);
    body->addWidget(list);
    v->addWidget(card, 1);

    summaryLabel = new QLabel(this);
    summaryLabel->setObjectName(QStringLiteral("hint"));
    v->addWidget(summaryLabel);

    QHBoxLayout* row = new QHBoxLayout;
    row->setSpacing(8);
    upBtn = new QPushButton(QStringLiteral("上一级"), this);
    enterBtn = new QPushButton(QStringLiteral("进入文件夹"), this);
    restoreHereBtn = new QPushButton(QStringLiteral("恢复当前文件夹…"), this);
    restoreBtn = new QPushButton(QStringLiteral("恢复选中项…"), this);
    restoreBtn->setObjectName(QStringLiteral("primary"));
    row->addWidget(upBtn);
    row->addWidget(enterBtn);
    row->addStretch(1);
    row->addWidget(restoreHereBtn);
    row->addWidget(restoreBtn);
    v->addLayout(row);

    opLabel = new QLabel(this);
    opLabel->setWordWrap(true);
    opLabel->hide();
    v->addWidget(opLabel);

    QPushButton* closeBtn = new QPushButton(QStringLiteral("关闭"), this);
    QHBoxLayout* foot = new QHBoxLayout;
    foot->addStretch();
    foot->addWidget(closeBtn);
    v->addLayout(foot);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::close);

    connect(list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* it) {
        if (!it) return;
        if (it->data(Qt::UserRole + 1).toBool()) {
            api->browseEnter(it->data(Qt::UserRole + 2).toString(), it->data(Qt::UserRole).toString());
        }
    });
    connect(list, &QListWidget::itemSelectionChanged, this, [this]() { updateButtons(); });
    connect(upBtn, &QPushButton::clicked, this, [this]() { api->browseBack(); });
    connect(enterBtn, &QPushButton::clicked, this, [this]() {
        QListWidgetItem* it = list->currentItem();
        if (!it || !it->data(Qt::UserRole + 1).toBool()) return;
        api->browseEnter(it->data(Qt::UserRole + 2).toString(), it->data(Qt::UserRole).toString());
    });
    connect(restoreBtn, &QPushButton::clicked, this, [this]() { restoreSelected(true); });
    connect(restoreHereBtn, &QPushButton::clicked, this, [this]() { restoreSelected(false); });

    connect(api, &KopiaApi::browseChanged, this, [this]() { reload(); });
    connect(api, &KopiaApi::restoreChanged, this, [this]() {
        if (api->restoreRunning()) {
            opLabel->setStyleSheet(QStringLiteral("color:#1c2430; font-size:13px;"));
            opLabel->setText(api->restoreProgress());
            opLabel->show();
        } else if (!api->lastRestoreText().isEmpty()) {
            opLabel->setStyleSheet(QStringLiteral("color:#12a05c; font-size:13px;"));
            opLabel->setText(QStringLiteral("恢复") + api->lastRestoreText());
            opLabel->show();
        }
    });
    connect(api, &KopiaApi::errorOccurred, this, [this](const QString& text) {
        opLabel->setStyleSheet(QStringLiteral("color:#c0392b; font-size:13px;"));
        opLabel->setText(text);
        opLabel->show();
    });

    api->browseSnapshot(snapshotId, rootObj);
    reload();
}

SnapshotBrowseDialog::~SnapshotBrowseDialog() {
    // 关掉浏览时清空浏览状态，避免影响主窗口下一次操作
    if (api) api->browseClose();
}

void SnapshotBrowseDialog::reload() {
    pathLabel->setText(api->browsePathText().isEmpty() ? QStringLiteral("根目录") : api->browsePathText());
    summaryLabel->setText(api->browseSummary());

    list->clear();
    const QVariantList entries = api->browseEntries();
    for (const QVariant& ve : entries) {
        const QVariantMap m = ve.toMap();
        const bool isDir = m.value(QStringLiteral("isDir")).toBool();
        const QString name = m.value(QStringLiteral("name")).toString();
        const QString size = m.value(QStringLiteral("sizeText")).toString();
        QString text = isDir ? QStringLiteral("%1/").arg(name) : name;
        if (!size.isEmpty()) text += QStringLiteral("      ") + size;
        QListWidgetItem* it = new QListWidgetItem(text, list);
        it->setData(Qt::UserRole, m.value(QStringLiteral("obj")));
        it->setData(Qt::UserRole + 1, isDir);
        it->setData(Qt::UserRole + 2, name);
    }
    updateButtons();
}

void SnapshotBrowseDialog::updateButtons() {
    QListWidgetItem* it = list->currentItem();
    const bool has = it != nullptr;
    enterBtn->setEnabled(has && it->data(Qt::UserRole + 1).toBool());
    restoreBtn->setEnabled(has);
    upBtn->setEnabled(true);
    restoreHereBtn->setEnabled(true);
}

void SnapshotBrowseDialog::restoreSelected(bool useSelection) {
    QString start = m_lastDir;
    if (start.isEmpty() || !QFileInfo(start).exists()) start.clear();

    const QString target = QFileDialog::getExistingDirectory(
        this, QStringLiteral("恢复到哪个文件夹"), start);
    if (target.isEmpty()) return;

    m_lastDir = target;
    saveAppValue(QStringLiteral("backupLastRestoreDir"), target);

    if (useSelection) {
        QListWidgetItem* it = list->currentItem();
        if (!it) {
            QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先选中一个文件或文件夹。"));
            return;
        }
        const bool isDir = it->data(Qt::UserRole + 1).toBool();
        const QString name = it->data(Qt::UserRole + 2).toString();
        api->restorePartial(QDir::fromNativeSeparators(target), !isDir, name);
        opLabel->setStyleSheet(QStringLiteral("color:#1c2430; font-size:13px;"));
        opLabel->setText(QStringLiteral("开始恢复 %1 到 %2").arg(name, target));
        opLabel->show();
    } else {
        api->restorePartial(QDir::fromNativeSeparators(target), false, QString());
        opLabel->setStyleSheet(QStringLiteral("color:#1c2430; font-size:13px;"));
        opLabel->setText(QStringLiteral("开始恢复当前文件夹到 %1").arg(target));
        opLabel->show();
    }
}