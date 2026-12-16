#include "PasswordVaultDialog.h"
#include "EntryEditDialog.h"
#include "Totp.h"
#include "UiKit.h"

#include <QTableWidget>
#include <QTableWidgetItem>
#include <QFrame>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QClipboard>
#include <QGuiApplication>
#include <QTimer>
#include <QDateTime>
#include <QFileDialog>
#include <QFontMetricsF>
#include <QFile>
#include <QTextStream>
#include <QSettings>
#include <QCloseEvent>
#include <QScreen>

static const char* kGeoKey = "vaultWinGeo";

// 工具条里两组按钮之间的竖分隔线
static QFrame* vSep(QWidget* parent) {
    QFrame* sep = new QFrame(parent);
    sep->setObjectName(QStringLiteral("vsep"));
    sep->setFixedSize(1, 16);
    return sep;
}

PasswordVaultDialog::PasswordVaultDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("密码库"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    resize(1000, 620);
    Ui::applyLight(this);

    QVBoxLayout* mainLay = new QVBoxLayout(this);
    mainLay->setContentsMargins(24, 20, 24, 16);
    mainLay->setSpacing(12);

    // —— 页头：标题 + 记录数，右边是搜索和分类筛选
    QHBoxLayout* headLay = new QHBoxLayout;
    headLay->setSpacing(10);
    QLabel* title = new QLabel(QStringLiteral("密码库"), this);
    title->setObjectName(QStringLiteral("pageTitle"));
    countLabel_ = new QLabel(this);
    countLabel_->setObjectName(QStringLiteral("pageSub"));
    searchEdit_ = new QLineEdit(this);
    searchEdit_->setPlaceholderText(QStringLiteral("搜索标题 / 用户名 / 网址 / 备注…"));
    searchEdit_->setClearButtonEnabled(true);
    searchEdit_->setFixedWidth(280);
    categoryFilter_ = new QComboBox(this);
    categoryFilter_->setFixedWidth(150);
    categoryFilter_->addItem(QStringLiteral("全部"));

    headLay->addWidget(title);
    headLay->addSpacing(6);
    headLay->addWidget(countLabel_);
    headLay->addStretch(1);
    headLay->addWidget(searchEdit_);
    headLay->addWidget(categoryFilter_);
    mainLay->addLayout(headLay);

    // —— 表格卡：工具条 + 列表
    QVBoxLayout* cb = nullptr;
    QFrame* card = Ui::newCard(this, &cb, "card", 10, 8);
    mainLay->addWidget(card, 1);

    // 工具条一律只放图标，说明放 tooltip（悬停显示）
    QPushButton* addBtn = Ui::makeIconBtn(QStringLiteral("plus"), QStringLiteral("新增一条记录"), card, "primary", "xs");
    editBtn_ = Ui::makeIconBtn(QStringLiteral("pencil"), QStringLiteral("编辑选中的记录"), card, "", "xs");
    delBtn_ = Ui::makeIconBtn(QStringLiteral("trash"), QStringLiteral("删除选中的记录"), card, "danger", "xs");
    copyUserBtn_ = Ui::makeIconBtn(QStringLiteral("user"), QStringLiteral("复制用户名"), card, "", "xs");
    copyPwdBtn_ = Ui::makeIconBtn(QStringLiteral("key"), QStringLiteral("复制密码"), card, "", "xs");
    QPushButton* copyTotpBtn = Ui::makeIconBtn(QStringLiteral("clock"), QStringLiteral("复制动态码"), card, "", "xs");
    QPushButton* exportBtn = Ui::makeIconBtn(QStringLiteral("download"), QStringLiteral("把全部记录导出为 CSV 文件"), card, "", "xs");
    // 排序：置顶 / 上移一条 / 下移一条 / 置底
    moveTopBtn_ = Ui::makeIconBtn(QStringLiteral("top"), QStringLiteral("移到最前面"), card, "", "xs");
    moveUpBtn_ = Ui::makeIconBtn(QStringLiteral("chev-up"), QStringLiteral("上移一条"), card, "", "xs");
    moveDownBtn_ = Ui::makeIconBtn(QStringLiteral("chev-down"), QStringLiteral("下移一条"), card, "", "xs");
    moveBottomBtn_ = Ui::makeIconBtn(QStringLiteral("bottom"), QStringLiteral("移到最后面"), card, "", "xs");

    QHBoxLayout* tools = new QHBoxLayout;
    tools->setSpacing(6);
    tools->addWidget(addBtn);
    tools->addWidget(editBtn_);
    tools->addWidget(delBtn_);
    tools->addWidget(vSep(card));
    tools->addWidget(copyUserBtn_);
    tools->addWidget(copyPwdBtn_);
    tools->addWidget(copyTotpBtn);
    tools->addWidget(exportBtn);
    tools->addStretch(1);
    QLabel* sortHint = new QLabel(QStringLiteral("选中一行后调整顺序，顺序会自动保存"), card);
    sortHint->setObjectName(QStringLiteral("hint"));
    tools->addWidget(sortHint);
    tools->addSpacing(4);
    tools->addWidget(moveTopBtn_);
    tools->addWidget(moveUpBtn_);
    tools->addWidget(moveDownBtn_);
    tools->addWidget(moveBottomBtn_);
    cb->addLayout(tools);

    table_ = new QTableWidget(card);
    table_->setColumnCount(6);
    table_->setHorizontalHeaderLabels({
        QStringLiteral("标题"),
        QStringLiteral("用户名"),
        QStringLiteral("分类"),
        QStringLiteral("动态码"),
        QStringLiteral("网址"),
        QStringLiteral("备注")
    });
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setAlternatingRowColors(true);
    table_->setShowGrid(false);
    table_->setWordWrap(false);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->horizontalHeader()->setHighlightSections(false);
    // 表头文字和单元格一样靠左，宽列（备注）上不会飘到中间去
    table_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    table_->verticalHeader()->setVisible(false);
    table_->verticalHeader()->setDefaultSectionSize(36);
    cb->addWidget(table_, 1);

    // —— 底部：提示 + 锁定 / 关闭
    QPushButton* lockBtn = Ui::makeIconBtn(QStringLiteral("lock"), QStringLiteral("立即锁定密码库，需要重新输入主密码"), this);
    QPushButton* closeBtn = Ui::makeBtn(QStringLiteral("关闭"), this);

    QHBoxLayout* btnLay = new QHBoxLayout;
    btnLay->setSpacing(8);
    QLabel* tip = new QLabel(QStringLiteral("双击条目可编辑；复制出去的内容 20 秒后自动从剪贴板清除"), this);
    tip->setObjectName(QStringLiteral("hint"));
    btnLay->addWidget(tip);
    btnLay->addStretch(1);
    btnLay->addWidget(lockBtn);
    btnLay->addWidget(closeBtn);
    mainLay->addLayout(btnLay);

    connect(addBtn, &QPushButton::clicked, this, &PasswordVaultDialog::onAdd);
    connect(editBtn_, &QPushButton::clicked, this, &PasswordVaultDialog::onEdit);
    connect(delBtn_, &QPushButton::clicked, this, &PasswordVaultDialog::onDelete);
    connect(moveTopBtn_, &QPushButton::clicked, this, &PasswordVaultDialog::onMoveTop);
    connect(moveUpBtn_, &QPushButton::clicked, this, &PasswordVaultDialog::onMoveUp);
    connect(moveDownBtn_, &QPushButton::clicked, this, &PasswordVaultDialog::onMoveDown);
    connect(moveBottomBtn_, &QPushButton::clicked, this, &PasswordVaultDialog::onMoveBottom);
    connect(copyUserBtn_, &QPushButton::clicked, this, &PasswordVaultDialog::onCopyUsername);
    connect(copyPwdBtn_, &QPushButton::clicked, this, &PasswordVaultDialog::onCopyPassword);
    connect(copyTotpBtn, &QPushButton::clicked, this, &PasswordVaultDialog::onCopyTotp);
    connect(exportBtn, &QPushButton::clicked, this, &PasswordVaultDialog::onExportCsv);
    connect(lockBtn, &QPushButton::clicked, this, &PasswordVaultDialog::onLock);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    connect(table_, &QTableWidget::itemDoubleClicked, this, &PasswordVaultDialog::onEdit);
    connect(table_, &QTableWidget::itemSelectionChanged, this, &PasswordVaultDialog::onSelectionChanged);
    connect(categoryFilter_, &QComboBox::currentTextChanged, this, &PasswordVaultDialog::onFilterChanged);
    connect(searchEdit_, &QLineEdit::textChanged, this, &PasswordVaultDialog::onFilterChanged);

    clipboardTimer_ = new QTimer(this);
    clipboardTimer_->setSingleShot(true);
    connect(clipboardTimer_, &QTimer::timeout, this, [this]() {
        QClipboard* cb = QGuiApplication::clipboard();
        if (cb->text() == lastCopied_) cb->clear();
        lastCopied_.clear();
    });

    // 每秒刷新 TOTP 列：只在窗口显示期间跑，隐藏或锁库后停掉
    totpTimer_ = new QTimer(this);
    totpTimer_->setInterval(1000);
    connect(totpTimer_, &QTimer::timeout, this, &PasswordVaultDialog::onRefreshTotp);

    connect(&CryptoVault::instance(), &CryptoVault::locked,
            this, &PasswordVaultDialog::onVaultLocked);

    onSelectionChanged();
    reloadTable();

    // 布局建好之后再恢复上次拖动的窗口大小/位置（与音乐播放器一致的做法，
    // 否则 layout 的 minimumSizeHint 会把尺寸顶回去）
    {
        QSettings st(AppSettings::org(), AppSettings::app());
        QByteArray geo = st.value(kGeoKey).toByteArray();
        if (!geo.isEmpty()) {
            restoreGeometry(geo);
            // 防御：记录异常过小时兜底到默认尺寸
            if (width() < 760 || height() < 450) {
                resize(qMax(width(), 980), qMax(height(), 580));
            }
            // 防御：显示器布局变了，上次的坐标可能已经在屏幕之外
            bool onScreen = false;
            QRect fr = frameGeometry();
            for (QScreen* s : QGuiApplication::screens()) {
                if (s->availableGeometry().intersects(fr)) { onScreen = true; break; }
            }
            if (!onScreen) {
                resize(980, 580);
                QScreen* s = QGuiApplication::primaryScreen();
                if (s) move(s->availableGeometry().center() - rect().center());
            }
        }
    }
    Ui::keepOnScreen(this);
}

QStringList PasswordVaultDialog::collectCategories() const {
    QStringList cats;
    for (const auto& e : entries_) {
        if (!e.category.isEmpty() && !cats.contains(e.category))
            cats.append(e.category);
    }
    cats.sort(Qt::CaseInsensitive);
    return cats;
}

void PasswordVaultDialog::reloadTable() {
    entries_ = CryptoVault::instance().entries();

    QString curCat = categoryFilter_->currentText();
    categoryFilter_->blockSignals(true);
    categoryFilter_->clear();
    categoryFilter_->addItem(QStringLiteral("全部"));
    categoryFilter_->addItems(collectCategories());
    int idx = categoryFilter_->findText(curCat);
    categoryFilter_->setCurrentIndex(idx >= 0 ? idx : 0);
    categoryFilter_->blockSignals(false);

    QString cat = categoryFilter_->currentText();
    QString kw = searchEdit_->text().trimmed().toLower();

    visibleRows_.clear();
    for (int i = 0; i < entries_.size(); ++i) {
        const VaultEntry& e = entries_[i];
        if (cat != QStringLiteral("全部") && e.category != cat) continue;
        if (!kw.isEmpty()) {
            QString blob = (e.title + " " + e.username + " " + e.url + " " + e.notes).toLower();
            if (!blob.contains(kw)) continue;
        }
        visibleRows_.append(i);
    }

    // 页头显示共几条；筛选后显示“几条 / 共几条”
    countLabel_->setText(visibleRows_.size() == entries_.size()
        ? QStringLiteral("共 %1 条").arg(entries_.size())
        : QStringLiteral("显示 %1 / %2 条")
              .arg(visibleRows_.size()).arg(entries_.size()));
    table_->setRowCount(visibleRows_.size());

    // 动态码用等宽字体，数字宽度一致不跳动
    QFont codeFont = table_->font();
    codeFont.setFamily(QStringLiteral("Consolas"));
    codeFont.setBold(true);

    for (int r = 0; r < visibleRows_.size(); ++r) {
        const VaultEntry& e = entries_[visibleRows_[r]];
        auto setItem = [&](int col, const QString& text) {
            QTableWidgetItem* it = new QTableWidgetItem(text);
            table_->setItem(r, col, it);
        };
        setItem(0, e.title);
        setItem(1, e.username);
        setItem(2, e.category);
        setItem(4, e.url);
        setItem(5, e.notes);
        // 动态码列占位，onRefreshTotp 里填
        setItem(3, QStringLiteral("—"));
        table_->item(r, 3)->setFont(codeFont);
    }
    table_->resizeColumnsToContents();
    // 动态码列按最宽的内容（“000000  (00s)”）留够宽度，免得每秒刷新时被截成省略号
    const qreal codeW = QFontMetricsF(codeFont).horizontalAdvance(QStringLiteral("000000  (00s)")) + 28;
    if (table_->columnWidth(3) < codeW)
        table_->setColumnWidth(3, static_cast<int>(codeW));
    table_->resizeRowsToContents();
    onRefreshTotp();
    onSelectionChanged();
}

void PasswordVaultDialog::updateTotpColumn() {
    for (int r = 0; r < visibleRows_.size(); ++r) {
        const VaultEntry& e = entries_[visibleRows_[r]];
        QTableWidgetItem* it = table_->item(r, 3);
        if (!it) continue;
        if (e.totpSecret.isEmpty()) {
            it->setText(QStringLiteral("—"));
            it->setForeground(QColor(QStringLiteral("#6b7a8d")));
        } else {
            QString code = Totp::generate(e.totpSecret);
            int rem = Totp::remainingSeconds();
            it->setText(QStringLiteral("%1  (%2s)").arg(code).arg(rem));
            it->setForeground(QColor(QStringLiteral("#2b6ef2")));
        }
    }
}

VaultEntry PasswordVaultDialog::currentEntry() const {
    int row = table_->currentRow();
    if (row < 0 || row >= visibleRows_.size()) return VaultEntry();
    return entries_[visibleRows_[row]];
}

void PasswordVaultDialog::onSelectionChanged() {
    bool has = table_->currentRow() >= 0 && table_->currentRow() < visibleRows_.size();
    if (editBtn_) editBtn_->setEnabled(has);
    if (delBtn_) delBtn_->setEnabled(has);
    if (copyUserBtn_) copyUserBtn_->setEnabled(has);
    if (copyPwdBtn_) copyPwdBtn_->setEnabled(has);

    // 排序按钮：没选中或者已经到边界时禁用，避免点了没反应
    int row = table_->currentRow();
    bool atTop = !has || row <= 0;
    bool atBottom = !has || row >= visibleRows_.size() - 1;
    if (moveTopBtn_)    moveTopBtn_->setEnabled(has && !atTop);
    if (moveUpBtn_)     moveUpBtn_->setEnabled(has && !atTop);
    if (moveDownBtn_)   moveDownBtn_->setEnabled(has && !atBottom);
    if (moveBottomBtn_) moveBottomBtn_->setEnabled(has && !atBottom);
}

void PasswordVaultDialog::onFilterChanged() { reloadTable(); }

void PasswordVaultDialog::onAdd() {
    EntryEditDialog dlg(nullptr, collectCategories(), this);
    if (dlg.exec() != QDialog::Accepted) return;
    entries_.append(dlg.entry());
    CryptoVault::instance().setEntries(entries_);
    CryptoVault::instance().save();
    reloadTable();
}

void PasswordVaultDialog::onEdit() {
    int row = table_->currentRow();
    if (row < 0 || row >= visibleRows_.size()) return;
    int idx = visibleRows_[row];
    VaultEntry e = entries_[idx];

    EntryEditDialog dlg(&e, collectCategories(), this);
    if (dlg.exec() != QDialog::Accepted) return;
    entries_[idx] = dlg.entry();
    CryptoVault::instance().setEntries(entries_);
    CryptoVault::instance().save();
    reloadTable();
    table_->selectRow(row);
}

void PasswordVaultDialog::onDelete() {
    int row = table_->currentRow();
    if (row < 0 || row >= visibleRows_.size()) return;
    int idx = visibleRows_[row];
    const VaultEntry& e = entries_[idx];

    if (!Ui::confirm(this, QStringLiteral("删除记录"),
                     QStringLiteral("确定要删除「%1」这条记录吗？此操作不可恢复。").arg(e.title),
                     QStringLiteral("删除"), true))
        return;

    entries_.removeAt(idx);
    CryptoVault::instance().setEntries(entries_);
    CryptoVault::instance().save();
    reloadTable();
}

void PasswordVaultDialog::onMoveTop()    { moveCurrentEntry(0); }
void PasswordVaultDialog::onMoveUp()     { moveCurrentEntry(1); }
void PasswordVaultDialog::onMoveDown()   { moveCurrentEntry(2); }
void PasswordVaultDialog::onMoveBottom() { moveCurrentEntry(3); }

void PasswordVaultDialog::moveCurrentEntry(int where) {
    int row = table_->currentRow();
    if (row < 0 || row >= visibleRows_.size()) return;
    int idx = visibleRows_[row];
    if (idx < 0 || idx >= entries_.size()) return;

    int newIdx = idx;
    switch (where) {
    case 0: {   // 置顶
        if (idx == 0) return;
        VaultEntry e = entries_.takeAt(idx);
        entries_.prepend(e);
        newIdx = 0;
        break;
    }
    case 3: {   // 置底
        if (idx == entries_.size() - 1) return;
        VaultEntry e = entries_.takeAt(idx);
        entries_.append(e);
        newIdx = entries_.size() - 1;
        break;
    }
    case 1: {   // 上移一条：和"当前可见的前一条"交换，过滤状态下也能看到变化
        if (row == 0) return;
        int prevIdx = visibleRows_[row - 1];
        VaultEntry tmp = entries_[prevIdx];
        entries_[prevIdx] = entries_[idx];
        entries_[idx] = tmp;
        newIdx = prevIdx;
        break;
    }
    case 2: {   // 下移一条
        if (row == visibleRows_.size() - 1) return;
        int nextIdx = visibleRows_[row + 1];
        VaultEntry tmp = entries_[nextIdx];
        entries_[nextIdx] = entries_[idx];
        entries_[idx] = tmp;
        newIdx = nextIdx;
        break;
    }
    default:
        return;
    }

    // 顺序是 entries_ 的原样顺序，写回并落盘
    CryptoVault::instance().setEntries(entries_);
    CryptoVault::instance().save();
    reloadTable();

    int newRow = visibleRows_.indexOf(newIdx);
    if (newRow >= 0) table_->selectRow(newRow);
    onSelectionChanged();
}

void PasswordVaultDialog::startClipboardClearTimer() {
    clipboardTimer_->start(20000);
}

void PasswordVaultDialog::onCopyUsername() {
    VaultEntry e = currentEntry();
    if (e.username.isEmpty()) return;
    QGuiApplication::clipboard()->setText(e.username);
    lastCopied_ = e.username;
    startClipboardClearTimer();
}

void PasswordVaultDialog::onCopyPassword() {
    VaultEntry e = currentEntry();
    if (e.password.isEmpty()) return;
    QGuiApplication::clipboard()->setText(e.password);
    lastCopied_ = e.password;
    startClipboardClearTimer();
}

void PasswordVaultDialog::onCopyTotp() {
    VaultEntry e = currentEntry();
    if (e.totpSecret.isEmpty()) return;
    QString code = Totp::generate(e.totpSecret);
    if (code.isEmpty()) return;
    QGuiApplication::clipboard()->setText(code);
    lastCopied_ = code;
    startClipboardClearTimer();
}

void PasswordVaultDialog::onExportCsv() {
    QString path = QFileDialog::getSaveFileName(this,
        QStringLiteral("导出密码库 CSV"),
        QDir::homePath() + QStringLiteral("/vault_export.csv"),
        QStringLiteral("CSV 文件 (*.csv)"));
    if (path.isEmpty()) return;

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QMessageBox::warning(this, QStringLiteral("导出失败"),
            QStringLiteral("无法写入文件：%1").arg(path));
        return;
    }
    // UTF-8 BOM，Excel 打开中文不乱码
    f.write("\xEF\xBB\xBF", 3);
    QTextStream ts(&f);
    ts.setCodec("UTF-8");

    auto csvEscape = [](const QString& s) -> QString {
        if (s.contains(',') || s.contains('"') || s.contains('\n') || s.contains('\r')) {
            return QStringLiteral("\"") + QString(s).replace("\"", "\"\"") + QStringLiteral("\"");
        }
        return s;
    };

    ts << "title,url,username,password,category,notes,totpSecret\n";
    for (const auto& e : entries_) {
        ts << csvEscape(e.title) << ","
           << csvEscape(e.url) << ","
           << csvEscape(e.username) << ","
           << csvEscape(e.password) << ","
           << csvEscape(e.category) << ","
           << csvEscape(e.notes) << ","
           << csvEscape(e.totpSecret) << "\n";
    }
    f.close();
    QMessageBox::information(this, QStringLiteral("导出成功"),
        QStringLiteral("已导出 %1 条记录到：\n%2\n\n"
                       "提示：此文件是<b>明文</b>，导出后请妥善保管，用完即删。")
            .arg(entries_.size()).arg(path));
}

void PasswordVaultDialog::onLock() {
    CryptoVault::instance().lock();
}

void PasswordVaultDialog::onVaultLocked() {
    if (totpTimer_) totpTimer_->stop();
    reject();
}

void PasswordVaultDialog::showEvent(QShowEvent* e) {
    QDialog::showEvent(e);
    if (totpTimer_) totpTimer_->start();
    onRefreshTotp();
}

void PasswordVaultDialog::hideEvent(QHideEvent* e) {
    if (totpTimer_) totpTimer_->stop();
    QDialog::hideEvent(e);
}

void PasswordVaultDialog::onRefreshTotp() {
    if (table_->isVisible()) updateTotpColumn();
}

void PasswordVaultDialog::done(int r) {
    QSettings st(AppSettings::org(), AppSettings::app());
    st.setValue(kGeoKey, saveGeometry());
    QDialog::done(r);
}

PasswordVaultDialog::~PasswordVaultDialog() {
    // 程序退出时窗口可能还开着，这里兜底再存一次
    QSettings st(AppSettings::org(), AppSettings::app());
    st.setValue(kGeoKey, saveGeometry());
}

void PasswordVaultDialog::closeEvent(QCloseEvent* e) {
    QSettings st(AppSettings::org(), AppSettings::app());
    st.setValue(kGeoKey, saveGeometry());
    QDialog::closeEvent(e);
}
