#include "SettingsDialog.h"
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
#include <QTabWidget>
#include <QGroupBox>
#include <QTimer>
#include <QMessageBox>
#include <QCheckBox>
#include "CryptoVault.h"

SettingsDialog::SettingsDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("设置"));
    setMinimumSize(680, 520);
    resize(680, 520);

    QVBoxLayout* mainLayout = new QVBoxLayout(this);

    QTabWidget* tabs = new QTabWidget(this);
    tabs->addTab(createReminderTab(), QStringLiteral("定时提醒"));
    tabs->addTab(createMusicTab(), QStringLiteral("音乐播放"));
    tabs->addTab(createVideoTab(), QStringLiteral("视频播放"));
    tabs->addTab(createVaultTab(), QStringLiteral("密码库"));
    mainLayout->addWidget(tabs);

    QPushButton* okBtn = new QPushButton(QStringLiteral("确定"), this);
    QPushButton* cancelBtn = new QPushButton(QStringLiteral("取消"), this);
    connect(okBtn, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    QHBoxLayout* btnLayout = new QHBoxLayout;
    btnLayout->addStretch();
    btnLayout->addWidget(okBtn);
    btnLayout->addWidget(cancelBtn);
    mainLayout->addLayout(btnLayout);

    // 每秒刷新"距离下次休息"的剩余时间
    refreshTimer = new QTimer(this);
    refreshTimer->setInterval(1000);
    connect(refreshTimer, &QTimer::timeout, this, &SettingsDialog::refreshRemainingTime);
    refreshTimer->start();

    loadSettings();

    // 布局建好之后再恢复上次拖动的窗口大小
    {
        QSettings st("MyCompany", "RestReminderApp");
        QByteArray geo = st.value("settingsWinGeo").toByteArray();
        if (!geo.isEmpty()) {
            restoreGeometry(geo);
            if (width() < 680 || height() < 520) {
                resize(qMax(width(), 680), qMax(height(), 520));
            }
        }
    }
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
    if (pauseBtn)
        pauseBtn->setText(paused ? QStringLiteral("开始") : QStringLiteral("暂停"));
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
    QWidget* page = new QWidget(this);
    QVBoxLayout* layout = new QVBoxLayout(page);

    QGroupBox* box = new QGroupBox(QStringLiteral("定时提醒"), page);
    QVBoxLayout* boxLayout = new QVBoxLayout(box);

    QLabel* intervalLabel = new QLabel(QStringLiteral("提醒间隔（分钟）："), box);
    intervalSpinBox = new QSpinBox(box);
    intervalSpinBox->setRange(1, 480);
    intervalSpinBox->setSuffix(QStringLiteral(" 分钟"));
    boxLayout->addWidget(intervalLabel);
    boxLayout->addWidget(intervalSpinBox);

    QLabel* restLabel = new QLabel(QStringLiteral("休息时长（分钟）："), box);
    restSpinBox = new QSpinBox(box);
    restSpinBox->setRange(1, 60);
    restSpinBox->setSuffix(QStringLiteral(" 分钟"));
    boxLayout->addWidget(restLabel);
    boxLayout->addWidget(restSpinBox);

    QLabel* idleLabel = new QLabel(QStringLiteral("无人操作超过（分钟，0=关闭）："), box);
    idlePauseSpinBox = new QSpinBox(box);
    idlePauseSpinBox->setRange(0, 120);
    idlePauseSpinBox->setSuffix(QStringLiteral(" 分钟"));
    idlePauseSpinBox->setToolTip(QStringLiteral(
        "电脑超过该时长没有键鼠操作时，自动暂停休息倒计时；"
        "重新操作电脑后自动继续。设为 0 表示关闭此功能。"));
    boxLayout->addWidget(idleLabel);
    boxLayout->addWidget(idlePauseSpinBox);

    QHBoxLayout* remainingLayout = new QHBoxLayout;
    QLabel* remainingCaption = new QLabel(QStringLiteral("距离下次休息："), box);
    remainingTimeLabel = new QLabel(QStringLiteral("—"), box);
    remainingTimeLabel->setStyleSheet(QStringLiteral("font-weight: bold; color: #1a73e8;"));
    remainingLayout->addWidget(remainingCaption);
    remainingLayout->addWidget(remainingTimeLabel);
    remainingLayout->addStretch();
    boxLayout->addLayout(remainingLayout);

    pauseBtn = new QPushButton(QStringLiteral("暂停"), box);
    connect(pauseBtn, &QPushButton::clicked, this, [this]() {
        emit pauseToggleRequested();  // 主窗口同步切换暂停状态
        paused = !paused;
        updatePauseButtonText();
        refreshRemainingTime();       // 立即更新"（已暂停）"标记
    });

    resetBtn = new QPushButton(QStringLiteral("重置计时"), box);
    connect(resetBtn, &QPushButton::clicked, this, [this]() {
        emit resetRequested();   // 主窗口同步清除暂停并重新开始计时
        paused = false;
        updatePauseButtonText();
        refreshRemainingTime();  // 立即刷新显示
    });

    QHBoxLayout* ctrlLayout = new QHBoxLayout;
    ctrlLayout->addWidget(pauseBtn);
    ctrlLayout->addWidget(resetBtn);
    ctrlLayout->addStretch();
    boxLayout->addLayout(ctrlLayout);

    layout->addWidget(box);

    // 开机自启：关掉后主程序会删除注册表里的启动项
    QGroupBox* startBox = new QGroupBox(QStringLiteral("启动"), page);
    QVBoxLayout* startLayout = new QVBoxLayout(startBox);
    autoStartCheck = new QCheckBox(QStringLiteral("开机自动启动（登录后直接驻留托盘）"), startBox);
    startLayout->addWidget(autoStartCheck);
    layout->addWidget(startBox);

    // 休息图片：指定一个目录，休息时随机取其中一张做背景
    QGroupBox* imageBox = new QGroupBox(QStringLiteral("休息图片"), page);
    QVBoxLayout* imageLayout = new QVBoxLayout(imageBox);

    QLabel* imageHint = new QLabel(QStringLiteral(
        "休息时从这个目录里随机挑一张图做背景（png / jpg / jpeg / bmp / gif）。"
        "目录留空则使用软件内置图片。"), imageBox);
    imageHint->setWordWrap(true);
    imageLayout->addWidget(imageHint);

    QHBoxLayout* imageRow = new QHBoxLayout;
    restImageDirEdit = new QLineEdit(imageBox);
    restImageDirEdit->setReadOnly(true);
    restImageDirEdit->setPlaceholderText(QStringLiteral("未设置，使用内置图片"));
    QPushButton* imageBrowseBtn = new QPushButton(QStringLiteral("选择目录…"), imageBox);
    QPushButton* imageClearBtn = new QPushButton(QStringLiteral("恢复默认"), imageBox);
    imageRow->addWidget(restImageDirEdit, 1);
    imageRow->addWidget(imageBrowseBtn);
    imageRow->addWidget(imageClearBtn);
    imageLayout->addLayout(imageRow);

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

    layout->addWidget(imageBox);

    layout->addStretch();
    return page;
}

QWidget* SettingsDialog::createMusicTab() {
    QWidget* page = new QWidget(this);
    QVBoxLayout* layout = new QVBoxLayout(page);

    QGroupBox* box = new QGroupBox(QStringLiteral("音乐播放"), page);
    QVBoxLayout* boxLayout = new QVBoxLayout(box);

    QLabel* pathLabel = new QLabel(QStringLiteral("音乐文件夹："), box);
    musicPathEdit = new QLineEdit(box);
    QPushButton* browseBtn = new QPushButton(QStringLiteral("浏览..."), box);
    connect(browseBtn, &QPushButton::clicked, this, [=]() {
        QString path = QFileDialog::getExistingDirectory(this,
            QStringLiteral("选择音乐文件夹"),
            musicPathEdit->text(),
            QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
        if (!path.isEmpty())
            musicPathEdit->setText(path);
        });

    QHBoxLayout* pathLayout = new QHBoxLayout;
    pathLayout->addWidget(musicPathEdit);
    pathLayout->addWidget(browseBtn);

    QLabel* volLabel = new QLabel(QStringLiteral("音量（0-100）："), box);
    musicVolumeSlider = new QSlider(Qt::Horizontal, box);
    musicVolumeSlider->setRange(0, 100);
    musicVolumeLabel = new QLabel(QStringLiteral("80"), box);
    connect(musicVolumeSlider, &QSlider::valueChanged, this, [=](int v) {
        musicVolumeLabel->setText(QString::number(v));
        });

    QHBoxLayout* volLayout = new QHBoxLayout;
    volLayout->addWidget(musicVolumeSlider);
    volLayout->addWidget(musicVolumeLabel);

    boxLayout->addWidget(pathLabel);
    boxLayout->addLayout(pathLayout);
    boxLayout->addWidget(volLabel);
    boxLayout->addLayout(volLayout);

    layout->addWidget(box);
    layout->addStretch();
    return page;
}

QWidget* SettingsDialog::createVideoTab() {
    QWidget* page = new QWidget(this);
    QVBoxLayout* layout = new QVBoxLayout(page);

    QGroupBox* box = new QGroupBox(QStringLiteral("视频播放"), page);
    QVBoxLayout* boxLayout = new QVBoxLayout(box);

    QLabel* volLabel = new QLabel(QStringLiteral("音量（0-100）："), box);
    videoVolumeSlider = new QSlider(Qt::Horizontal, box);
    videoVolumeSlider->setRange(0, 100);
    videoVolumeLabel = new QLabel(QStringLiteral("80"), box);
    connect(videoVolumeSlider, &QSlider::valueChanged, this, [=](int v) {
        videoVolumeLabel->setText(QString::number(v));
        });

    QHBoxLayout* volLayout = new QHBoxLayout;
    volLayout->addWidget(videoVolumeSlider);
    volLayout->addWidget(videoVolumeLabel);

    boxLayout->addWidget(volLabel);
    boxLayout->addLayout(volLayout);

    layout->addWidget(box);
    layout->addStretch();
    return page;
}

void SettingsDialog::saveSettings() {
    QSettings settings("MyCompany", "RestReminderApp");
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
}

void SettingsDialog::loadSettings() {
    QSettings settings("MyCompany", "RestReminderApp");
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
}

QWidget* SettingsDialog::createVaultTab() {
    QWidget* page = new QWidget(this);
    QVBoxLayout* layout = new QVBoxLayout(page);

    QGroupBox* box = new QGroupBox(QStringLiteral("密码库文件位置"), page);
    QVBoxLayout* boxLay = new QVBoxLayout(box);

    QLabel* hint = new QLabel(QStringLiteral(
        "<b>密码库文件保存在哪里？</b><br>"
        "<span style='color:#888'>默认在 C 盘用户目录下，重装系统会丢。"
        "建议改到 D 盘或同步盘（OneDrive/坚果云）文件夹里，既防重装又自动备份。</span>"), box);
    hint->setWordWrap(true);
    boxLay->addWidget(hint);

    boxLay->addSpacing(10);

    QHBoxLayout* pathLay = new QHBoxLayout;
    vaultPathEdit = new QLineEdit(box);
    vaultPathEdit->setReadOnly(true);
    vaultPathEdit->setText(CryptoVault::instance().vaultFilePath());
    QPushButton* browseBtn = new QPushButton(QStringLiteral("浏览..."), box);
    pathLay->addWidget(vaultPathEdit, 1);
    pathLay->addWidget(browseBtn);
    boxLay->addLayout(pathLay);

    QLabel* tip = new QLabel(QStringLiteral(
        "<span style='color:#888'>注意：切换位置时会自动把现有密码库复制到新位置。"
        "旧文件仍保留在原位置作为备份，确认新位置正常后可手动删除。</span>"), box);
    tip->setWordWrap(true);
    boxLay->addWidget(tip);

    layout->addWidget(box);
    layout->addStretch();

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

        auto ret = QMessageBox::question(this, QStringLiteral("切换密码库位置"),
            QStringLiteral("要把密码库文件位置改到：\n%1\n\n"
                           "现有数据会自动复制过去，旧位置的文件保留作为备份。")
                .arg(newPath),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (ret != QMessageBox::Yes) return;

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

    return page;
}

void SettingsDialog::done(int r) {
    QSettings st("MyCompany", "RestReminderApp");
    st.setValue("settingsWinGeo", saveGeometry());
    QDialog::done(r);
}
