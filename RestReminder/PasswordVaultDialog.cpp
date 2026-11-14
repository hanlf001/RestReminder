#include "PasswordVaultDialog.h"
#include "EntryEditDialog.h"
#include "Totp.h"

#include <QTableWidget>
#include <QTableWidgetItem>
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
#include <QFile>
#include <QTextStream>
#include <QSettings>
#include <QCloseEvent>
#include <QScreen>

static const char* kGeoKey = "vaultWinGeo";

PasswordVaultDialog::PasswordVaultDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("密码库"));
    resize(980, 580);

    QVBoxLayout* mainLay = new QVBoxLayout(this);

    QHBoxLayout* topLay = new QHBoxLayout;
    topLay->addWidget(new QLabel(QStringLiteral("分类："), this));
    categoryFilter_ = new QComboBox(this);
    categoryFilter_->addItem(QStringLiteral("全部"));
    topLay->addWidget(categoryFilter_);

    topLay->addSpacing(15);
    topLay->addWidget(new QLabel(QStringLiteral("搜索："), this));
    searchEdit_ = new QLineEdit(this);
    searchEdit_->setPlaceholderText(QStringLiteral("输入标题/用户名/网址关键字..."));
    topLay->addWidget(searchEdit_, 1);
    mainLay->addLayout(topLay);

    // 排序行：置顶 / 上移一条 / 下移一条 / 置底
    QHBoxLayout* sortLay = new QHBoxLayout;
    sortLay->addWidget(new QLabel(QStringLiteral("排序："), this));
    moveTopBtn_ = new QPushButton(QStringLiteral("置顶"), this);
    moveUpBtn_ = new QPushButton(QStringLiteral("上移一条"), this);
    moveDownBtn_ = new QPushButton(QStringLiteral("下移一条"), this);
    moveBottomBtn_ = new QPushButton(QStringLiteral("置底"), this);
    sortLay->addWidget(moveTopBtn_);
    sortLay->addWidget(moveUpBtn_);
    sortLay->addWidget(moveDownBtn_);
    sortLay->addWidget(moveBottomBtn_);
    QLabel* sortHint = new QLabel(QStringLiteral("选中一行后调整顺序，顺序会自动保存"), this);
    sortHint->setStyleSheet(QStringLiteral("color:#888;"));
    sortLay->addSpacing(10);
    sortLay->addWidget(sortHint);
    sortLay->addStretch();
    mainLay->addLayout(sortLay);

    table_ = new QTableWidget(this);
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
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->verticalHeader()->setVisible(false);
    mainLay->addWidget(table_);

    QHBoxLayout* btnLay = new QHBoxLayout;
    QPushButton* addBtn = new QPushButton(QStringLiteral("新增"), this);
    editBtn_ = new QPushButton(QStringLiteral("编辑"), this);
    delBtn_ = new QPushButton(QStringLiteral("删除"), this);
    copyUserBtn_ = new QPushButton(QStringLiteral("复制用户名"), this);
    copyPwdBtn_ = new QPushButton(QStringLiteral("复制密码"), this);
    QPushButton* copyTotpBtn = new QPushButton(QStringLiteral("复制动态码"), this);
    QPushButton* exportBtn = new QPushButton(QStringLiteral("导出 CSV"), this);
    QPushButton* lockBtn = new QPushButton(QStringLiteral("立即锁定"), this);
    QPushButton* closeBtn = new QPushButton(QStringLiteral("关闭"), this);

    btnLay->addWidget(addBtn);
    btnLay->addWidget(editBtn_);
    btnLay->addWidget(delBtn_);
    btnLay->addSpacing(10);
    btnLay->addWidget(copyUserBtn_);
    btnLay->addWidget(copyPwdBtn_);
    btnLay->addWidget(copyTotpBtn);
    btnLay->addWidget(exportBtn);
    btnLay->addStretch();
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

    // 每秒刷新 TOTP 列
    totpTimer_ = new QTimer(this);
    totpTimer_->setInterval(1000);
    connect(totpTimer_, &QTimer::timeout, this, &PasswordVaultDialog::onRefreshTotp);
    totpTimer_->start();

    connect(&CryptoVault::instance(), &CryptoVault::locked,
            this, &PasswordVaultDialog::onVaultLocked);

    onSelectionChanged();
    reloadTable();

    // 布局建好之后再恢复上次拖动的窗口大小/位置（与音乐播放器一致的做法，
    // 否则 layout 的 minimumSizeHint 会把尺寸顶回去）
    {
        QSettings st("MyCompany", "RestReminderApp");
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

    table_->setRowCount(visibleRows_.size());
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
    }
    table_->resizeColumnsToContents();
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
        } else {
            QString code = Totp::generate(e.totpSecret);
            int rem = Totp::remainingSeconds();
            it->setText(QStringLiteral("%1  (%2s)").arg(code).arg(rem));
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

    auto ret = QMessageBox::question(this, QStringLiteral("确认删除"),
        QStringLiteral("确定要删除「%1」这条记录吗？此操作不可恢复。").arg(e.title),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (ret != QMessageBox::Yes) return;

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
    reject();
}

void PasswordVaultDialog::onRefreshTotp() {
    if (table_->isVisible()) updateTotpColumn();
}

void PasswordVaultDialog::done(int r) {
    QSettings st("MyCompany", "RestReminderApp");
    st.setValue(kGeoKey, saveGeometry());
    QDialog::done(r);
}

PasswordVaultDialog::~PasswordVaultDialog() {
    // 程序退出时窗口可能还开着，这里兜底再存一次
    QSettings st("MyCompany", "RestReminderApp");
    st.setValue(kGeoKey, saveGeometry());
}

void PasswordVaultDialog::closeEvent(QCloseEvent* e) {
    QSettings st("MyCompany", "RestReminderApp");
    st.setValue(kGeoKey, saveGeometry());
    QDialog::closeEvent(e);
}
