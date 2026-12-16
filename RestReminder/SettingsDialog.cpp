#include "SettingsDialog.h"
#include "UiKit.h"
#include "version.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QSpinBox>
#include <QSlider>
#include <QPushButton>
#include <QSettings>
#include <QLabel>
#include <QFileDialog>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QScrollArea>
#include <QStackedWidget>
#include <QFrame>
#include <QTimer>
#include <QMessageBox>
#include <QCheckBox>
#include <QKeySequenceEdit>
#include <QApplication>
#include <QGuiApplication>
#include <QScreen>
#include "CryptoVault.h"
#include "HotkeyUtil.h"

// 表单行左边标签列的宽度，各行对齐
static const int kLabelW = 132;

// 往表单行里加控件。说明文字（或弹簧）永远排在最后，控件插在它前面
static void put(QHBoxLayout* row, QWidget* w, int stretch = 0) {
    row->insertWidget(row->count() - 1, w, stretch);
}

// 表单行：左边标签，中间控件，右边一句灰色说明
static QHBoxLayout* formRow(QVBoxLayout* body, const QString& label, const QString& help) {
    QHBoxLayout* row = new QHBoxLayout;
    row->setSpacing(10);
    QLabel* l = new QLabel(label);
    l->setObjectName(QStringLiteral("formLabel"));
    l->setFixedWidth(kLabelW);
    row->addWidget(l);
    if (help.isEmpty()) {
        row->addStretch(1);
    } else {
        QLabel* h = new QLabel(help);
        h->setObjectName(QStringLiteral("hint"));
        h->setWordWrap(true);
        row->addWidget(h, 1);
    }
    body->addLayout(row);
    return row;
}

// 卡片左上角的小标题
static QLabel* cardTitle(QVBoxLayout* body, const QString& text) {
    QLabel* t = new QLabel(text);
    t->setObjectName(QStringLiteral("cardTitle"));
    body->addWidget(t);
    return t;
}

// 卡片里自动换行的说明文字
static QLabel* wrapLabel(QWidget* parent, const QString& text, const char* name) {
    QLabel* l = new QLabel(text, parent);
    l->setObjectName(QString::fromLatin1(name));
    l->setWordWrap(true);
    return l;
}

SettingsDialog::SettingsDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("设置"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setMinimumSize(780, 560);
    resize(940, 760);
    Ui::applyLight(this);

    QHBoxLayout* root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    root->addWidget(buildSidebar());

    QWidget* content = new QWidget(this);
    content->setObjectName(QStringLiteral("content"));
    QVBoxLayout* cv = new QVBoxLayout(content);
    cv->setContentsMargins(26, 24, 26, 16);
    cv->setSpacing(16);

    pages = new QStackedWidget(content);
    pages->addWidget(createReminderTab());
    pages->addWidget(createMusicTab());
    pages->addWidget(createVideoTab());
    pages->addWidget(createVaultTab());
    pages->addWidget(createTrayTab());
    pages->addWidget(createUpdateTab());
    cv->addWidget(pages, 1);

    QHBoxLayout* btnLayout = new QHBoxLayout;
    btnLayout->setSpacing(8);
    btnLayout->addStretch(1);
    QPushButton* cancelBtn = Ui::makeBtn(QStringLiteral("取消"), content);
    QPushButton* okBtn = Ui::makeBtn(QStringLiteral("确定"), content, "primary");
    okBtn->setDefault(true);
    btnLayout->addWidget(cancelBtn);
    btnLayout->addWidget(okBtn);
    cv->addLayout(btnLayout);

    root->addWidget(content, 1);

    connect(okBtn, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    // 每秒刷新"距离下次休息"的剩余时间
    refreshTimer = new QTimer(this);
    refreshTimer->setInterval(1000);
    connect(refreshTimer, &QTimer::timeout, this, &SettingsDialog::refreshRemainingTime);
    refreshTimer->start();

    loadSettings();

    // 布局建好之后再恢复上次拖动的窗口大小
    QSettings st(AppSettings::org(), AppSettings::app());
    QByteArray geo = st.value("settingsWinGeo").toByteArray();
    if (!geo.isEmpty()) {
        restoreGeometry(geo);
        // 新版式比旧版高一些：上次存的窗口太小就放大到能放下第一页；屏幕不够高则保持原样，页面可以滚动
        QScreen* screen = QGuiApplication::primaryScreen();
        const int wantH = screen ? qMin(720, screen->availableGeometry().height() - 80) : 720;
        if (width() < 820 || height() < wantH) {
            resize(qMax(width(), 820), qMax(height(), wantH));
        }
        // 防御：显示器布局变了，上次的坐标可能已经在屏幕之外
        bool onScreen = false;
        QRect fr = frameGeometry();
        for (QScreen* s : QGuiApplication::screens()) {
            if (s->availableGeometry().intersects(fr)) { onScreen = true; break; }
        }
        if (!onScreen) {
            QScreen* s = QGuiApplication::primaryScreen();
            if (s) move(s->availableGeometry().center() - rect().center());
        }
    }
    Ui::keepOnScreen(this);
}

void SettingsDialog::switchPage(int index) {
    if (index < 0 || index >= navButtons.size()) return;
    for (int i = 0; i < navButtons.size(); ++i)
        navButtons.at(i)->setChecked(i == index);
    pages->setCurrentIndex(index);
}

QWidget* SettingsDialog::buildSidebar() {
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
        // 先取大图再缩到位：图标里只有一张 226px 的图，直接要 38px 的话高缩放屏上会糊
        const QPixmap pm = Ui::fitPixmap(QApplication::windowIcon().pixmap(128, 128), QSize(38, 38));
        if (!pm.isNull())
            logo->setPixmap(pm);
    head->addWidget(logo);

    QVBoxLayout* tcol = new QVBoxLayout;
    tcol->setSpacing(1);
    QLabel* t1 = new QLabel(QStringLiteral("设置"), side);
    t1->setObjectName(QStringLiteral("sideTitle"));
    QLabel* t2 = new QLabel(QStringLiteral("RestReminder 偏好"), side);
    t2->setObjectName(QStringLiteral("sideSub"));
    tcol->addWidget(t1);
    tcol->addWidget(t2);
    head->addLayout(tcol, 1);
    v->addLayout(head);

    v->addSpacing(26);

    // 导航：定时提醒 / 音乐播放 / 视频播放 / 密码库 / 托盘菜单 / 软件更新
    const QStringList names = QStringList()
        << QStringLiteral("定时提醒") << QStringLiteral("音乐播放") << QStringLiteral("视频播放")
        << QStringLiteral("密码库") << QStringLiteral("托盘菜单") << QStringLiteral("软件更新");
    for (int i = 0; i < names.size(); ++i) {
        if (i > 0) v->addSpacing(4);
        Ui::NavButton* b = new Ui::NavButton(names.at(i), side);
        b->setFixedHeight(42);
        connect(b, &QPushButton::clicked, this, [this, i]() { switchPage(i); });
        v->addWidget(b);
        navButtons.append(b);
    }
    navButtons.at(0)->setChecked(true);

    v->addStretch(1);

    QLabel* ver = new QLabel(QStringLiteral("v" APP_VERSION_STR), side);
    ver->setObjectName(QStringLiteral("sideVer"));
    ver->setAlignment(Qt::AlignCenter);
    v->addWidget(ver);

    return side;
}

QWidget* SettingsDialog::makePage(const QString& title, const QString& sub, QVBoxLayout** body) {
    QWidget* inner = new QWidget;
    QVBoxLayout* v = new QVBoxLayout(inner);
    v->setContentsMargins(0, 0, 4, 0);
    v->setSpacing(12);
    v->addWidget(Ui::newPageHeader(inner, title, sub));
    *body = v;

    // 窗口拉小时页面内容可以滚动，不把卡片挤坏
    QScrollArea* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(inner);
    return scroll;
}

void SettingsDialog::setRemainingTimeProvider(std::function<qint64()> provider) {
    remainingProvider = std::move(provider);
    refreshRemainingTime();
}

void SettingsDialog::setPaused(bool paused) {
    this->paused = paused;
    updatePauseButtonText();
}

void SettingsDialog::setAutoPausedProvider(std::function<bool()> provider) {
    autoPausedProvider = std::move(provider);
    refreshRemainingTime();
}

void SettingsDialog::setPausedProvider(std::function<bool()> provider) {
    pausedProvider = std::move(provider);
    refreshRemainingTime();
}

void SettingsDialog::updatePauseButtonText() {
    if (!pauseBtn)
        return;
    // 图标按钮：按当前状态换成「暂停 / 开始」图标，说明放 tooltip
    Ui::setBtnIcon(pauseBtn,
                   paused ? QStringLiteral("play") : QStringLiteral("pause"),
                   QColor(0x41, 0x50, 0x6a), 16,
                   paused ? QStringLiteral("开始计时") : QStringLiteral("暂停计时"));
}

void SettingsDialog::refreshRemainingTime() {
    if (!remainingTimeLabel)
        return;

    // 与主窗口同步暂停状态，保证对话框打开期间的空闲自动暂停/恢复也能实时显示
    if (pausedProvider) {
        const bool p = pausedProvider();
        if (p != paused) {
            paused = p;
            updatePauseButtonText();
        }
    }

    if (!remainingProvider) {
        remainingTimeLabel->setText(QStringLiteral("—"));
        return;
    }

    qint64 ms = remainingProvider();
    if (ms < 0) {
        remainingTimeLabel->setText(QStringLiteral("未运行"));
        return;
    }
    if (ms == 0) {
        remainingTimeLabel->setText(QStringLiteral("已到休息时间"));
        return;
    }

    int totalSec = static_cast<int>(ms / 1000);
    int h = totalSec / 3600;
    int m = (totalSec % 3600) / 60;
    int s = totalSec % 60;

    QString text;
    if (h > 0)
        text = QStringLiteral("%1 小时 %2 分 %3 秒").arg(h).arg(m).arg(s);
    else if (m > 0)
        text = QStringLiteral("%1 分 %2 秒").arg(m).arg(s);
    else
        text = QStringLiteral("%1 秒").arg(s);

    if (paused) {
        if (autoPausedProvider && autoPausedProvider())
            text += QStringLiteral("（无人操作，已自动暂停）");
        else
            text += QStringLiteral("（已暂停）");
    }

    remainingTimeLabel->setText(text);
}

QWidget* SettingsDialog::createReminderTab() {
    QVBoxLayout* body = nullptr;
    QWidget* page = makePage(QStringLiteral("定时提醒"),
                             QStringLiteral("工作一段时间后全屏提醒你休息，节奏、启动方式和休息时的画面都在这里调。"),
                             &body);
    QWidget* inner = body->parentWidget();

    // —— 节奏
    QVBoxLayout* cb = nullptr;
    body->addWidget(Ui::newCard(inner, &cb, "card", 14, 8));
    cardTitle(cb, QStringLiteral("提醒节奏"));

    QHBoxLayout* row = formRow(cb, QStringLiteral("提醒间隔"),
                               QStringLiteral("连续工作多久后弹出休息提醒"));
    intervalSpinBox = new QSpinBox(inner);
    intervalSpinBox->setRange(1, 480);
    intervalSpinBox->setSuffix(QStringLiteral(" 分钟"));
    intervalSpinBox->setFixedWidth(120);
    put(row, intervalSpinBox);

    row = formRow(cb, QStringLiteral("休息时长"),
                  QStringLiteral("全屏休息提示持续多久"));
    restSpinBox = new QSpinBox(inner);
    restSpinBox->setRange(1, 60);
    restSpinBox->setSuffix(QStringLiteral(" 分钟"));
    restSpinBox->setFixedWidth(120);
    put(row, restSpinBox);

    row = formRow(cb, QStringLiteral("无人操作超过"),
                  QStringLiteral("没碰电脑就自动暂停，回来后继续"));
    idlePauseSpinBox = new QSpinBox(inner);
    idlePauseSpinBox->setRange(0, 120);
    idlePauseSpinBox->setSuffix(QStringLiteral(" 分钟"));
    idlePauseSpinBox->setFixedWidth(120);
    idlePauseSpinBox->setToolTip(QStringLiteral(
        "电脑超过该时长没有键鼠操作时，自动暂停休息倒计时；"
        "重新操作电脑后自动继续。设为 0 表示关闭此功能。"));
    put(row, idlePauseSpinBox);

    // —— 当前计时
    cb = nullptr;
    body->addWidget(Ui::newCard(inner, &cb, "card", 14, 8));
    cardTitle(cb, QStringLiteral("当前计时"));

    row = formRow(cb, QStringLiteral("距离下次休息"), QString());
    remainingTimeLabel = new QLabel(QStringLiteral("—"), inner);
    remainingTimeLabel->setObjectName(QStringLiteral("accentText"));
    put(row, remainingTimeLabel, 1);

    pauseBtn = Ui::makeIconBtn(QStringLiteral("pause"), QStringLiteral("暂停计时"), inner);
    connect(pauseBtn, &QPushButton::clicked, this, [this]() {
        emit pauseToggleRequested();  // 主窗口同步切换暂停状态
        paused = !paused;
        updatePauseButtonText();
        refreshRemainingTime();       // 立即更新"（已暂停）"标记
    });

    resetBtn = Ui::makeIconBtn(QStringLiteral("undo"), QStringLiteral("重置计时：从此刻重新开始"), inner);
    connect(resetBtn, &QPushButton::clicked, this, [this]() {
        emit resetRequested();   // 主窗口同步清除暂停并重新开始计时
        paused = false;
        updatePauseButtonText();
        refreshRemainingTime();  // 立即刷新显示
    });
    // 倒计时和两个按钮同一行：文字在左，按钮靠右
    put(row, pauseBtn);
    put(row, resetBtn);

    // —— 启动与快捷键
    cb = nullptr;
    body->addWidget(Ui::newCard(inner, &cb, "card", 14, 8));
    cardTitle(cb, QStringLiteral("启动与快捷键"));

    // 开机自启：关掉后主程序会删除注册表里的启动项
    autoStartCheck = new QCheckBox(QStringLiteral("开机自动启动（登录后直接驻留托盘）"), inner);
    cb->addWidget(autoStartCheck);

    // 全屏提醒的强制退出快捷键（提醒窗全屏显示时按这个组合关闭）
    row = formRow(cb, QStringLiteral("退出休息提醒"),
                  QStringLiteral("全屏休息时按它可提前结束"));
    exitHotkeyEdit = new QKeySequenceEdit(inner);
    exitHotkeyEdit->setFixedWidth(200);
    exitHotkeyEdit->setToolTip(QStringLiteral(
        "必须包含 Ctrl / Alt / Shift / Win 至少一个修饰键；"
        "主键支持字母、数字、F1–F24 及常用功能键。"));
    connect(exitHotkeyEdit, &QKeySequenceEdit::editingFinished, this, [this]() {
        const QKeySequence seq = exitHotkeyEdit->keySequence();
        if (seq.isEmpty())
            return;  // 还没有录制
        const QKeySequence first(seq[0]);  // 只取第一段组合
        const QString text = first.toString(QKeySequence::PortableText);
        const auto restoreSaved = [this]() {
            QSettings st(AppSettings::org(), AppSettings::app());
            exitHotkeyEdit->setKeySequence(QKeySequence::fromString(
                st.value("reminderExitHotkey", HotkeyUtil::defaultText()).toString(),
                QKeySequence::PortableText));
        };
        if (!HotkeyUtil::isValid(text)) {
            QMessageBox::warning(this, QStringLiteral("快捷键无效"),
                                 QStringLiteral("快捷键必须包含 Ctrl / Alt / Shift / Win 至少一个修饰键，"
                                                "主键需为字母、数字、F1–F24 或常用功能键。\n"
                                                "已恢复为上次保存的设置。"));
            restoreSaved();
            return;
        }
        // 试注册一次，提前发现被系统或其他程序占用的组合（例如 Ctrl+Alt+Del）
        UINT mods = 0;
        UINT vk = 0;
        if (HotkeyUtil::parse(text, &mods, &vk)) {
            QWidget probe;
            HWND probeHwnd = reinterpret_cast<HWND>(probe.winId());
            const UINT PROBE_ID = 0x7F01;
            if (RegisterHotKey(probeHwnd, PROBE_ID, mods, vk) == 0) {
                QMessageBox::warning(this, QStringLiteral("快捷键被占用"),
                                     QStringLiteral("该快捷键已被系统或其他程序占用，请换一个组合。\n"
                                                    "已恢复为上次保存的设置。"));
                restoreSaved();
                return;
            }
            UnregisterHotKey(probeHwnd, PROBE_ID);
        }
        exitHotkeyEdit->setKeySequence(first);  // 规范化为单段
    });
    put(row, exitHotkeyEdit);

    // —— 休息图片：指定一个目录，休息时随机取其中一张做背景
    cb = nullptr;
    body->addWidget(Ui::newCard(inner, &cb, "card", 14, 8));
    cardTitle(cb, QStringLiteral("休息图片"));
    cb->addWidget(wrapLabel(inner,
        QStringLiteral("休息时从这个目录里随机挑一张图做背景（png / jpg / jpeg / bmp / gif）。"
                       "目录留空则使用软件内置图片。"), "hint"));

    row = formRow(cb, QStringLiteral("图片目录"), QString());
    restImageDirEdit = new QLineEdit(inner);
    restImageDirEdit->setReadOnly(true);
    restImageDirEdit->setPlaceholderText(QStringLiteral("未设置，使用内置图片"));
    put(row, restImageDirEdit, 1);
    QPushButton* imageBrowseBtn = Ui::makeIconBtn(QStringLiteral("folder"), QStringLiteral("选择休息图片目录"), inner);
    QPushButton* imageClearBtn = Ui::makeIconBtn(QStringLiteral("undo"), QStringLiteral("恢复默认：改用内置图片"), inner, "ghost");
    put(row, imageBrowseBtn);
    put(row, imageClearBtn);

    connect(imageBrowseBtn, &QPushButton::clicked, this, [this]() {
        const QString initial = restImageDirEdit->text().isEmpty() ? QDir::homePath()
                                                                  : restImageDirEdit->text();
        const QString dir = QFileDialog::getExistingDirectory(
            this, QStringLiteral("选择休息图片目录"), initial, QFileDialog::ShowDirsOnly);
        if (dir.isEmpty())
            return;
        restImageDirEdit->setText(QDir::toNativeSeparators(dir));
    });
    connect(imageClearBtn, &QPushButton::clicked, this, [this]() {
        restImageDirEdit->clear();   // 保存后即回退到内置图
        restImageDirEdit->setPlaceholderText(QStringLiteral("未设置，使用内置图片"));
    });
    body->addStretch(1);

    return page;
}

QWidget* SettingsDialog::createMusicTab() {
    QVBoxLayout* body = nullptr;
    QWidget* page = makePage(QStringLiteral("音乐播放"),
                             QStringLiteral("音乐播放器从哪个文件夹找歌、音量多大。"),
                             &body);
    QWidget* inner = body->parentWidget();

    QVBoxLayout* cb = nullptr;
    body->addWidget(Ui::newCard(inner, &cb, "card", 14, 8));
    cardTitle(cb, QStringLiteral("音乐文件夹"));

    QHBoxLayout* row = formRow(cb, QStringLiteral("文件夹"), QString());
    musicPathEdit = new QLineEdit(inner);
    musicPathEdit->setPlaceholderText(QStringLiteral("留空则打开播放器后再选"));
    put(row, musicPathEdit, 1);
    QPushButton* browseBtn = Ui::makeIconBtn(QStringLiteral("folder"), QStringLiteral("选择音乐文件夹"), inner);
    put(row, browseBtn);

    connect(browseBtn, &QPushButton::clicked, this, [=]() {
        QString path = QFileDialog::getExistingDirectory(this,
            QStringLiteral("选择音乐文件夹"),
            musicPathEdit->text(),
            QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
        if (!path.isEmpty())
            musicPathEdit->setText(path);
        });

    cb = nullptr;
    body->addWidget(Ui::newCard(inner, &cb, "card", 14, 8));
    cardTitle(cb, QStringLiteral("音量"));

    row = formRow(cb, QStringLiteral("播放器音量"),
                  QStringLiteral("在播放器里调音量也会记在这里"));
    musicVolumeSlider = new QSlider(Qt::Horizontal, inner);
    musicVolumeSlider->setRange(0, 100);
    musicVolumeSlider->setFixedWidth(200);
    musicVolumeLabel = new QLabel(QStringLiteral("80"), inner);
    musicVolumeLabel->setFixedWidth(32);
    connect(musicVolumeSlider, &QSlider::valueChanged, this, [=](int v) {
        musicVolumeLabel->setText(QString::number(v));
        });
    put(row, musicVolumeSlider);
    put(row, musicVolumeLabel);
    body->addStretch(1);

    return page;
}

QWidget* SettingsDialog::createVideoTab() {
    QVBoxLayout* body = nullptr;
    QWidget* page = makePage(QStringLiteral("视频播放"),
                             QStringLiteral("视频播放器的音量。"),
                             &body);
    QWidget* inner = body->parentWidget();

    QVBoxLayout* cb = nullptr;
    body->addWidget(Ui::newCard(inner, &cb, "card", 14, 8));
    cardTitle(cb, QStringLiteral("音量"));

    QHBoxLayout* row = formRow(cb, QStringLiteral("播放器音量"),
                               QStringLiteral("在播放器里调音量也会记在这里"));
    videoVolumeSlider = new QSlider(Qt::Horizontal, inner);
    videoVolumeSlider->setRange(0, 100);
    videoVolumeSlider->setFixedWidth(200);
    videoVolumeLabel = new QLabel(QStringLiteral("80"), inner);
    videoVolumeLabel->setFixedWidth(32);
    connect(videoVolumeSlider, &QSlider::valueChanged, this, [=](int v) {
        videoVolumeLabel->setText(QString::number(v));
        });
    put(row, videoVolumeSlider);
    put(row, videoVolumeLabel);
    body->addStretch(1);

    return page;
}

void SettingsDialog::saveSettings() {
    QSettings settings(AppSettings::org(), AppSettings::app());
    settings.setValue("interval", intervalSpinBox->value());
    settings.setValue("restMinutes", restSpinBox->value());
    settings.setValue("idlePauseMinutes", idlePauseSpinBox->value());
    settings.setValue("musicPath", musicPathEdit->text());
    settings.setValue("musicVolume", musicVolumeSlider->value());
    settings.setValue("videoVolume", videoVolumeSlider->value());
    if (autoStartCheck)
        settings.setValue("autoStart", autoStartCheck->isChecked());
    if (restImageDirEdit)
        settings.setValue("restImageDir", restImageDirEdit->text());
    if (exitHotkeyEdit) {
        // 保存前再校验一次；无效或为空时写默认组合，保证提醒窗口总能注册成功
        const QKeySequence seq = exitHotkeyEdit->keySequence();
        QString text = HotkeyUtil::defaultText();
        if (!seq.isEmpty()) {
            const QString candidate =
            QKeySequence(seq[0]).toString(QKeySequence::PortableText);
            if (HotkeyUtil::isValid(candidate))
                text = candidate;
        }
        settings.setValue("reminderExitHotkey", text);
    }
    // 托盘右键菜单显示项：保存后主窗口立即重建菜单
    if (menuQuickPlayCheck)
        settings.setValue("menuShowQuickPlay", menuQuickPlayCheck->isChecked());
    if (menuMusicCheck)
        settings.setValue("menuShowMusic", menuMusicCheck->isChecked());
    if (menuVideoCheck)
        settings.setValue("menuShowVideo", menuVideoCheck->isChecked());
    if (menuVaultCheck)
        settings.setValue("menuShowVault", menuVaultCheck->isChecked());
    if (menuBackupCheck)
        settings.setValue("menuShowBackup", menuBackupCheck->isChecked());
    if (menuRemoteCheck)
        settings.setValue("menuShowRemotePower", menuRemoteCheck->isChecked());
}

void SettingsDialog::loadSettings() {
    QSettings settings(AppSettings::org(), AppSettings::app());
    intervalSpinBox->setValue(settings.value("interval", 60).toInt());
    restSpinBox->setValue(settings.value("restMinutes", 5).toInt());
    idlePauseSpinBox->setValue(settings.value("idlePauseMinutes", 10).toInt());
    musicPathEdit->setText(settings.value("musicPath", "").toString());
    musicVolumeSlider->setValue(settings.value("musicVolume", 80).toInt());
    videoVolumeSlider->setValue(settings.value("videoVolume", 80).toInt());
    if (autoStartCheck)
        autoStartCheck->setChecked(settings.value("autoStart", true).toBool());
    if (restImageDirEdit)
        restImageDirEdit->setText(settings.value("restImageDir", "").toString());
    if (exitHotkeyEdit) {
        const QString savedText = settings.value("reminderExitHotkey",
                                                 HotkeyUtil::defaultText()).toString();
        const QKeySequence seq = QKeySequence::fromString(savedText, QKeySequence::PortableText);
        exitHotkeyEdit->setKeySequence(
            seq.isEmpty() ? QKeySequence::fromString(HotkeyUtil::defaultText(),
                                                     QKeySequence::PortableText)
                          : QKeySequence(seq[0]));
    }
    // 托盘右键菜单显示项，默认全开（与旧版本行为一致）
    if (menuQuickPlayCheck)
        menuQuickPlayCheck->setChecked(settings.value("menuShowQuickPlay", true).toBool());
    if (menuMusicCheck)
        menuMusicCheck->setChecked(settings.value("menuShowMusic", true).toBool());
    if (menuVideoCheck)
        menuVideoCheck->setChecked(settings.value("menuShowVideo", true).toBool());
    if (menuVaultCheck)
        menuVaultCheck->setChecked(settings.value("menuShowVault", true).toBool());
    if (menuBackupCheck)
        menuBackupCheck->setChecked(settings.value("menuShowBackup", true).toBool());
    if (menuRemoteCheck)
        menuRemoteCheck->setChecked(settings.value("menuShowRemotePower", true).toBool());
}

QWidget* SettingsDialog::createTrayTab() {
    QVBoxLayout* body = nullptr;
    QWidget* page = makePage(QStringLiteral("托盘菜单"),
                             QStringLiteral("决定右键托盘图标时能看到哪些功能。"),
                             &body);
    QWidget* inner = body->parentWidget();

    QVBoxLayout* cb = nullptr;
    body->addWidget(Ui::newCard(inner, &cb, "card", 14, 8));
    cardTitle(cb, QStringLiteral("右键菜单显示项"));
    cb->addWidget(wrapLabel(inner,
        QStringLiteral("取消勾选的功能不会出现在托盘右键菜单里，功能本身仍然保留。"
                       "“设置”“关于”“退出”固定在分隔线下方、始终显示，保证随时能改设置、能退出程序。"),
        "hint"));

    menuQuickPlayCheck = new QCheckBox(QStringLiteral("播放音乐 / 暂停音乐（托盘快捷播放，不打开窗口）"), inner);
    menuMusicCheck = new QCheckBox(QStringLiteral("音乐播放器"), inner);
    menuVideoCheck = new QCheckBox(QStringLiteral("视频播放器"), inner);
    menuVaultCheck = new QCheckBox(QStringLiteral("密码库"), inner);
    menuBackupCheck = new QCheckBox(QStringLiteral("备份与恢复"), inner);
    menuRemoteCheck = new QCheckBox(QStringLiteral("远程开关机"), inner);

    cb->addWidget(menuQuickPlayCheck);
    cb->addWidget(menuMusicCheck);
    cb->addWidget(menuVideoCheck);
    cb->addWidget(menuVaultCheck);
    cb->addWidget(menuBackupCheck);
    cb->addWidget(menuRemoteCheck);
    body->addSpacing(2);
    body->addWidget(wrapLabel(inner,
        QStringLiteral("「检查更新」在「软件更新」页里，不占托盘菜单。"), "hint"));
    body->addStretch(1);

    return page;
}

QWidget* SettingsDialog::createUpdateTab() {
    QVBoxLayout* body = nullptr;
    QWidget* page = makePage(QStringLiteral("软件更新"),
                             QStringLiteral("看看有没有新版本。程序每次启动后也会自己检查一次。"),
                             &body);
    QWidget* inner = body->parentWidget();

    QVBoxLayout* cb = nullptr;
    body->addWidget(Ui::newCard(inner, &cb, "card", 14, 8));
    cardTitle(cb, QStringLiteral("软件更新"));

    QHBoxLayout* row = formRow(cb, QStringLiteral("当前版本"), QString());
    QLabel* ver = new QLabel(QStringLiteral("v" APP_VERSION_STR), inner);
    ver->setObjectName(QStringLiteral("accentText"));
    put(row, ver, 1);

    row = formRow(cb, QStringLiteral("手动检查"), QString());
    updateBtn = Ui::makeIconBtn(QStringLiteral("refresh"), QStringLiteral("立即检查更新"), inner);
    connect(updateBtn, &QPushButton::clicked, this, [this]() { emit checkUpdateRequested(); });
    updateStatus = new QLabel(QStringLiteral("有新版本时会提示下载并安装"), inner);
    updateStatus->setObjectName(QStringLiteral("hint"));
    updateStatus->setWordWrap(true);
    put(row, updateBtn);
    put(row, updateStatus, 1);
    body->addStretch(1);

    return page;
}

void SettingsDialog::setUpdateBusy(bool busy) {
    if (updateBtn)
        updateBtn->setEnabled(!busy);
    if (updateStatus)
        updateStatus->setText(busy ? QStringLiteral("正在检查，请稍候…")
                                   : QStringLiteral("有新版本时会提示下载并安装"));
}

QWidget* SettingsDialog::createVaultTab() {
    QVBoxLayout* body = nullptr;
    QWidget* page = makePage(QStringLiteral("密码库"),
                             QStringLiteral("密码库文件（vault.dat）存在哪里。"),
                             &body);
    QWidget* inner = body->parentWidget();

    QVBoxLayout* cb = nullptr;
    body->addWidget(Ui::newCard(inner, &cb, "card", 14, 8));
    cardTitle(cb, QStringLiteral("密码库文件位置"));
    cb->addWidget(wrapLabel(inner,
        QStringLiteral("默认在 C 盘用户目录下，重装系统会丢。"
                       "建议改到 D 盘或同步盘（OneDrive/坚果云）文件夹里，既防重装又自动备份。"),
        "introText"));

    QHBoxLayout* row = formRow(cb, QStringLiteral("文件位置"), QString());
    vaultPathEdit = new QLineEdit(inner);
    vaultPathEdit->setReadOnly(true);
    vaultPathEdit->setText(CryptoVault::instance().vaultFilePath());
    put(row, vaultPathEdit, 1);
    QPushButton* browseBtn = Ui::makeIconBtn(QStringLiteral("folder"), QStringLiteral("选择密码库文件位置"), inner);
    put(row, browseBtn);

    cb->addWidget(wrapLabel(inner,
        QStringLiteral("注意：切换位置时会自动把现有密码库复制到新位置。"
                       "旧文件仍保留在原位置作为备份，确认新位置正常后可手动删除。"),
        "hint"));

    connect(browseBtn, &QPushButton::clicked, this, [this]() {
        QString cur = CryptoVault::instance().vaultFilePath();
        QString dir = QFileInfo(cur).absolutePath();
        QString newPath = QFileDialog::getSaveFileName(this,
            QStringLiteral("选择密码库文件位置"),
            dir + QStringLiteral("/vault.dat"),
            QStringLiteral("密码库文件 (*.dat)"));
        if (newPath.isEmpty()) return;

        if (newPath == cur) {
            QMessageBox::information(this, QStringLiteral("提示"),
                QStringLiteral("这已经是当前位置了。"));
            return;
        }

        if (!Ui::confirm(this, QStringLiteral("切换密码库位置"),
                         QStringLiteral("要把密码库文件位置改到：\n%1\n\n"
                                        "现有数据会自动复制过去，旧位置的文件保留作为备份。")
                             .arg(newPath),
                         QStringLiteral("切换")))
            return;

        if (CryptoVault::instance().setCustomPath(newPath, true)) {
            vaultPathEdit->setText(newPath);
            QMessageBox::information(this, QStringLiteral("已切换"),
                QStringLiteral("密码库位置已改为：\n%1\n\n"
                               "下次打开密码库时会使用新位置。")
                    .arg(newPath));
        } else {
            QMessageBox::warning(this, QStringLiteral("切换失败"),
                QStringLiteral("无法写入新位置，请检查路径和权限。"));
        }
    });
    body->addStretch(1);

    return page;
}

void SettingsDialog::done(int r) {
    QSettings st(AppSettings::org(), AppSettings::app());
    st.setValue("settingsWinGeo", saveGeometry());
    QDialog::done(r);
}
