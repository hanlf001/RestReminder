#include "VideoPlayerWidget.h"
#include "UiKit.h"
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
#include <QThread>
#include <QAbstractItemView>
#include <QGuiApplication>
#include <QRandomGenerator>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QDir>
#include <QScreen>
#include <memory>

// ---- 播放器专属样式：藏青底 + 蓝色强调（和备份窗口侧栏、音乐播放器同一套）。
// 按钮 / 列表 / 滑块 / 菜单这些通用控件样式在 UiKit 的深色层里 ----
static const QString kVideoStyle = QStringLiteral(R"(
QWidget#VideoPlayerWidget {
    background: #101a2b;
    color: #e6e9f0;
    font-family: "Microsoft YaHei";
    font-size: 13px;
}
QWidget#titleBar {
    background: #101a2b;
    border-bottom: 1px solid #243553;
}
QLabel#titleBarLabel {
    color: #ffffff;
    font-size: 14px;
    font-weight: bold;
    padding-left: 10px;
}
QPushButton#winBtn, QPushButton#winBtnClose {
    background: transparent;
    color: #9fb0c8;
    border: none;
    border-radius: 6px;
    font-size: 15px;
    padding: 4px 12px;
}
QPushButton#winBtn:hover { background: #243553; color: #ffffff; }
QPushButton#winBtnClose:hover { background: #d64545; color: #ffffff; }
QPushButton#playPauseBtn {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
        stop:0 #2b6ef2, stop:1 #4d8bff);
    color: #ffffff;
    font-weight: bold;
    border: none;
    border-radius: 8px;
    padding: 6px 20px;
}
QPushButton#playPauseBtn:hover {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
        stop:0 #1f5fdb, stop:1 #3d7cf5);
}
QPushButton#playPauseBtn:pressed { background: #1a55c8; }
QLabel#titleLabel { color: #ffffff; font-size: 15px; font-weight: bold; }
QLabel#timeLabel { color: #9fb0c8; font-size: 12px; }
QLabel#folderTitle { color: #8494a8; font-size: 11px; font-weight: bold; letter-spacing: 2px; }
QLineEdit#searchEdit {
    background: #101a2b;
    border: 1px solid #2f4468;
    border-radius: 8px;
    padding: 4px 8px;
    color: #e6e9f0;
}
QVideoWidget { background: #000000; }
)");

VideoPlayerWidget::VideoPlayerWidget(QWidget* parent)
    : QWidget(parent),
    player(new MpvWidget(this)) {

    setObjectName(QStringLiteral("VideoPlayerWidget"));
    setWindowTitle(QStringLiteral("视频播放器"));
    setWindowFlags(Qt::FramelessWindowHint | Qt::Window);
    Ui::applyDark(this, kVideoStyle);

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
        QSettings settings(AppSettings::org(), AppSettings::app());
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
    Ui::keepOnScreen(this);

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
    // 后台可能还在找视频：让它收工并等一下，免得程序退出时线程还在跑
    if (folderScanCancel)
        folderScanCancel->store(true);
    if (folderScanThread && folderScanThread->isRunning())
        folderScanThread->wait(3000);
    saveGeometry();
    // 记住上次播放的视频和进度，下次打开自动恢复
    QSettings settings(AppSettings::org(), AppSettings::app());
    QString file = player->currentFile();
    if (!file.isEmpty()) {
        settings.setValue("videoLastFile", file);
        settings.setValue("videoLastPos", player->position());
    }
}

void VideoPlayerWidget::playPauseBtnIdle() {
    setPlayPauseUi(false);
}

void VideoPlayerWidget::setPlayPauseUi(bool playing) {
    playBtn->setIcon(Ui::icon(playing ? QStringLiteral("pause") : QStringLiteral("play"),
                              QColor(255, 255, 255)));
    playBtn->setToolTip(playing ? QStringLiteral("暂停") : QStringLiteral("播放"));
}

void VideoPlayerWidget::updateMuteBtnUi() {
    const bool muted = muteBtn->isChecked();
    muteBtn->setIcon(Ui::icon(muted ? QStringLiteral("volume-x") : QStringLiteral("volume"),
                              QColor(0xdb, 0xe4, 0xf0)));
    muteBtn->setToolTip(muted ? QStringLiteral("取消静音") : QStringLiteral("静音"));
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

    openFolderBtn = new QPushButton(this);
    openFolderBtn->setIcon(Ui::icon(QStringLiteral("folder"), QColor(0xdb, 0xe4, 0xf0)));
    openFolderBtn->setToolTip(QStringLiteral("打开视频文件夹"));
    openFolderBtn->setFixedWidth(34);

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

    // 播放器按钮一律只放图标，说明放 tooltip；播放/暂停、静音、播放模式的图标随状态换
    const QColor iconClr(0xdb, 0xe4, 0xf0);
    prevBtn = new QPushButton(this);
    prevBtn->setIcon(Ui::icon(QStringLiteral("prev"), iconClr));
    prevBtn->setToolTip(QStringLiteral("上一部"));
    playBtn = new QPushButton(this);
    setPlayPauseUi(false);
    playBtn->setObjectName(QStringLiteral("playPauseBtn"));
    nextBtn = new QPushButton(this);
    nextBtn->setIcon(Ui::icon(QStringLiteral("next"), iconClr));
    nextBtn->setToolTip(QStringLiteral("下一部"));
    stopBtn = new QPushButton(this);
    stopBtn->setIcon(Ui::icon(QStringLiteral("stop"), iconClr));
    stopBtn->setToolTip(QStringLiteral("停止"));
    fullscreenBtn = new QPushButton(this);
    fullscreenBtn->setIcon(Ui::icon(QStringLiteral("expand"), iconClr));
    fullscreenBtn->setToolTip(QStringLiteral("全屏"));
    fullscreenBtn->setFixedWidth(34);
    muteBtn = new QPushButton(this);
    muteBtn->setIcon(Ui::icon(QStringLiteral("volume"), iconClr));
    muteBtn->setToolTip(QStringLiteral("静音"));
    muteBtn->setCheckable(true);
    modeBtn = new QPushButton(this);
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

// 能播的视频后缀
static bool videoSuffixOk(const QString& suffix) {
    return suffix == "mp4" || suffix == "avi" || suffix == "mkv" || suffix == "wmv"
        || suffix == "flv" || suffix == "mov" || suffix == "webm" || suffix == "m4v"
        || suffix == "ts" || suffix == "rm" || suffix == "rmvb" || suffix == "mpg"
        || suffix == "mpeg" || suffix == "3gp";
}

bool VideoPlayerWidget::isVideoFile(const QString& suffix) const {
    return videoSuffixOk(suffix);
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

// 往下找视频时都不跟随符号链接 / 目录联接：用户目录下那几个指回上级的联接会让递归成环
static const QDir::Filters kScanFilter =
    QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks;

// 扫描出来的路径和 mpv 报回来的路径写法可能不一样（分隔符、绝对/相对），比之前先统一
static QString normVideoPath(const QString& path) {
    return QDir::cleanPath(QDir::fromNativeSeparators(path));
}

// 扫描中途的“该收工了”检查：每看过 32 项看一眼标记，作废的扫描就不用把整棵目录树走完
struct ScanCancel {
    const std::atomic_bool* flag;
    int ticks = 0;
    bool operator()() { return flag && (++ticks & 0x1F) == 0 && flag->load(); }
};

// 左侧列表的一行
struct FolderEntry {
    QString path;         // 文件夹 / 视频文件的完整路径
    QString type;         // "dir" 里面有视频的子文件夹；"file" 能播的视频
    QStringList videos;   // 点这一行时播放的列表：子文件夹里的全部视频 / 这一个文件
};

// 扫完一个文件夹的结果
struct FolderScan {
    QVector<FolderEntry> entries;   // 该显示的行：能播的视频 + 里面确实有视频的子文件夹
    QStringList videos;             // 这个文件夹（含任意深的子文件夹）的全部视频，顺序和左侧列表一致
};

// 文件夹里（含任意深的子文件夹）全部能播的视频，按名字顺序
static QStringList scanVideos(const QString& path, ScanCancel* cancel) {
    QStringList out;
    QDir dir(path);
    const QFileInfoList entries = dir.entryInfoList(kScanFilter, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo& entry : entries) {
        if ((*cancel)())
            return out;
        if (entry.isDir())
            out += scanVideos(entry.absoluteFilePath(), cancel);
        else if (videoSuffixOk(entry.suffix().toLower()))
            out.append(entry.absoluteFilePath());
    }
    return out;
}

// 列出一个文件夹里该显示的行：能播的视频，以及往里找确实有视频的子文件夹；
// 顺手把这个文件夹的全部视频收成播放列表，点行的时候就不用再扫一遍
static FolderScan scanFolder(const QString& path, const std::atomic_bool* cancel) {
    FolderScan out;
    ScanCancel stop{ cancel };
    QDir dir(path);
    const QFileInfoList entries = dir.entryInfoList(kScanFilter, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo& entry : entries) {
        if (stop())
            break;
        if (entry.isDir()) {
            const QStringList sub = scanVideos(entry.absoluteFilePath(), &stop);
            if (!sub.isEmpty())
                out.entries.append({ entry.absoluteFilePath(), QStringLiteral("dir"), sub });
        }
        else if (videoSuffixOk(entry.suffix().toLower())) {
            out.entries.append({ entry.absoluteFilePath(), QStringLiteral("file"),
                                 QStringList() << entry.absoluteFilePath() });
        }
    }
    for (const FolderEntry& e : out.entries)
        out.videos += e.videos;
    return out;
}

void VideoPlayerWidget::rebuildFolderView() {
    // 上一次扫描作废：编号加一让它的结果被丢弃，并让它提前收工
    const quint64 gen = ++folderScanGen;
    if (folderScanCancel)
        folderScanCancel->store(true);

    bool blocked = folderView->blockSignals(true);
    folderView->clear();
    folderView->blockSignals(blocked);
    folderVideos.clear();
    if (folderNavPath.isEmpty() || !QDir(folderNavPath).exists()) return;
    QListWidgetItem* upItem = new QListWidgetItem(
        QString(QChar(0x2190)) + QStringLiteral(" 返回上级"), folderView);
    upItem->setData(Qt::UserRole, QStringLiteral("__up__"));
    upItem->setData(Qt::UserRole + 1, QStringLiteral("up"));

    // 每个子文件夹都要往里找有没有视频，目录树很大时要扫一会儿：放到后台线程跑，
    // 扫完再回来填列表。期间先放一行占位
    const QString path = folderNavPath;
    QListWidgetItem* busyItem = new QListWidgetItem(QStringLiteral("正在查找视频…"), folderView);
    busyItem->setFlags(Qt::NoItemFlags);

    const auto cancel = folderScanCancel = std::make_shared<std::atomic_bool>(false);
    const auto result = std::make_shared<FolderScan>();
    QThread* thread = folderScanThread = QThread::create([path, result, cancel]() {
        *result = scanFolder(path, cancel.get());
    });
    connect(thread, &QThread::finished, this, [this, thread, result, gen, busyItem]() {
        if (folderScanThread == thread)
            folderScanThread = nullptr;
        if (gen != folderScanGen) return;   // 已经切到别的文件夹了
        delete folderView->takeItem(folderView->row(busyItem));
        for (const FolderEntry& e : result->entries) {
            const QString label = e.type == QLatin1String("dir")
                ? QStringLiteral("[目录] ") + QFileInfo(e.path).fileName()
                : QFileInfo(e.path).fileName();
            QListWidgetItem* item = new QListWidgetItem(label, folderView);
            item->setData(Qt::UserRole, e.path);
            item->setData(Qt::UserRole + 1, e.type);
            item->setData(Qt::UserRole + 2, e.videos);
        }
        folderVideos = result->videos;
        // 进入新文件夹：等列表扫出来再从这个文件夹的第一个视频开始播（视频列表是扫描时顺手收的，
        // 界面上不用再同步扫一遍）
        if (playAfterScan) {
            playAfterScan = false;
            playPaths(folderVideos, -1);
        }
        // 恢复上次播放：视频已经先播起来了，这里把“只有它一个”的列表换成所在文件夹的全部视频，接着播
        else if (adoptScanPlaylist) {
            adoptScanPlaylist = false;
            const int idx = folderVideos.indexOf(normVideoPath(player->currentFile()));
            if (idx >= 0) {
                currentPaths = folderVideos;
                currentIndex = idx;
            }
        }
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

void VideoPlayerWidget::onFolderViewChanged(int row) {
    if (row < 0 || row >= folderView->count()) return;
    QListWidgetItem* item = folderView->item(row);
    if (!item) return;
    QString path = item->data(Qt::UserRole).toString();
    QString type = item->data(Qt::UserRole + 1).toString();
    if (type == QStringLiteral("dir")) {
        currentView = path;
        playPaths(item->data(Qt::UserRole + 2).toStringList(), -1);
    }
    else if (type == QStringLiteral("file")) {
        // 以当前文件夹的全部视频作为播放列表，从点的这个开始，保证上/下一部可用
        QStringList all = folderVideos;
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
    currentView = path;
    // 视频列表和左侧列表一起在后台扫描里出，扫完再从这个文件夹的第一个视频开始播
    playAfterScan = true;
    adoptScanPlaylist = false;
    rebuildFolderView();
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
        setPlayPauseUi(false);
        titleLabel->setText(QStringLiteral("文件夹中没有视频"));
    }
}

void VideoPlayerWidget::playAt(int idx) {
    if (currentPaths.isEmpty()) return;
    if (idx < 0 || idx >= currentPaths.size()) return;
    currentIndex = idx;
    player->loadFile(currentPaths.at(idx));
    player->play();
    setPlayPauseUi(true);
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
    return currentPaths.indexOf(normVideoPath(player->currentFile()));
}

bool VideoPlayerWidget::playlistHasMore() const {
    int idx = playlistIndex();
    return idx >= 0 && idx + 1 < currentPaths.size();
}

void VideoPlayerWidget::playPause() {
    if (player->isPlaying()) {
        player->pause();
        setPlayPauseUi(false);
    }
    else {
        player->play();
        setPlayPauseUi(true);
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
    setPlayPauseUi(false);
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
    updateMuteBtnUi();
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
    updateMuteBtnUi();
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
    QSettings settings(AppSettings::org(), AppSettings::app());
    int vol = settings.value("videoVolume", 80).toInt();
    if (vol < 0) vol = 0;
    if (vol > 100) vol = 100;
    volumeSlider->setValue(vol);
    player->setVolume(vol);
    lastVolume = vol;
}

void VideoPlayerWidget::saveGeometry() {
    QSettings settings(AppSettings::org(), AppSettings::app());
    settings.setValue("videoWinGeo", QWidget::saveGeometry());
}

void VideoPlayerWidget::restoreGeometry() {
    QSettings settings(AppSettings::org(), AppSettings::app());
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
    QSettings settings(AppSettings::org(), AppSettings::app());
    settings.setValue("videoPlayMode", static_cast<int>(playMode));
}

void VideoPlayerWidget::applyPlayModeUI() {
    const QColor iconClr(0xdb, 0xe4, 0xf0);
    QString tip;
    QString name;
    switch (playMode) {
    case PlayMode::Order:   name = QStringLiteral("order");   tip = QStringLiteral("顺序播放"); break;
    case PlayMode::Loop:    name = QStringLiteral("repeat");  tip = QStringLiteral("循环播放"); break;
    case PlayMode::Shuffle: name = QStringLiteral("shuffle"); tip = QStringLiteral("随机播放"); break;
    }
    modeBtn->setIcon(Ui::icon(name, iconClr));
    modeBtn->setToolTip(tip + QStringLiteral("；点击切换"));
}

void VideoPlayerWidget::loadPlayModeFromSettings() {
    QSettings settings(AppSettings::org(), AppSettings::app());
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
    QSettings settings(AppSettings::org(), AppSettings::app());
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
    QSettings settings(AppSettings::org(), AppSettings::app());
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
    QSettings settings(AppSettings::org(), AppSettings::app());
    QString file = settings.value("videoLastFile").toString();
    qint64 pos = settings.value("videoLastPos", 0).toLongLong();
    if (file.isEmpty() || !QFileInfo(file).exists()) return;

    // 恢复左侧导航到上次视频所在文件夹。视频先播起来不等扫描；列表扫完后
    // 会把播放列表换成所在文件夹的全部视频，上/下一部就能用了（见 rebuildFolderView）
    folderNavPath = QFileInfo(file).absolutePath();
    adoptScanPlaylist = true;
    rebuildFolderView();
    playPaths(QStringList() << file, 0);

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
