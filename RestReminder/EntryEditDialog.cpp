#include "EntryEditDialog.h"

#include "UiKit.h"

#include <QLineEdit>
#include <QComboBox>
#include <QTextEdit>
#include <QPushButton>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QMessageBox>
#include <QRandomGenerator>
#include <QClipboard>
#include <QGuiApplication>
#include <QDateTime>
#include <QSettings>

EntryEditDialog::EntryEditDialog(const VaultEntry* entry, const QStringList& existingCategories,
                                 QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(entry ? QStringLiteral("编辑条目") : QStringLiteral("新增条目"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setMinimumWidth(520);
    Ui::applyLight(this);

    QVBoxLayout* mainLay = new QVBoxLayout(this);
    mainLay->setContentsMargins(24, 20, 24, 16);
    mainLay->setSpacing(14);

    QLabel* title = new QLabel(entry ? QStringLiteral("编辑条目") : QStringLiteral("新增条目"), this);
    title->setObjectName(QStringLiteral("dialogTitle"));
    mainLay->addWidget(title);

    QGridLayout* form = new QGridLayout;
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(10);
    form->setColumnMinimumWidth(0, 76);
    // 表单行：左标签，右控件（可以再跟一两个并排的小按钮）
    auto addRow = [this, form](int row, const QString& label, QWidget* field,
                               const QList<QWidget*>& extras) {
        QLabel* l = new QLabel(label, this);
        l->setObjectName(QStringLiteral("formLabel"));
        form->addWidget(l, row, 0, 1, 1, Qt::AlignLeft | Qt::AlignVCenter);
        if (extras.isEmpty()) {
            form->addWidget(field, row, 1);
            return;
        }
        QHBoxLayout* h = new QHBoxLayout;
        h->setSpacing(8);
        h->addWidget(field, 1);
        for (QWidget* w : extras) h->addWidget(w);
        form->addLayout(h, row, 1);
    };

    titleEdit_ = new QLineEdit(this);
    titleEdit_->setPlaceholderText(QStringLiteral("例如：GitHub 工作账号"));
    addRow(0, QStringLiteral("标题 *"), titleEdit_, {});

    urlEdit_ = new QLineEdit(this);
    urlEdit_->setPlaceholderText(QStringLiteral("https://…（可选）"));
    addRow(1, QStringLiteral("网址"), urlEdit_, {});

    usernameEdit_ = new QLineEdit(this);
    addRow(2, QStringLiteral("用户名"), usernameEdit_, {});

    passwordEdit_ = new QLineEdit(this);
    passwordEdit_->setEchoMode(QLineEdit::Password);
    showPwdBtn_ = Ui::makeIconBtn(QStringLiteral("eye"), QStringLiteral("显示密码"), this, "", "xs");
    showPwdBtn_->setCheckable(true);
    QPushButton* genBtn = Ui::makeIconBtn(QStringLiteral("wand"), QStringLiteral("生成一个 16 位强密码"), this, "", "xs");
    addRow(3, QStringLiteral("密码"), passwordEdit_, {showPwdBtn_, genBtn});

    totpEdit_ = new QLineEdit(this);
    totpEdit_->setPlaceholderText(QStringLiteral("base32 字符串（A-Z2-7），可选，用于 2FA 动态码"));
    addRow(4, QStringLiteral("TOTP 密钥"), totpEdit_, {});

    categoryCombo_ = new QComboBox(this);
    categoryCombo_->setEditable(true);
    categoryCombo_->addItems(existingCategories);
    categoryCombo_->setInsertPolicy(QComboBox::InsertAlphabetically);
    categoryCombo_->setEditText(QString());
    addRow(5, QStringLiteral("分类"), categoryCombo_, {});

    notesEdit_ = new QTextEdit(this);
    notesEdit_->setPlaceholderText(QStringLiteral("备注（可选）：例如密保问题、绑定手机、用途说明..."));
    notesEdit_->setFixedHeight(92);
    addRow(6, QStringLiteral("备注"), notesEdit_, {});

    mainLay->addLayout(form);

    historyBtn_ = Ui::makeIconBtn(QStringLiteral("history"), QStringLiteral("查看这组密码的历史版本"), this, "ghost", "xs");
    historyBtn_->setVisible(false);
    connect(historyBtn_, &QPushButton::clicked, this, &EntryEditDialog::onShowHistory);

    QPushButton* okBtn = Ui::makeBtn(QStringLiteral("保存"), this, "primary");
    okBtn->setDefault(true);
    QPushButton* cancelBtn = Ui::makeBtn(QStringLiteral("取消"), this);
    connect(okBtn, &QPushButton::clicked, this, &EntryEditDialog::onAccept);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(showPwdBtn_, &QPushButton::toggled, this, &EntryEditDialog::onToggleShowPassword);
    connect(genBtn, &QPushButton::clicked, this, &EntryEditDialog::onGeneratePassword);

    QHBoxLayout* btnLay = new QHBoxLayout;
    btnLay->setSpacing(8);
    btnLay->addWidget(historyBtn_);
    btnLay->addStretch(1);
    btnLay->addWidget(cancelBtn);
    btnLay->addWidget(okBtn);
    mainLay->addLayout(btnLay);

    if (entry) {
        isEditMode_ = true;
        titleEdit_->setText(entry->title);
        urlEdit_->setText(entry->url);
        usernameEdit_->setText(entry->username);
        passwordEdit_->setText(entry->password);
        categoryCombo_->setEditText(entry->category);
        notesEdit_->setPlainText(entry->notes);
        totpEdit_->setText(entry->totpSecret);

        originalPassword_ = entry->password;
        originalHistory_ = entry->passwordHistory;
        if (!originalHistory_.isEmpty()) {
            historyBtn_->setVisible(true);
        }
    }

    // 布局建好之后再恢复上次拖动的窗口大小
    {
        QSettings st(AppSettings::org(), AppSettings::app());
        QByteArray geo = st.value("entryDlgGeo").toByteArray();
        if (!geo.isEmpty()) {
            restoreGeometry(geo);
            if (width() < 520) resize(520, qMax(height(), 420));
        }
    }
    Ui::keepOnScreen(this);
}

VaultEntry EntryEditDialog::entry() const {
    VaultEntry e;
    e.title = titleEdit_->text().trimmed();
    e.url = urlEdit_->text().trimmed();
    e.username = usernameEdit_->text().trimmed();
    e.password = passwordEdit_->text();
    e.category = categoryCombo_->currentText().trimmed();
    e.notes = notesEdit_->toPlainText().trimmed();
    e.totpSecret = totpEdit_->text().trimmed();

    e.passwordHistory = originalHistory_;
    if (isEditMode_ && e.password != originalPassword_ && !originalPassword_.isEmpty()) {
        e.passwordHistory.prepend({QDateTime::currentMSecsSinceEpoch(), originalPassword_});
        while (e.passwordHistory.size() > 5) e.passwordHistory.removeLast();
    }
    return e;
}

void EntryEditDialog::onToggleShowPassword(bool show) {
    passwordVisible_ = show;
    passwordEdit_->setEchoMode(show ? QLineEdit::Normal : QLineEdit::Password);
    Ui::setBtnIcon(showPwdBtn_,
                   show ? QStringLiteral("eye-off") : QStringLiteral("eye"),
                   QColor(0x41, 0x50, 0x6a), 15,
                   show ? QStringLiteral("隐藏密码") : QStringLiteral("显示密码"));
}

void EntryEditDialog::onGeneratePassword() {
    const QString lower = QStringLiteral("abcdefghijkmnopqrstuvwxyz");
    const QString upper = QStringLiteral("ABCDEFGHJKLMNPQRSTUVWXYZ");
    const QString digits = QStringLiteral("23456789");
    const QString symbols = QStringLiteral("!@#$%^&*()-_=+[]{}<>?");
    const QString all = lower + upper + digits + symbols;

    const int len = 16;
    QString pwd;
    pwd.reserve(len);
    QRandomGenerator* rng = QRandomGenerator::system();
    pwd.append(lower.at(rng->bounded(lower.size())));
    pwd.append(upper.at(rng->bounded(upper.size())));
    pwd.append(digits.at(rng->bounded(digits.size())));
    pwd.append(symbols.at(rng->bounded(symbols.size())));
    for (int i = 4; i < len; ++i) pwd.append(all.at(rng->bounded(all.size())));
    for (int i = pwd.size() - 1; i > 0; --i) {
        int j = rng->bounded(i + 1);
        QChar t = pwd[i]; pwd[i] = pwd[j]; pwd[j] = t;
    }
    passwordEdit_->setText(pwd);

    if (!passwordVisible_) {
        passwordEdit_->setEchoMode(QLineEdit::Normal);
        showPwdBtn_->setChecked(true);
        Ui::setBtnIcon(showPwdBtn_, QStringLiteral("eye-off"), QColor(0x41, 0x50, 0x6a), 15,
                       QStringLiteral("隐藏密码"));
        passwordVisible_ = true;
    }
}

void EntryEditDialog::onAccept() {
    if (titleEdit_->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("提示"), QStringLiteral("标题不能为空"));
        return;
    }
    accept();
}

void EntryEditDialog::onShowHistory() {
    if (originalHistory_.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("密码历史"), QStringLiteral("暂无历史记录。"));
        return;
    }
    QString body = QStringLiteral("最近 %1 个旧密码：\n\n").arg(originalHistory_.size());
    for (int i = 0; i < originalHistory_.size(); ++i) {
        const auto& h = originalHistory_[i];
        QString dt = QDateTime::fromMSecsSinceEpoch(h.first).toString(QStringLiteral("yyyy-MM-dd HH:mm"));
        body += QStringLiteral("%1. %2   [%3]\n").arg(i + 1).arg(h.second).arg(dt);
    }
    QMessageBox::information(this, QStringLiteral("密码历史"), body);
}

void EntryEditDialog::done(int r) {
    QSettings st(AppSettings::org(), AppSettings::app());
    st.setValue("entryDlgGeo", saveGeometry());
    QDialog::done(r);
}
