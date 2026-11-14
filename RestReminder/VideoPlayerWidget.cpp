#include "VideoPlayerWidget.h"
#include <QSettings>
#include <QFileInfoList>
#include <QPushButton>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QSlider>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFileDialog>
#include <QUrl>
#include <QStyle>
#include <QMenu>
#include <QAction>
#include <QMessageBox>
#include <QInputDialog>
#include <QLineEdit>
#include <QShortcut>
#include <QTimer>
#include <QAbstractItemView>
#include <QGuiApplication>
#include <QRandomGenerator>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QDir>
#include <QScreen>

static const QString kVideoStyle = QStringLiteral(R"(
QWidget#VideoPlayerWidget {
    background: #1a1d24;
    color: #e8e8e8;
    font-size: 13px;
}
QWidget#titleBar {
    background: #23272f;
    border-bottom: 1px solid #333a45;
}
QLabel#titleBarLabel {
    color: #9aa4b2;
    font-size: 13px;
    font-weight: bold;
    padding-left: 6px;
}
QPushButton#winBtn {
    background: transparent;
    border: none;
    color: #9aa4b2;
    font-size: 15px;
}
QPushButton#winBtn:hover { background: #3a4150; color: #ffffff; }
QPushButton#winBtnClose {
    background: transparent;
    border: none;
    color: #9aa4b2;
    font-size: 16px;
}
QPushButton#winBtnClose:hover { background: #e81123; color: #ffffff; }
QPushButton {
    background: #2c313c;
    border: 1px solid #3a4150;
    border-radius: 4px;
    color: #e8e8e8;
    padding: 5px 12px;
}
QPushButton:hover { background: #3a4150; border-color: #55607a; }
QPushButton:checked { background: #2d6cdf; border-color: #2d6cdf; }
QPushButton:disabled { background: #252933; color: #666; }
QPushButton#playPauseBtn { background: #2d6cdf; border: none; color: #fff; font-weight: bold; }
QPushButton#playPauseBtn:hover { background: #3d7cf5; }
QListWidget {
    background: #20242c;
    border: 1px solid #333a45;
    border-radius: 4px;
    color: #d5dae3;
    outline: none;
}
QListWidget::item { padding: 3px 6px; }
QListWidget::item:selected { background: #2d6cdf; color: #ffffff; }
QListWidget::item:hover { background: #2f3542; }
QLabel#titleLabel { color: #ffffff; font-size: 14px; font-weight: bold; }
QLabel#timeLabel { color: #9aa4b2; font-size: 12px; }
QLabel#folderTitle { color: #7d8794; font-size: 12px; font-weight: bold; }
QLineEdit#searchEdit {
    background: #20242c;
    border: 1px solid #333a45;
    border-radius: 4px;
    padding: 4px 8px;
    color: #e8e8e8;
}
QSlider::groove:horizontal { height: 4px; background: #3a4150; border-radius: 2px; }
QSlider::handle:horizontal { width: 12px; height: 12px; margin: -5px 0; border-radius: 6px; background: #2d6cdf; }
QSlider::sub-page:horizontal { background: #2d6cdf; border-radius: 2px; }
QVideoWidget { background: #000000; }
)");

VideoPlayerWidget::VideoPlayerWidget(QWidget* parent)
    : QWidget(parent),
    player(new MpvWidget(this)) {

    setObjectName(QStringLiteral("VideoPlayerWidget"));
    setWindowTitle(QStringLiteral("视频播放器"));
    setWindowFlags(Qt::FramelessWindowHint | Qt::Window);
    setStyleSheet(kVideoStyle);

    setupUi();

    // 全屏时控制条自动隐藏：鼠标滑到屏幕底部显示，移开后延迟隐藏
    // 注意：必须早于 loadVolumeFromSettings()，否则 setValue 触发 updateVolume 时空指针
    setMouseTracking(true);
    player->setMouseTracking(true);
    controlsHideTimer = new QTimer(this);
    controlsHideTimer->setSingleShot(true);
    controlsHideTimer->setInterval(3000);
    connect(controlsHideTimer, &QTimer::timeout, this, &VideoPlayerWidget::hideFullscreenControls);

    // 音量写入节流：长按上下键快速调音量时不频繁写注册表
    volumeSaveTimer = new QTimer(this);
    volumeSaveTimer->setSingleShot(true);
    volumeSaveTimer->setInterval(300);
    connect(volumeSaveTimer, &QTimer::timeout, this, [this]() {
        QSettings settings("MyCompany", "RestReminderApp");
        settings.setValue("videoVolume", lastVolume);
    });

    // 单击画面暂停/播放：延迟 250ms 判断，若随后是双击（全屏）则取消单击动作
    singleClickTimer = new QTimer(this);
    singleClickTimer->setSingleShot(true);
    singleClickTimer->setInterval(250);
    connect(singleClickTimer, &QTimer::timeout, this, [this]() {
        clickPending = false;
        playPause();
    });

    connect(openFolderBtn, &QPushButton::clicked, this, &VideoPlayerWidget::openFolder);
    connect(playBtn, &QPushButton::clicked, this, &VideoPlayerWidget::playPause);
    connect(stopBtn, &QPushButton::clicked, this, &VideoPlayerWidget::stopPlay);
    connect(prevBtn, &QPushButton::clicked, this, &VideoPlayerWidget::prevVideo);
    connect(nextBtn, &QPushButton::clicked, this, &VideoPlayerWidget::nextVideo);
    connect(fullscreenBtn, &QPushButton::clicked, this, &VideoPlayerWidget::toggleFullscreen);
    connect(muteBtn, &QPushButton::clicked, this, &VideoPlayerWidget::toggleMute);
    connect(minBtn, &QPushButton::clicked, this, &QWidget::showMinimized);
    connect(closeBtn, &QPushButton::clicked, this, [this]() { close(); });
    connect(panelBtn, &QPushButton::clicked, this, &VideoPlayerWidget::toggleLeftPanel);
    connect(modeBtn, &QPushButton::clicked, this, &VideoPlayerWidget::cyclePlayMode);
    connect(speedBtn, &QPushButton::clicked, this, &VideoPlayerWidget::cycleSpeed);

    connect(positionSlider, &QSlider::sliderMoved, this, [this](int pos) { player->seek(pos); });
    connect(volumeSlider, &QSlider::valueChanged, this, &VideoPlayerWidget::updateVolume);
    connect(player, &MpvWidget::positionChanged, this, &VideoPlayerWidget::updatePosition);
    connect(player, &MpvWidget::durationChanged, this, &VideoPlayerWidget::updateDuration);
    connect(player, &MpvWidget::mediaChanged, this, &VideoPlayerWidget::updateTitle);
    connect(player, &MpvWidget::errorOccurred, this, [this](const QString& msg) {
        playPauseBtnIdle();
        QMessageBox::information(this, QStringLiteral("无法播放"),
            QStringLiteral("视频无法播放：%1").arg(msg));
    });

    connect(folderView, &QListWidget::currentRowChanged, this, &VideoPlayerWidget::onFolderViewChanged);
    connect(folderView, &QListWidget::itemDoubleClicked, this, &VideoPlayerWidget::onFolderDoubleClicked);

    connect(player, &MpvWidget::endOfMedia, this, [this]() {
        if (currentPaths.isEmpty()) return;
        switch (playMode) {
        case PlayMode::Order:
            if (currentIndex + 1 < currentPaths.size()) playAt(currentIndex + 1);
            break;
        case PlayMode::Loop:
            playAt((currentIndex + 1) % currentPaths.size());
            break;
        case PlayMode::Shuffle:
            playRandom();
            break;
        }
    });
    connect(player, &MpvWidget::doubleClicked, this, &VideoPlayerWidget::toggleFullscreen);
    // 渲染上下文就绪后再恢复上次视频，避免 mpv 因无渲染上下文禁用视频输出（黑屏有声音）
    connect(player, &MpvWidget::glReady, this, &VideoPlayerWidget::onGlReady);

    QShortcut* space = new QShortcut(QKeySequence(Qt::Key_Space), this);
    space->setContext(Qt::WindowShortcut);
    connect(space, &QShortcut::activated, this, &VideoPlayerWidget::playPause);

    loadVolumeFromSettings();
    loadPlayModeFromSettings();
    loadSpeedFromSettings();
    restoreGeometry();
    if (width() < 900 || height() < 580) {
        resize(qMax(width(), 1080), qMax(height(), 720));
    }
    updateTitle();

    // 让方向键、滚轮、标题栏拖拽在各子控件上也生效（子控件不会吃掉这些事件）
    QList<QWidget*> watchers;
    watchers << titleBar << titleBarLabel << player << positionSlider << volumeSlider
             << prevBtn << playBtn << nextBtn << stopBtn << fullscreenBtn << muteBtn
             << openFolderBtn << folderView;
    for (QWidget* w : watchers) {
        w->installEventFilter(this);
    }

    // 左侧播放列表默认隐藏（可用标题栏 ☰ 按钮重新打开）
    leftBox->hide();
    panelBtn->setChecked(false);

    // 注意：不在此处恢复上次视频，等 onGlReady()（GL 渲染上下文就绪）再恢复
}

VideoPlayerWidget::~VideoPlayerWidget() {
    saveGeometry();
    // 记住上次播放的视频和进度，下次打开自动恢复
    QSettings settings("MyCompany", "RestReminderApp");
    QString file = player->currentFile();
    if (!file.isEmpty()) {
        settings.setValue("videoLastFile", file);
        settings.setValue("videoLastPos", player->position());
    }
}

void VideoPlayerWidget::playPauseBtnIdle() {
    playBtn->setText(QStringLiteral("播放"));
}

void VideoPlayerWidget::setupUi() {
    titleBar = new QWidget(this);
    titleBar->setObjectName(QStringLiteral("titleBar"));
    titleBar->setFixedHeight(34);
    titleBarLabel = new QLabel(QStringLiteral("视频播放器"), titleBar);
    titleBarLabel->setObjectName(QStringLiteral("titleBarLabel"));
    panelBtn = new QPushButton(QString(QChar(0x2630)), titleBar);  // ☰
    panelBtn->setObjectName(QStringLiteral("winBtn"));
    panelBtn->setFixedSize(34, 30);
    panelBtn->setCheckable(true);
    panelBtn->setChecked(true);
    panelBtn->setToolTip(QStringLiteral("显示/隐藏左侧列表"));
    minBtn = new QPushButton(QStringLiteral("—"), titleBar);
    minBtn->setObjectName(QStringLiteral("winBtn"));
    minBtn->setFixedSize(34, 30);
    minBtn->setToolTip(QStringLiteral("最小化"));
    closeBtn = new QPushButton(QStringLiteral("×"), titleBar);
    closeBtn->setObjectName(QStringLiteral("winBtnClose"));
    closeBtn->setFixedSize(34, 30);
    closeBtn->setToolTip(QStringLiteral("关闭"));
    QHBoxLayout* titleLayout = new QHBoxLayout(titleBar);
    titleLayout->setContentsMargins(4, 0, 4, 0);
    titleLayout->setSpacing(0);
    titleLayout->addWidget(titleBarLabel);
    titleLayout->addWidget(panelBtn);
    titleLayout->addStretch(1);
    titleLayout->addWidget(minBtn);
    titleLayout->addWidget(closeBtn);

    folderView = new QListWidget(this);
    folderView->setFixedWidth(170);
    folderView->setMinimumHeight(120);
    folderView->setContextMenuPolicy(Qt::CustomContextMenu);
    QLabel* folderTitle = new QLabel(QStringLiteral("文件夹"), this);
    folderTitle->setObjectName(QStringLiteral("folderTitle"));

    openFolderBtn = new QPushButton(QStringLiteral("打开视频文件夹"), this);

    leftBox = new QWidget(this);
    QVBoxLayout* leftLayout = new QVBoxLayout(leftBox);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(2);
    leftLayout->addWidget(folderTitle);
    leftLayout->addWidget(folderView, 1);
    leftLayout->addWidget(openFolderBtn);

    titleLabel = new QLabel(QStringLiteral("未播放"), this);
    titleLabel->setObjectName(QStringLiteral("titleLabel"));
    timeLabel = new QLabel(QStringLiteral("00:00 / 00:00"), this);
    timeLabel->setObjectName(QStringLiteral("timeLabel"));

    positionSlider = new QSlider(Qt::Horizontal, this);
    positionSlider->setRange(0, 0);

    prevBtn = new QPushButton(QStringLiteral("上一部"), this);
    playBtn = new QPushButton(QStringLiteral("播放"), this);
    playBtn->setObjectName(QStringLiteral("playPauseBtn"));
    nextBtn = new QPushButton(QStringLiteral("下一部"), this);
    stopBtn = new QPushButton(style()->standardIcon(QStyle::SP_MediaStop), QStringLiteral("停止"), this);
    fullscreenBtn = new QPushButton(QStringLiteral("全屏"), this);
    fullscreenBtn->setMinimumWidth(80);
    muteBtn = new QPushButton(QStringLiteral("静音"), this);
    muteBtn->setCheckable(true);
    modeBtn = new QPushButton(QStringLiteral("顺序"), this);
    modeBtn->setToolTip(QStringLiteral("点击切换：顺序 → 循环 → 随机"));
    speedBtn = new QPushButton(QStringLiteral("1.0x"), this);
    speedBtn->setToolTip(QStringLiteral("点击切换播放速度"));
    speedBtn->setFixedWidth(56);
    volumeSlider = new QSlider(Qt::Horizontal, this);
    volumeSlider->setRange(0, 100);
    volumeSlider->setFixedWidth(110);

    infoRowWidget = new QWidget(this);
    QHBoxLayout* infoRow = new QHBoxLayout(infoRowWidget);
    infoRow->setContentsMargins(0, 0, 0, 0);
    infoRow->addWidget(titleLabel, 1);
    infoRow->addWidget(timeLabel);

    ctrlRowWidget = new QWidget(this);
    QHBoxLayout* ctrlRow = new QHBoxLayout(ctrlRowWidget);
    ctrlRow->setContentsMargins(0, 0, 0, 0);
    ctrlRow->addWidget(prevBtn);
    ctrlRow->addWidget(playBtn);
    ctrlRow->addWidget(nextBtn);
    ctrlRow->addWidget(stopBtn);
    ctrlRow->addWidget(positionSlider, 1);
    ctrlRow->addWidget(volumeSlider);
    ctrlRow->addWidget(muteBtn);
    ctrlRow->addWidget(modeBtn);
    ctrlRow->addWidget(speedBtn);
    ctrlRow->addWidget(fullscreenBtn);

    QVBoxLayout* rightLayout = new QVBoxLayout;
    rightLayout->addWidget(player, 1);
    rightLayout->addWidget(infoRowWidget);
    rightLayout->addWidget(ctrlRowWidget);

    QHBoxLayout* mainLayout = new QHBoxLayout;
    mainLayout->setContentsMargins(10, 10, 10, 10);
    mainLayout->addWidget(leftBox);
    mainLayout->addLayout(rightLayout, 1);

    QVBoxLayout* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);
    rootLayout->addWidget(titleBar);
    rootLayout->addLayout(mainLayout, 1);
    setLayout(rootLayout);

    setMinimumSize(900, 600);
    resize(1080, 720);
}

void VideoPlayerWidget::openFolder() {
    QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("选择视频文件夹"),
        folderNavPath.isEmpty() ? QDir::homePath() : folderNavPath,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (dir.isEmpty()) return;
    navigateFolder(dir);
}

bool VideoPlayerWidget::isVideoFile(const QString& suffix) const {
    return suffix == "mp4" || suffix == "avi" || suffix == "mkv" || suffix == "wmv"
        || suffix == "flv" || suffix == "mov" || suffix == "webm" || suffix == "m4v"
        || suffix == "ts" || suffix == "rm" || suffix == "rmvb" || suffix == "mpg"
        || suffix == "mpeg" || suffix == "3gp";
}

QString VideoPlayerWidget::displayName(const QString& path) const {
    return QFileInfo(path).fileName();
}

QString VideoPlayerWidget::fileMetaLine(const QString& path) const {
    QFileInfo fi(path);
    if (!fi.exists()) return QString();
    qint64 bytes = fi.size();
    if (bytes >= 1024LL * 1024 * 1024)
        return QStringLiteral("%1 GB").arg(bytes / (1024.0 * 1024 * 1024), 0, 'f', 1);
    if (bytes >= 1024 * 1024)
        return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024), 0, 'f', 1);
    return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 0);
}

QStringList VideoPlayerWidget::collectVideosFromDir(const QString& path, int depth) const {
    if (depth > 1) return QStringList();
    QStringList out;
    QDir dir(path);
    QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo& entry : entries) {
        if (entry.isDir()) {
            out += collectVideosFromDir(entry.absoluteFilePath(), depth + 1);
        }
        else if (entry.isFile() && isVideoFile(entry.suffix().toLower())) {
            out.append(entry.absoluteFilePath());
        }
    }
    return out;
}

void VideoPlayerWidget::rebuildFolderView() {
    bool blocked = folderView->blockSignals(true);
    folderView->clear();
    folderView->blockSignals(blocked);
    if (folderNavPath.isEmpty() || !QDir(folderNavPath).exists()) return;
    QListWidgetItem* upItem = new QListWidgetItem(
        QString(QChar(0x2190)) + QStringLiteral(" 返回上级"), folderView);
    upItem->setData(Qt::UserRole, QStringLiteral("__up__"));
    upItem->setData(Qt::UserRole + 1, QStringLiteral("up"));
    QDir root(folderNavPath);
    QFileInfoList entries = root.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
    std::sort(entries.begin(), entries.end(),
        [](const QFileInfo& a, const QFileInfo& b) {
            return a.fileName().toLower() < b.fileName().toLower();
        });
    for (const QFileInfo& entry : entries) {
        QString label = entry.fileName();
        QListWidgetItem* item;
        if (entry.isDir()) {
            item = new QListWidgetItem(QStringLiteral("[目录] ") + label, folderView);
            item->setData(Qt::UserRole, entry.absoluteFilePath());
            item->setData(Qt::UserRole + 1, QStringLiteral("dir"));
        }
        else if (entry.isFile() && isVideoFile(entry.suffix().toLower())) {
            item = new QListWidgetItem(label, folderView);
            item->setData(Qt::UserRole, entry.absoluteFilePath());
            item->setData(Qt::UserRole + 1, QStringLiteral("file"));
        }
    }
}

void VideoPlayerWidget::onFolderViewChanged(int row) {
    if (row < 0 || row >= folderView->count()) return;
    QListWidgetItem* item = folderView->item(row);
    if (!item) return;
    QString path = item->data(Qt::UserRole).toString();
    QString type = item->data(Qt::UserRole + 1).toString();
    if (type == QStringLiteral("dir")) {
        currentView = path;
        playPaths(collectVideosFromDir(path, 0), -1);
    }
    else if (type == QStringLiteral("file")) {
        // 以该文件所在文件夹的全部视频作为播放列表，从当前文件开始，保证上/下一部可用
        QStringList all = collectVideosFromDir(QFileInfo(path).absolutePath(), 0);
        int idx = all.indexOf(path);
        if (idx < 0) {
            all = QStringList() << path;
            idx = 0;
        }
        currentView = path;
        playPaths(all, idx);
    }
    else if (type == QStringLiteral("up")) {
        QString cur = QDir::cleanPath(folderNavPath);
        QString parent = QDir::cleanPath(cur + "/..");
        if (parent != cur) {
            QTimer::singleShot(0, this, [this, parent]() { navigateFolder(parent); });
        }
    }
}

void VideoPlayerWidget::onFolderDoubleClicked(QListWidgetItem* item) {
    if (!item) return;
    int row = folderView->row(item);
    if (row < 0 || row >= folderView->count()) return;
    QListWidgetItem* curItem = folderView->item(row);
    if (!curItem) return;
    QString path = curItem->data(Qt::UserRole).toString();
    QString type = curItem->data(Qt::UserRole + 1).toString();
    if (type == QStringLiteral("dir")) {
        QTimer::singleShot(0, this, [this, path]() { navigateFolder(path); });
    }
    else if (type == QStringLiteral("up")) {
        QString cur = QDir::cleanPath(folderNavPath);
        QString parent = QDir::cleanPath(cur + "/..");
        if (parent != cur) {
            QTimer::singleShot(0, this, [this, parent]() { navigateFolder(parent); });
        }
    }
}

void VideoPlayerWidget::navigateFolder(const QString& path) {
    if (path.isEmpty() || !QDir(path).exists()) return;
    folderNavPath = path;
    rebuildFolderView();
    currentView = path;
    playPaths(collectVideosFromDir(path, 0), -1);
}

void VideoPlayerWidget::playPaths(const QStringList& paths, int startIdx) {
    currentPaths = paths;
    if (!paths.isEmpty()) {
        int idx = startIdx >= 0 ? startIdx : 0;
        if (idx >= paths.size()) idx = 0;
        playAt(idx);
    }
    else {
        currentIndex = -1;
        player->stop();
        playBtn->setText(QStringLiteral("播放"));
        titleLabel->setText(QStringLiteral("文件夹中没有视频"));
    }
}

void VideoPlayerWidget::playAt(int idx) {
    if (currentPaths.isEmpty()) return;
    if (idx < 0 || idx >= currentPaths.size()) return;
    currentIndex = idx;
    player->loadFile(currentPaths.at(idx));
    player->play();
    playBtn->setText(QStringLiteral("暂停"));
    updateTitle();
}

void VideoPlayerWidget::playRandom() {
    if (currentPaths.isEmpty()) return;
    if (currentPaths.size() <= 1) {
        playAt(currentIndex >= 0 ? currentIndex : 0);
        return;
    }
    int n = currentIndex;
    while (n == currentIndex) {
        n = QRandomGenerator::global()->bounded(currentPaths.size());
    }
    playAt(n);
}


int VideoPlayerWidget::playlistIndex() const {
    return currentPaths.indexOf(player->currentFile());
}

bool VideoPlayerWidget::playlistHasMore() const {
    int idx = playlistIndex();
    return idx >= 0 && idx + 1 < currentPaths.size();
}

void VideoPlayerWidget::playPause() {
    if (player->isPlaying()) {
        player->pause();
        playBtn->setText(QStringLiteral("播放"));
    }
    else {
        player->play();
        playBtn->setText(QStringLiteral("暂停"));
    }
}

void VideoPlayerWidget::nextVideo() {
    if (currentPaths.isEmpty()) return;
    if (playMode == PlayMode::Shuffle) {
        playRandom();
        return;
    }
    // 手动"下一部"始终循环，保证按钮一定有反应
    int n = currentIndex + 1;
    if (n >= currentPaths.size()) n = 0;
    playAt(n);
}

void VideoPlayerWidget::prevVideo() {
    if (currentPaths.isEmpty()) return;
    if (playMode == PlayMode::Shuffle) {
        playRandom();
        return;
    }
    int n = currentIndex - 1;
    if (n < 0) n = currentPaths.size() - 1;
    playAt(n);
}

void VideoPlayerWidget::stopPlay() {
    player->stop();
    _pendingSeek = -1;
    playBtn->setText(QStringLiteral("播放"));
    positionSlider->setValue(0);
    timeLabel->setText(QStringLiteral("00:00 / 00:00"));
}

void VideoPlayerWidget::toggleFullscreen() {
    fullscreen = !fullscreen;
    if (fullscreen) {
        if (!_normalGeoValid) {
            _normalGeo = geometry();
            _normalGeoValid = true;
        }
        // 只留视频画面：隐藏标题栏、左侧导航、信息行、控制条
        titleBar->hide();
        leftBox->hide();
        infoRowWidget->hide();
        ctrlRowWidget->hide();
        controlsHideTimer->stop();
        QScreen* scr = QGuiApplication::screenAt(geometry().center());
        if (!scr) scr = QGuiApplication::primaryScreen();
        if (scr) setGeometry(scr->geometry());
        raise();
        activateWindow();
        fullscreenBtn->setText(QStringLiteral("退出全屏"));
    }
    else {
        titleBar->show();
        // 退出全屏时尊重用户的列表显示设置（☰ 按钮状态）
        leftBox->setVisible(panelBtn->isChecked());
        infoRowWidget->show();
        ctrlRowWidget->show();
        controlsHideTimer->stop();
        if (_normalGeoValid) {
            setGeometry(_normalGeo);
        }
        fullscreenBtn->setText(QStringLiteral("全屏"));
    }
}

void VideoPlayerWidget::toggleMute() {
    if (muteBtn->isChecked()) {
        lastVolume = volumeSlider->value();
        player->setVolume(0);
        volumeSlider->setValue(0);
    }
    else {
        player->setVolume(lastVolume);
        volumeSlider->setValue(lastVolume);
    }
}

void VideoPlayerWidget::updatePosition(qint64 pos) {
    positionSlider->setValue(static_cast<int>(pos));
    timeLabel->setText(QStringLiteral("%1 / %2")
        .arg(formatTime(pos))
        .arg(formatTime(player->duration())));
}

void VideoPlayerWidget::updateDuration(qint64 dur) {
    positionSlider->setRange(0, static_cast<int>(dur));
    if (dur <= 0) {
        timeLabel->setText(QStringLiteral("00:00 / 00:00"));
        // 媒体尚未加载完成（时长未知）：不能执行恢复跳转，否则会把 mpv 解码管道搞到异常状态
        return;
    }
    // 会话恢复：媒体确实加载完成（有时长）后再跳转到上次位置
    if (_pendingSeek >= 0) {
        qint64 pos = _pendingSeek;
        _pendingSeek = -1;
        // 上次位置接近片尾（5 秒内）则从头播，避免一恢复就播完卡黑屏
        if (pos >= dur - 5000) pos = 0;
        if (pos > 0) player->seek(pos);
    }
}

void VideoPlayerWidget::showFullscreenControls() {
    if (!fullscreen) return;
    infoRowWidget->show();
    ctrlRowWidget->show();
}

void VideoPlayerWidget::hideFullscreenControls() {
    if (!fullscreen) return;
    titleBar->hide();
    infoRowWidget->hide();
    ctrlRowWidget->hide();
}

void VideoPlayerWidget::restartControlsHideTimer() {
    if (!fullscreen) return;
    controlsHideTimer->start();
}

void VideoPlayerWidget::updateVolume(int v) {
    player->setVolume(v);
    lastVolume = v;
    muteBtn->setChecked(v == 0);
    // 节流写注册表：停止调节 300ms 后才保存，避免长按音量键时频繁 I/O
    if (volumeSaveTimer) volumeSaveTimer->start();
}

void VideoPlayerWidget::updateTitle() {
    QString path = player->currentFile();
    if (path.isEmpty()) {
        titleLabel->setText(QStringLiteral("未播放"));
        titleBarLabel->setText(QStringLiteral("视频播放器"));
        _lastSeekTarget = -1;
        return;
    }
    titleLabel->setText(displayName(path));
    titleBarLabel->setText(displayName(path));
    setWindowTitle(displayName(path));
    _lastSeekTarget = -1;
}

void VideoPlayerWidget::loadVolumeFromSettings() {
    QSettings settings("MyCompany", "RestReminderApp");
    int vol = settings.value("videoVolume", 80).toInt();
    if (vol < 0) vol = 0;
    if (vol > 100) vol = 100;
    volumeSlider->setValue(vol);
    player->setVolume(vol);
    lastVolume = vol;
}

void VideoPlayerWidget::saveGeometry() {
    QSettings settings("MyCompany", "RestReminderApp");
    settings.setValue("videoWinGeo", QWidget::saveGeometry());
}

void VideoPlayerWidget::restoreGeometry() {
    QSettings settings("MyCompany", "RestReminderApp");
    QByteArray geo = settings.value("videoWinGeo").toByteArray();
    if (!geo.isEmpty()) {
        QWidget::restoreGeometry(geo);
    }
}

QString VideoPlayerWidget::formatTime(qint64 ms) const {
    if (ms < 0) ms = 0;
    int totalSec = static_cast<int>(ms / 1000);
    int h = totalSec / 3600;
    int m = (totalSec % 3600) / 60;
    int s = totalSec % 60;
    if (h > 0) {
        return QStringLiteral("%1:%2:%3").arg(h).arg(m, 2, 10, QLatin1Char('0')).arg(s, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2").arg(m, 2, 10, QLatin1Char('0')).arg(s, 2, 10, QLatin1Char('0'));
}

void VideoPlayerWidget::mouseDoubleClickEvent(QMouseEvent* event) {
    toggleFullscreen();
    QWidget::mouseDoubleClickEvent(event);
}

void VideoPlayerWidget::seekRelative(qint64 deltaMs, bool repeat) {
    qint64 target;
    // mpv 的 position() 是异步更新的：长按时若每次都读当前位置，会一直跳到同一个点。
    // 所以按住期间基于上次的目标值继续累加，实现持续快进/快退。
    if (repeat && _lastSeekTarget >= 0)
        target = _lastSeekTarget + deltaMs;
    else
        target = player->position() + deltaMs;
    _lastSeekTarget = qMax<qint64>(0, target);
    player->seek(_lastSeekTarget);
}

void VideoPlayerWidget::cyclePlayMode() {
    if (playMode == PlayMode::Order) playMode = PlayMode::Loop;
    else if (playMode == PlayMode::Loop) playMode = PlayMode::Shuffle;
    else playMode = PlayMode::Order;
    applyPlayModeUI();
    QSettings settings("MyCompany", "RestReminderApp");
    settings.setValue("videoPlayMode", static_cast<int>(playMode));
}

void VideoPlayerWidget::applyPlayModeUI() {
    switch (playMode) {
    case PlayMode::Order:   modeBtn->setText(QStringLiteral("顺序")); break;
    case PlayMode::Loop:    modeBtn->setText(QStringLiteral("循环")); break;
    case PlayMode::Shuffle: modeBtn->setText(QStringLiteral("随机")); break;
    }
}

void VideoPlayerWidget::loadPlayModeFromSettings() {
    QSettings settings("MyCompany", "RestReminderApp");
    int m = settings.value("videoPlayMode", 0).toInt();
    if (m == 1) playMode = PlayMode::Loop;
    else if (m == 2) playMode = PlayMode::Shuffle;
    else playMode = PlayMode::Order;
    applyPlayModeUI();
}

void VideoPlayerWidget::cycleSpeed() {
    static const double speeds[] = { 0.5, 1.0, 1.25, 1.5, 2.0 };
    const int n = static_cast<int>(sizeof(speeds) / sizeof(speeds[0]));
    speedIndex = (speedIndex + 1) % n;
    applySpeedUI();
    QSettings settings("MyCompany", "RestReminderApp");
    settings.setValue("videoSpeedIndex", speedIndex);
}

void VideoPlayerWidget::applySpeedUI() {
    static const double speeds[] = { 0.5, 1.0, 1.25, 1.5, 2.0 };
    const int n = static_cast<int>(sizeof(speeds) / sizeof(speeds[0]));
    if (speedIndex < 0) speedIndex = 0;
    if (speedIndex >= n) speedIndex = n - 1;
    player->setSpeed(speeds[speedIndex]);
    QString txt;
    if (qAbs(speeds[speedIndex] - qRound(speeds[speedIndex])) < 0.001)
        txt = QString::number(speeds[speedIndex], 'f', 1);
    else
        txt = QString::number(speeds[speedIndex], 'g', 3);
    speedBtn->setText(txt + QStringLiteral("x"));
}

void VideoPlayerWidget::loadSpeedFromSettings() {
    QSettings settings("MyCompany", "RestReminderApp");
    speedIndex = settings.value("videoSpeedIndex", 1).toInt();  // 默认 1 → 1.0x
    applySpeedUI();
}

void VideoPlayerWidget::showAudioTrackMenu(const QPoint& gpos) {
    QList<MpvWidget::AudioTrack> tracks = player->audioTracks();
    QMenu menu(this);
    menu.setTitle(QStringLiteral("选择音轨"));
    if (tracks.isEmpty()) {
        QAction* act = menu.addAction(QStringLiteral("无可用音轨"));
        act->setEnabled(false);
        menu.exec(gpos);
        return;
    }
    const int cur = player->currentAudioTrack();
    for (const MpvWidget::AudioTrack& t : tracks) {
        QAction* act = menu.addAction(displayTrackName(t));
        act->setCheckable(true);
        act->setChecked(t.id == cur);
        connect(act, &QAction::triggered, this, [this, id = t.id]() {
            player->setAudioTrack(id);
        });
    }
    menu.exec(gpos);
}

QString VideoPlayerWidget::displayTrackName(const MpvWidget::AudioTrack& t) const {
    const QString lang = t.lang.toLower();
    if (lang.startsWith("zh") || lang.startsWith("chi")) return QStringLiteral("中文");
    if (lang.startsWith("en") || lang.startsWith("eng")) return QStringLiteral("英文");
    if (lang.startsWith("ja") || lang.startsWith("jpn")) return QStringLiteral("日语");
    if (lang.startsWith("ko")) return QStringLiteral("韩语");
    if (lang.startsWith("fr")) return QStringLiteral("法语");
    if (lang.startsWith("de")) return QStringLiteral("德语");
    if (lang.startsWith("ru")) return QStringLiteral("俄语");
    if (lang.startsWith("th")) return QStringLiteral("泰语");
    if (lang.startsWith("es")) return QStringLiteral("西班牙语");
    if (!t.title.isEmpty()) return t.title;
    return QStringLiteral("音轨 %1").arg(t.id);
}

void VideoPlayerWidget::onGlReady() {
    if (!restorePending) return;
    restorePending = false;
    restoreLastSession();
}

void VideoPlayerWidget::restoreLastSession() {
    QSettings settings("MyCompany", "RestReminderApp");
    QString file = settings.value("videoLastFile").toString();
    qint64 pos = settings.value("videoLastPos", 0).toLongLong();
    if (file.isEmpty() || !QFileInfo(file).exists()) return;

    // 恢复左侧导航到上次视频所在文件夹
    folderNavPath = QFileInfo(file).absolutePath();
    rebuildFolderView();

    // 以所在文件夹全部视频为列表，从上次视频开始播放
    QStringList all = collectVideosFromDir(folderNavPath, 0);
    int idx = all.indexOf(file);
    if (idx >= 0) {
        playPaths(all, idx);
    }
    else {
        playPaths(QStringList() << file, 0);
    }
    // 等媒体加载完成（updateDuration）后再跳转
    _pendingSeek = pos;
    if (pos <= 0) _pendingSeek = -1;
}

void VideoPlayerWidget::toggleLeftPanel() {
    bool visible = !leftBox->isVisible();
    leftBox->setVisible(visible);
    panelBtn->setChecked(visible);
}

bool VideoPlayerWidget::eventFilter(QObject* obj, QEvent* ev) {
    // 标题栏拖拽移动窗口（无边框窗口）
    if (obj == titleBar || obj == titleBarLabel) {
        if (ev->type() == QEvent::MouseButtonPress) {
            QMouseEvent* me = static_cast<QMouseEvent*>(ev);
            if (me->button() == Qt::LeftButton) {
                _dragging = true;
                _dragOffset = me->globalPos() - frameGeometry().topLeft();
                return true;
            }
        }
        else if (ev->type() == QEvent::MouseMove) {
            QMouseEvent* me = static_cast<QMouseEvent*>(ev);
            if (_dragging && (me->buttons() & Qt::LeftButton)) {
                move(me->globalPos() - _dragOffset);
                return true;
            }
        }
        else if (ev->type() == QEvent::MouseButtonRelease) {
            QMouseEvent* me = static_cast<QMouseEvent*>(ev);
            if (me->button() == Qt::LeftButton) {
                _dragging = false;
                return true;
            }
        }
        return QWidget::eventFilter(obj, ev);
    }

    // 在视频画面上：左键单击暂停/播放，右键弹出音轨选择
    if (obj == player && ev->type() == QEvent::MouseButtonRelease) {
        QMouseEvent* me = static_cast<QMouseEvent*>(ev);
        if (me->button() == Qt::LeftButton) {
            if (clickPending) {
                // 250ms 内的第二次点击：属于双击，取消单击动作
                clickPending = false;
                singleClickTimer->stop();
            }
            else {
                clickPending = true;
                singleClickTimer->start();
            }
            return true;
        }
        if (me->button() == Qt::RightButton) {
            showAudioTrackMenu(me->globalPos());
            return true;
        }
    }

    // 在视频画面上滚动滚轮调节音量
    if (obj == player && ev->type() == QEvent::Wheel) {
        QWheelEvent* we = static_cast<QWheelEvent*>(ev);
        int delta = we->angleDelta().y();
        if (delta != 0) {
            int step = (delta > 0) ? 5 : -5;
            volumeSlider->setValue(qBound(0, volumeSlider->value() + step, 100));
            return true;
        }
    }

    // 点击进度条任意位置：直接跳到该位置（QSlider 默认点轨道只移动一页）
    if (obj == positionSlider && ev->type() == QEvent::MouseButtonPress) {
        QMouseEvent* me = static_cast<QMouseEvent*>(ev);
        if (me->button() == Qt::LeftButton) {
            QSlider* s = positionSlider;
            int pos = QStyle::sliderValueFromPosition(
                s->minimum(), s->maximum(), me->pos().x(), s->width());
            s->setValue(pos);
            player->seek(pos);
            return true;
        }
    }

    // 全屏时：鼠标滑到窗口顶部显示标题栏（含电影名），滑到底部显示控制条，移开后延迟隐藏
    if (fullscreen && obj == player && ev->type() == QEvent::MouseMove) {
        QPoint gp = QCursor::pos();
        const QRect geo = geometry();
        const bool inTop = geo.contains(gp) && gp.y() <= geo.top() + 60;
        const bool inBottom = geo.contains(gp) && gp.y() >= geo.bottom() - 60;
        if (inTop) {
            titleBar->show();
            controlsHideTimer->stop();
        }
        else if (inBottom) {
            titleBar->hide();
            showFullscreenControls();
            controlsHideTimer->stop();
        }
        else {
            restartControlsHideTimer();
        }
        // 不消费事件，让视频画面照常收到鼠标移动
    }

    // 方向键：焦点在子控件（进度条、按钮、播放列表）时也保持播放器快捷键生效
    if (ev->type() == QEvent::KeyPress) {
        QKeyEvent* ke = static_cast<QKeyEvent*>(ev);
        const bool inFolder = (obj == folderView);
        switch (ke->key()) {
        case Qt::Key_Left:
            seekRelative(-5000, ke->isAutoRepeat());
            return true;
        case Qt::Key_Right:
            seekRelative(5000, ke->isAutoRepeat());
            return true;
        case Qt::Key_Up:
            // 播放列表里保留上下键移动选择，其余控件都用于调音量
            if (inFolder) return false;
            volumeSlider->setValue(qBound(0, volumeSlider->value() + 5, 100));
            return true;
        case Qt::Key_Down:
            if (inFolder) return false;
            volumeSlider->setValue(qBound(0, volumeSlider->value() - 5, 100));
            return true;
        default:
            break;
        }
    }
    return QWidget::eventFilter(obj, ev);
}


void VideoPlayerWidget::keyPressEvent(QKeyEvent* event) {
    switch (event->key()) {
    case Qt::Key_Space:
        playPause();
        event->accept();
        return;
    case Qt::Key_Escape:
        if (fullscreen) toggleFullscreen();
        event->accept();
        return;
    case Qt::Key_Left:
        seekRelative(-5000, event->isAutoRepeat());
        event->accept();
        return;
    case Qt::Key_Right:
        seekRelative(5000, event->isAutoRepeat());
        event->accept();
        return;
    case Qt::Key_Up:
        volumeSlider->setValue(volumeSlider->value() + 5);
        event->accept();
        return;
    case Qt::Key_Down:
        volumeSlider->setValue(volumeSlider->value() - 5);
        event->accept();
        return;
    default:
        QWidget::keyPressEvent(event);
    }
}
