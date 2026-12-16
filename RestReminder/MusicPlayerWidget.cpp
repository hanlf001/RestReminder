#include "MusicPlayerWidget.h"
#include "UiKit.h"
#include <QSettings>
#include <QFileInfoList>
#include <QMediaMetaData>
#include <QPushButton>
#include <QLabel>
#include <QListWidget>
#include <QSlider>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFileDialog>
#include <QUrl>
#include <QTime>
#include <QStyle>
#include <QListWidgetItem>
#include <QMimeData>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QKeyEvent>
#include <QCloseEvent>
#include <QMenu>
#include <QAction>
#include <QMessageBox>
#include <QInputDialog>
#include <QLineEdit>
#include <QShortcut>
#include <QProcess>
#include <QPlainTextEdit>
#include <QTextBrowser>
#include <QDesktopServices>
#include <QTimer>
#include <QTextCodec>
#include <QTextStream>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QMouseEvent>
#include <QShowEvent>
#include <QGuiApplication>
#include <QScreen>
#include <QDateTime>
#include <QRegularExpression>
#include <QFile>
#include <QMutex>
#include <QHash>
#include <QThread>
#include <QStandardPaths>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <algorithm>
#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#include <string>
#endif

// ---- 从文件头解析音频时长（WAV/MP3/FLAC，无需完整解码），失败返回 -1 ----
// 解析结果缓存到内存：后台扫描算一次，列表展示直接命中，避免重复文件 IO
static QHash<QString, double> g_durCache;
static QMutex g_durMutex;

static double audioDurationSecImpl(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return -1;
    QByteArray head = f.read(65536);
    f.close();
    const char* d = head.constData();
    int hs = head.size();
    if (hs < 12) return -1;
    // ---- WAV ----
    if (head.startsWith("RIFF") && head.mid(8, 4) == "WAVE") {
        if (hs < 36) return -1;
        int pos = 12, dataSize = 0;
        while (pos + 8 <= hs) {
            QByteArray id = head.mid(pos, 4);
            quint32 sz = (quint32)(quint8)d[pos+4] | ((quint32)(quint8)d[pos+5] << 8)
                       | ((quint32)(quint8)d[pos+6] << 16) | ((quint32)(quint8)d[pos+7] << 24);
            if (id == "data") { dataSize = (int)sz; break; }
            pos += 8 + (int)sz;
            if (sz % 2) pos++;
        }
        if (dataSize <= 0) return -1;
        int ch = (quint8)d[22] | ((quint8)d[23] << 8);
        quint32 rate = (quint32)(quint8)d[24] | ((quint32)(quint8)d[25] << 8)
                     | ((quint32)(quint8)d[26] << 16) | ((quint32)(quint8)d[27] << 24);
        int bits = (quint8)d[34] | ((quint8)d[35] << 8);
        if (ch <= 0 || rate == 0 || bits <= 0) return -1;
        double bytesPerSec = (double)rate * ch * bits / 8.0;
        if (bytesPerSec <= 0) return -1;
        return dataSize / bytesPerSec;
    }
    // ---- FLAC ----
    if (head.startsWith("fLaC") && hs >= 8 + 18) {
        quint32 len = ((quint32)(quint8)d[5] << 16) | ((quint32)(quint8)d[6] << 8) | (quint8)d[7];
        if ((int)len >= 18 && 8 + (int)len <= hs) {
            const uchar* s = (const uchar*)(d + 8);
            quint64 v = ((quint64)s[10] << 40) | ((quint64)s[11] << 32) | ((quint64)s[12] << 24)
                      | ((quint64)s[13] << 16) | ((quint64)s[14] << 8) | s[15];
            quint32 rate = (quint32)(v >> 44);
            quint64 total = v & 0xFFFFFFFFFull;
            if (rate > 0 && total > 0) return (double)total / rate;
        }
        return -1;
    }
    // ---- MP3 ----
    int off = 0;
    if (hs >= 10 && head.startsWith("ID3")) {
        quint32 tagSize = ((quint32)(quint8)d[6] << 21) | ((quint32)(quint8)d[7] << 14)
                        | ((quint32)(quint8)d[8] << 7) | (quint8)d[9];
        off = 10 + (int)tagSize;
        if (hs >= off + 4 && head.mid(off, 4) == "3DI3") off += 4;
    }
    int sync = -1;
    for (int i = off; i + 3 < hs; i++) {
        if ((quint8)d[i] == 0xFF && (((quint8)d[i+1] & 0xE0) == 0xE0)) { sync = i; break; }
    }
    if (sync < 0) return -1;
    int ver = ((quint8)d[sync+1] >> 3) & 0x3;   // 3=MPEG1 2=MPEG2 0=MPEG2.5
    int layer = ((quint8)d[sync+1] >> 1) & 0x3; // 3=L1 2=L2 1=L3
    int brIdx = ((quint8)d[sync+2] >> 4) & 0xF;
    int srIdx = ((quint8)d[sync+2] >> 2) & 0x3;
    if (ver == 1 || layer == 0 || brIdx == 0 || brIdx == 15 || srIdx == 3) return -1;
    static const int kbrV1L3[] = {0,32,40,48,56,64,80,96,112,128,160,192,224,256,320,0};
    static const int kbrV2L3[] = {0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0};
    static const int ksrV1[] = {44100,48000,32000};
    static const int ksrV2[] = {22050,24000,16000};
    static const int ksrV25[] = {11025,12000,8000};
    int bitrate = (ver == 3) ? kbrV1L3[brIdx] : kbrV2L3[brIdx];
    int samplerate = (ver == 3) ? ksrV1[srIdx] : (ver == 2 ? ksrV2[srIdx] : ksrV25[srIdx]);
    if (bitrate <= 0 || samplerate <= 0) return -1;
    int frameLen = layer == 3 ? (144 * bitrate * 1000 / samplerate) : 0;
    // XING/Info VBR 头（总帧数 → 精确时长）
    for (int i = sync + 4; i + 12 <= hs && i < sync + 8192; i++) {
        if (qstrncmp(d + i, "Xing", 4) == 0 || qstrncmp(d + i, "Info", 4) == 0) {
            quint32 flags = (quint32)(quint8)d[i+4] | ((quint32)(quint8)d[i+5] << 8)
                          | ((quint32)(quint8)d[i+6] << 16) | ((quint32)(quint8)d[i+7] << 24);
            if ((flags & 1) && frameLen > 0) {
                quint32 frames = (quint32)(quint8)d[i+8] | ((quint32)(quint8)d[i+9] << 8)
                               | ((quint32)(quint8)d[i+10] << 16) | ((quint32)(quint8)d[i+11] << 24);
                if (frames > 0) return (double)(frames * frameLen) / samplerate;
            }
            break;
        }
    }
    // CBR 估算（文件大小 / 码率）
    qint64 fileSize = QFileInfo(path).size();
    if (fileSize > 0) return (double)fileSize * 8 / bitrate / 1000.0;
    return -1;
}

static double audioDurationSec(const QString& path) {
    {
        QMutexLocker lock(&g_durMutex);
        auto it = g_durCache.constFind(path);
        if (it != g_durCache.constEnd()) return it.value();
    }
    double d = audioDurationSecImpl(path);
    {
        QMutexLocker lock(&g_durMutex);
        g_durCache.insert(path, d);
    }
    return d;
}

// ---- 笔记本多媒体键全局捕获 ----
#ifdef Q_OS_WIN
#define MK_HOTKEY_PLAYPAUSE  0x0B31
#define MK_HOTKEY_NEXT       0x0B32
#define MK_HOTKEY_PREV       0x0B33
#define MK_HOTKEY_STOP       0x0B34

static MusicPlayerWidget* g_mediaKeyTarget = nullptr;
static HHOOK g_kbdHook = nullptr;

// 调试日志：默认关闭。排查媒体键问题时设环境变量 RESTREMINDER_MEDIAKEY_DEBUG=1 打开。
// 打开时写到系统临时目录，不写死任何机器上的绝对路径。
static bool mediaKeyDebugEnabled() {
    static const bool on = qEnvironmentVariableIsSet("RESTREMINDER_MEDIAKEY_DEBUG");
    return on;
}

static void mediaKeyLog(const QString& s) {
    if (!mediaKeyDebugEnabled())
        return;
    static QMutex m;
    QMutexLocker l(&m);
    QFile f(QDir(QDir::tempPath()).filePath(QStringLiteral("RestReminder_mediakey_dbg.txt")));
    if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        f.write((QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz ")) + s + QStringLiteral("\n")).toUtf8());
    }
}

static LRESULT CALLBACK MediaKeyHookProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN)) {
        KBDLLHOOKSTRUCT* kb = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam);
        if (!kb) return CallNextHookEx(nullptr, nCode, wParam, lParam);
        switch (kb->vkCode) {
        case VK_MEDIA_NEXT_TRACK:
            mediaKeyLog(QStringLiteral("HOOK next 0x%1").arg(kb->vkCode, 0, 16));
            if (g_mediaKeyTarget) QMetaObject::invokeMethod(g_mediaKeyTarget, "nextTrack", Qt::QueuedConnection);
            return 1;  // 吃掉事件，防止系统再发给其他程序
        case VK_MEDIA_PREV_TRACK:
            mediaKeyLog(QStringLiteral("HOOK prev 0x%1").arg(kb->vkCode, 0, 16));
            if (g_mediaKeyTarget) QMetaObject::invokeMethod(g_mediaKeyTarget, "previousTrack", Qt::QueuedConnection);
            return 1;
        case VK_MEDIA_STOP:
            mediaKeyLog(QStringLiteral("HOOK stop 0x%1").arg(kb->vkCode, 0, 16));
            if (g_mediaKeyTarget) QMetaObject::invokeMethod(g_mediaKeyTarget, "stopPlay", Qt::QueuedConnection);
            return 1;
        case VK_MEDIA_PLAY_PAUSE:
            mediaKeyLog(QStringLiteral("HOOK playpause 0x%1").arg(kb->vkCode, 0, 16));
            if (g_mediaKeyTarget) QMetaObject::invokeMethod(g_mediaKeyTarget, "playPause", Qt::QueuedConnection);
            return 1;
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}
#endif
#include <QStandardPaths>

// ---- 运行期数据目录 ----
// 统一放在用户配置目录（与密码库 vault.dat 同一处），
// 不写程序目录、不写开发机绝对路径，保证换机器/换用户都能正常工作。
static QString appDataDir() {
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dir.isEmpty())
        dir = QCoreApplication::applicationDirPath();
    QDir().mkpath(dir);
    return dir;
}

static QString playlistFilePath() {
    return QDir(appDataDir()).filePath(QStringLiteral("music_playlists.json"));
}

static QString recentFilePath() {
    return QDir(appDataDir()).filePath(QStringLiteral("music_recent.json"));
}

// 音乐整理用的外部识别引擎（可选组件）。默认取程序目录下的 MusicSorter，
// 也可以在设置项 sorterEngineDir 里指定。功能默认屏蔽，见下面的 kMusicSorterEnabled。
static QString sorterEngineDir() {
    QSettings settings(AppSettings::org(), AppSettings::app());
    QString dir = settings.value(QStringLiteral("sorterEngineDir")).toString().trimmed();
    if (dir.isEmpty() || !QDir(dir).exists())
        dir = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("MusicSorter"));
    return dir;
}

static QString sorterPythonPath() {
    return QDir(sorterEngineDir()).filePath(QStringLiteral("venv/Scripts/python.exe"));
}

static QString sorterScriptPath() {
    return QDir(sorterEngineDir()).filePath(QStringLiteral("tools/run_sorter.py"));
}

// ============================================================
// 音乐整理（歌手识别归类）功能开关
// 识别效果和可用性目前还没到能拿出去的程度，先屏蔽入口：
// 按钮不创建、不进布局、不连槽。实现代码（runMusicSorter 等）保留未删。
// 后续完善后把下面改成 true 即可恢复入口。
// ============================================================
static constexpr bool kMusicSorterEnabled = false;

// 删除文件走回收站：误删可从回收站还原，不做永久删除
#ifdef Q_OS_WIN
static bool moveFileToRecycleBin(const QString& path) {
    QFileInfo fi(path);
    if (!fi.exists())
        return false;
    // SHFileOperationW 的要求：反斜杠路径 + 以两个 \0 结尾的缓冲区
    std::wstring from = QDir::toNativeSeparators(fi.absoluteFilePath()).toStdWString();
    from.push_back(L'\0');

    SHFILEOPSTRUCTW op = {};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
    if (SHFileOperationW(&op) != 0)
        return false;
    return !QFileInfo::exists(path);
}
#endif

// ---- 播放器专属样式：藏青底 + 蓝色强调（和备份窗口侧栏、其余窗口同一个蓝）。
// 按钮 / 输入框 / 列表 / 滑块 / 菜单这些通用控件样式在 UiKit 的深色层里，和视频播放器共用 ----
static const QString kCoolStyle = QStringLiteral(R"(
QWidget#MusicPlayerWidget {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
        stop:0 #101a2b, stop:0.5 #16233a, stop:1 #0d1524);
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
    padding-left: 14px;
    letter-spacing: 3px;
}
QPushButton#winBtn, QPushButton#winBtnClose {
    background: transparent;
    color: #9fb0c8;
    border: none;
    border-radius: 6px;
    font-size: 14px;
    padding: 4px 12px;
}
QPushButton#winBtn:hover {
    background: #243553;
    color: #ffffff;
}
QPushButton#winBtnClose:hover {
    background: #d64545;
    color: #ffffff;
}
QLabel#playlistTitle, QLabel#folderTitle {
    color: #8494a8;
    font-size: 11px;
    font-weight: bold;
    padding: 2px 8px;
    letter-spacing: 2px;
}
QLabel#titleLabel {
    color: #ffffff;
    font-size: 15px;
    font-weight: bold;
    padding: 4px 10px;
}
QLabel#timeLabel {
    color: #9fb0c8;
    font-size: 12px;
}
QLabel#lyricLabel {
    color: #cfe0fd;
    font-size: 14px;
    padding: 2px 10px;
    background: rgba(16, 26, 43, 200);
    border-radius: 6px;
}
QLineEdit#searchEdit {
    background: #101a2b;
    border: 1px solid #2f4468;
    border-radius: 8px;
    color: #dbe4f0;
    padding: 4px 10px;
    selection-background-color: #2b6ef2;
}
QLineEdit#searchEdit:focus {
    border-color: #2b6ef2;
}
QPushButton#playPauseBtn {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
        stop:0 #2b6ef2, stop:1 #4d8bff);
    color: #ffffff;
    font-weight: bold;
    font-size: 14px;
    border: none;
    border-radius: 12px;
    padding: 6px 20px;
}
QPushButton#playPauseBtn:hover {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
        stop:0 #1f5fdb, stop:1 #3d7cf5);
}
QPushButton#playPauseBtn:pressed {
    background: #1a55c8;
}
QPushButton#addPlaylistBtn {
    background: transparent;
    color: #7fb0ff;
    border: 1px dashed #3d5a8f;
    border-radius: 8px;
    padding: 4px;
}
QPushButton#addPlaylistBtn:hover {
    background: rgba(43, 110, 242, 40);
    border-color: #2b6ef2;
}
)");

MusicPlayerWidget::MusicPlayerWidget(QWidget* parent)
    : QWidget(parent), player(new QMediaPlayer(this)), playlist(new QMediaPlaylist(this)) {

    setObjectName(QStringLiteral("MusicPlayerWidget"));
    setWindowTitle(QStringLiteral("音乐播放器"));
    setWindowFlags(Qt::FramelessWindowHint | Qt::Window);
    Ui::applyDark(this, kCoolStyle);

#ifdef Q_OS_WIN
    g_mediaKeyTarget = this;

    // 优先用 RegisterHotKey 注册系统级媒体键：不介入键盘输入流，杀软不会当成键盘记录器。
    HWND hwnd = (HWND)winId();
    bool r1 = RegisterHotKey(hwnd, MK_HOTKEY_PLAYPAUSE, 0, VK_MEDIA_PLAY_PAUSE);
    bool r2 = RegisterHotKey(hwnd, MK_HOTKEY_NEXT, 0, VK_MEDIA_NEXT_TRACK);
    bool r3 = RegisterHotKey(hwnd, MK_HOTKEY_PREV, 0, VK_MEDIA_PREV_TRACK);
    bool r4 = RegisterHotKey(hwnd, MK_HOTKEY_STOP, 0, VK_MEDIA_STOP);
    mediaKeyLog(QStringLiteral("hotkey reg pp=%1 next=%2 prev=%3 stop=%4")
        .arg(r1).arg(r2).arg(r3).arg(r4));

    // 只有当某个媒体键被别的程序占用（注册失败）时，才退回全局低级键盘钩子。
    // 全局键盘钩子是杀软误报的主要诱因，能不用就不用。
    // 确实需要强制接管时，设环境变量 RESTREMINDER_FORCE_KEYHOOK=1。
    const bool needHook = !(r1 && r2 && r3 && r4)
        || qEnvironmentVariableIsSet("RESTREMINDER_FORCE_KEYHOOK");
    if (needHook && !g_kbdHook) {
        g_kbdHook = SetWindowsHookExW(WH_KEYBOARD_LL, MediaKeyHookProc,
            GetModuleHandleW(nullptr), 0);
        mediaKeyLog(QStringLiteral("hook install ret=%1").arg((qulonglong)g_kbdHook));
    }
#endif

    player->setPlaylist(playlist);
    // 播放模式持久化：启动时恢复上次选择的模式（顺序/循环/单曲循环/随机）
    {
        QSettings settings(AppSettings::org(), AppSettings::app());
        int savedMode = settings.value("playbackMode", (int)QMediaPlaylist::Loop).toInt();
        if (savedMode >= (int)QMediaPlaylist::CurrentItemOnce && savedMode <= (int)QMediaPlaylist::Random) {
            playlist->setPlaybackMode(static_cast<QMediaPlaylist::PlaybackMode>(savedMode));
        }
        else {
            playlist->setPlaybackMode(QMediaPlaylist::Loop);
        }
    }

    // ---- 自绘标题栏 ----
    titleBar = new QWidget(this);
    titleBar->setObjectName(QStringLiteral("titleBar"));
    titleBar->setFixedHeight(34);
    titleBarLabel = new QLabel(QStringLiteral("音乐播放器"), titleBar);
    titleBarLabel->setObjectName(QStringLiteral("titleBarLabel"));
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
    titleLayout->addStretch(1);
    titleLayout->addWidget(minBtn);
    titleLayout->addWidget(closeBtn);

    connect(minBtn, &QPushButton::clicked, this, &QWidget::showMinimized);
    connect(closeBtn, &QPushButton::clicked, this, [this]() { close(); });

    // ---- controls ----
    // 播放器按钮一律只放图标，说明放 tooltip；播放/暂停、静音、播放模式的图标随状态换
    const QColor iconClr(0xdb, 0xe4, 0xf0);
    playPauseBtn = new QPushButton(this);
    playPauseBtn->setObjectName(QStringLiteral("playPauseBtn"));
    setPlayPauseUi(false);
    stopBtn = new QPushButton(this);
    stopBtn->setIcon(Ui::icon(QStringLiteral("stop"), iconClr));
    stopBtn->setToolTip(QStringLiteral("停止"));
    prevBtn = new QPushButton(this);
    prevBtn->setIcon(Ui::icon(QStringLiteral("prev"), iconClr));
    prevBtn->setToolTip(QStringLiteral("上一曲"));
    nextBtn = new QPushButton(this);
    nextBtn->setIcon(Ui::icon(QStringLiteral("next"), iconClr));
    nextBtn->setToolTip(QStringLiteral("下一曲"));
    modeBtn = new QPushButton(this);
    modeBtn->setToolTip(QStringLiteral("点击切换播放模式"));
    folderBtn = new QPushButton(this);
    folderBtn->setIcon(Ui::icon(QStringLiteral("folder"), iconClr));
    folderBtn->setToolTip(QStringLiteral("选择音乐目录"));
    // 音乐整理入口按 kMusicSorterEnabled 开关；关闭时不创建按钮
    sorterBtn = nullptr;
    if (kMusicSorterEnabled) {
        sorterBtn = new QPushButton(this);
        sorterBtn->setIcon(Ui::icon(QStringLiteral("music"), iconClr));
        sorterBtn->setToolTip(QStringLiteral("整理音乐：扫描音乐库散曲，按歌手自动归类（调用本地 Python 识别引擎）"));
        sorterBtn->setFixedWidth(34);
    }
    refreshBtn = new QPushButton(this);
    refreshBtn->setIcon(Ui::icon(QStringLiteral("refresh"), iconClr));
    refreshBtn->setToolTip(QStringLiteral("重新扫描当前文件夹，加载新增的音乐文件"));
    refreshBtn->setFixedWidth(34);
    muteBtn = new QPushButton(this);
    muteBtn->setCheckable(true);
    updateMuteBtnUi();
    addPlaylistBtn = new QPushButton(this);
    addPlaylistBtn->setObjectName(QStringLiteral("addPlaylistBtn"));
    addPlaylistBtn->setIcon(Ui::icon(QStringLiteral("list-plus"), QColor(0x7f, 0xb0, 0xff)));
    addPlaylistBtn->setToolTip(QStringLiteral("新建播放列表"));

    titleLabel = new QLabel(QStringLiteral("当前曲目"), this);
    titleLabel->setObjectName(QStringLiteral("titleLabel"));
    timeLabel = new QLabel(QStringLiteral("00:00 / 00:00"), this);
    timeLabel->setObjectName(QStringLiteral("timeLabel"));
    coverLabel = new QLabel(this);
    coverLabel->setFixedSize(48, 48);
    lyricLabel = new QLabel(QStringLiteral(""), this);
    lyricLabel->setObjectName(QStringLiteral("lyricLabel"));
    lyricLabel->setAlignment(Qt::AlignCenter);
    lyricLabel->setMaximumHeight(30);
    lyricLabel->hide();

    positionSlider = new QSlider(Qt::Horizontal, this);
    positionSlider->setRange(0, 0);

    volumeSlider = new QSlider(Qt::Horizontal, this);
    volumeSlider->setRange(0, 100);

    searchEdit = new QLineEdit(this);
    searchEdit->setObjectName(QStringLiteral("searchEdit"));
    searchEdit->setPlaceholderText(QStringLiteral("搜索歌名 / 歌手..."));

    playlistView = new QListWidget(this);
    playlistListView = new QListWidget(this);
    folderView = new QListWidget(this);
    playlistTitle = new QLabel(QStringLiteral("播放列表"), this);
    playlistTitle->setObjectName(QStringLiteral("playlistTitle"));
    folderTitle = new QLabel(QStringLiteral("文件夹"), this);
    folderTitle->setObjectName(QStringLiteral("folderTitle"));

    const int kLeftW = 170;
    playlistListView->setFixedWidth(kLeftW);
    folderView->setFixedWidth(kLeftW);
    playlistListView->setMinimumHeight(80);
    folderView->setMinimumHeight(100);

    // ---- left layout: playlists + folder browser ----
    QWidget* leftBox = new QWidget(this);
    QVBoxLayout* leftLayout = new QVBoxLayout(leftBox);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(2);
    leftLayout->addWidget(playlistTitle);
    leftLayout->addWidget(playlistListView, 1);
    leftLayout->addWidget(addPlaylistBtn);
    leftLayout->addWidget(folderTitle);
    leftLayout->addWidget(folderView, 1);

    // ---- right layout ----
    QVBoxLayout* rightLayout = new QVBoxLayout;
    QHBoxLayout* titleRow = new QHBoxLayout;
    titleRow->addWidget(coverLabel);
    titleRow->addWidget(titleLabel, 1);
    rightLayout->addLayout(titleRow);
    rightLayout->addWidget(searchEdit);
    rightLayout->addWidget(playlistView, 1);
    rightLayout->addWidget(lyricLabel);

    QHBoxLayout* posLayout = new QHBoxLayout;
    posLayout->addWidget(positionSlider);
    posLayout->addWidget(timeLabel);
    rightLayout->addLayout(posLayout);

    QHBoxLayout* btnLayout = new QHBoxLayout;
    btnLayout->addWidget(prevBtn);
    btnLayout->addWidget(playPauseBtn);
    btnLayout->addWidget(nextBtn);
    btnLayout->addWidget(stopBtn);
    btnLayout->addWidget(modeBtn);
    btnLayout->addStretch(1);
    rightLayout->addLayout(btnLayout);

    QHBoxLayout* volLayout = new QHBoxLayout;
    volLayout->addWidget(volumeSlider);
    volLayout->addStretch(1);
    volLayout->addWidget(muteBtn);
    volLayout->addWidget(folderBtn);
    volLayout->addWidget(refreshBtn);
    if (kMusicSorterEnabled)
        volLayout->addWidget(sorterBtn);
    rightLayout->addLayout(volLayout);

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
    setMinimumSize(920, 600);
    resize(1125, 775);
    setAcceptDrops(true);

    playlistView->setContextMenuPolicy(Qt::CustomContextMenu);
    playlistListView->setContextMenuPolicy(Qt::CustomContextMenu);
    folderView->setContextMenuPolicy(Qt::CustomContextMenu);
    folderView->setEditTriggers(QAbstractItemView::NoEditTriggers);

    // ---- connections ----
    connect(playPauseBtn, &QPushButton::clicked, this, &MusicPlayerWidget::playPause);
    connect(stopBtn, &QPushButton::clicked, this, &MusicPlayerWidget::stopPlay);
    connect(prevBtn, &QPushButton::clicked, this, &MusicPlayerWidget::previousTrack);
    connect(nextBtn, &QPushButton::clicked, this, &MusicPlayerWidget::nextTrack);
    connect(modeBtn, &QPushButton::clicked, this, &MusicPlayerWidget::togglePlaybackMode);
    connect(folderBtn, &QPushButton::clicked, this, &MusicPlayerWidget::changeFolder);
    if (kMusicSorterEnabled)
        connect(sorterBtn, &QPushButton::clicked, this, &MusicPlayerWidget::runMusicSorter);
    connect(refreshBtn, &QPushButton::clicked, this, [this]() { refreshFolderMusic(folderNavPath); });
    connect(muteBtn, &QPushButton::clicked, this, &MusicPlayerWidget::toggleMute);
    connect(addPlaylistBtn, &QPushButton::clicked, this, [this]() {
        bool ok = false;
        QString name = QInputDialog::getText(this, QStringLiteral("新建播放列表"),
            QStringLiteral("播放列表名称："), QLineEdit::Normal, QString(), &ok);
        if (ok && !name.trimmed().isEmpty()) {
            name = name.trimmed();
            if (!customPlaylists.contains(name)) {
                customPlaylists.insert(name, QStringList());
                saveCustomPlaylists();
                rebuildPlaylistListView();
                playlistListView->setCurrentRow(playlistListView->count() - 1);
                onPlaylistListChanged(playlistListView->count() - 1);
            }
        }
    });
    connect(volumeSlider, &QSlider::valueChanged, this, &MusicPlayerWidget::updateVolume);
    connect(positionSlider, &QSlider::sliderMoved, player, &QMediaPlayer::setPosition);
    connect(playlistView, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        playSelected(playlistView->row(item));
    });
    connect(playlistListView, &QListWidget::currentRowChanged, this, &MusicPlayerWidget::onPlaylistListChanged);
    connect(folderView, &QListWidget::currentRowChanged, this, &MusicPlayerWidget::onFolderViewChanged);
    connect(folderView, &QListWidget::itemDoubleClicked, this, &MusicPlayerWidget::onFolderDoubleClicked);
    connect(playlistView, &QListWidget::customContextMenuRequested, this, &MusicPlayerWidget::showContextMenu);
    connect(playlistListView, &QListWidget::customContextMenuRequested, this, &MusicPlayerWidget::showPlaylistMenu);
    connect(folderView, &QListWidget::customContextMenuRequested, this, &MusicPlayerWidget::showFolderMenu);
    connect(searchEdit, &QLineEdit::textChanged, this, &MusicPlayerWidget::onSearchChanged);
    connect(playlistView->model(), &QAbstractItemModel::rowsMoved,
        this, &MusicPlayerWidget::onRowsMoved);

    // F2 重命名当前选中歌曲（任何控件焦点下均生效）
    QShortcut* f2Shortcut = new QShortcut(QKeySequence(Qt::Key_F2), this);
    f2Shortcut->setContext(Qt::WindowShortcut);
    connect(f2Shortcut, &QShortcut::activated, this, &MusicPlayerWidget::renameCurrentSelected);

    connect(player, &QMediaPlayer::currentMediaChanged, this, &MusicPlayerWidget::updateTitle);
    connect(player, &QMediaPlayer::positionChanged, this, &MusicPlayerWidget::updatePosition);
    connect(player, &QMediaPlayer::durationChanged, this, &MusicPlayerWidget::updateDuration);
    connect(player, static_cast<void (QMediaPlayer::*)(QMediaPlayer::Error)>(&QMediaPlayer::error),
        this, &MusicPlayerWidget::onMediaError);
    connect(player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus st) {
        if (st == QMediaPlayer::LoadedMedia || st == QMediaPlayer::BufferedMedia
            || st == QMediaPlayer::EndOfMedia) {
            QTimer::singleShot(300, this, [this]() { updateTitle(); });
        }
    });
    // 播放时后台静默刷新一次扫描缓存：下次启动直接加载最新文件列表
    connect(player, &QMediaPlayer::stateChanged, this, [this](QMediaPlayer::State st) {
        if (st == QMediaPlayer::PlayingState && !backgroundRefreshed
            && !loadedRootPath.isEmpty() && !scanThread) {
            startBackgroundRefresh();
        }
    });

    lyricTimer = new QTimer(this);
    lyricTimer->setInterval(500);
    connect(lyricTimer, &QTimer::timeout, this, &MusicPlayerWidget::onLyricTick);

    // ---- init ----
    loadCustomPlaylists();
    loadRecent();
    rebuildPlaylistListView();
    loadMusicFromSettings();
    folderNavPath = loadedRootPath;
    rebuildFolderView();
    loadVolumeFromSettings();
    updateModeButton();
    // 优先加载上次扫描结果缓存（秒开）；无缓存才后台全量扫描
    if (!tryLoadScanCache()) {
        titleLabel->setText(QStringLiteral("正在扫描音乐库…"));
        startMusicScan();
    }

    // 窗口位置/大小记忆
    QSettings settings(AppSettings::org(), AppSettings::app());
    QByteArray geo = settings.value("musicWinGeo").toByteArray();
    if (!geo.isEmpty()) {
        restoreGeometry(geo);
        if (width() < 900 || height() < 580) {
            resize(qMax(width(), 1125), qMax(height(), 775));
        }
        geomRestored = true;
    }
    else {
        QScreen* screen = QGuiApplication::primaryScreen();
        if (screen) {
            QRect scr = screen->availableGeometry();
            move(scr.center() - rect().center());
        }
    }
    Ui::keepOnScreen(this);
}

MusicPlayerWidget::~MusicPlayerWidget() {
    // 等后台扫描线程结束（run 返回即退出，不依赖主线程事件循环，不会死锁）
    if (scanThread && scanThread->isRunning()) {
        scanThread->wait(3000);
    }
    if (folderScanThread && folderScanThread->isRunning()) {
        folderScanThread->wait(3000);
    }
#ifdef Q_OS_WIN
    if (g_kbdHook) {
        UnhookWindowsHookEx(g_kbdHook);
        g_kbdHook = nullptr;
    }
    HWND hwnd = (HWND)winId();
    UnregisterHotKey(hwnd, MK_HOTKEY_PLAYPAUSE);
    UnregisterHotKey(hwnd, MK_HOTKEY_NEXT);
    UnregisterHotKey(hwnd, MK_HOTKEY_PREV);
    UnregisterHotKey(hwnd, MK_HOTKEY_STOP);
    if (g_mediaKeyTarget == this) g_mediaKeyTarget = nullptr;
#endif
}

#ifdef Q_OS_WIN
bool MusicPlayerWidget::nativeEvent(const QByteArray& eventType, void* message, long* result) {
    Q_UNUSED(eventType);
    MSG* msg = static_cast<MSG*>(message);
    if (msg && msg->message == WM_HOTKEY) {
        int hotId = (int)msg->wParam;
        mediaKeyLog(QStringLiteral("HOTKEY id=%1").arg(hotId));
        switch (hotId) {
        case MK_HOTKEY_PLAYPAUSE: playPause(); break;
        case MK_HOTKEY_NEXT: nextTrack(); break;
        case MK_HOTKEY_PREV: previousTrack(); break;
        case MK_HOTKEY_STOP: stopPlay(); break;
        default: break;
        }
        *result = 1;
        return true;
    }
    if (msg && msg->message == WM_APPCOMMAND) {
        DWORD cmd = GET_APPCOMMAND_LPARAM(msg->lParam);
        mediaKeyLog(QStringLiteral("APPCMD cmd=%1").arg(cmd));
        switch (cmd) {
        case APPCOMMAND_MEDIA_NEXTTRACK:
            nextTrack();
            *result = 1;
            return true;
        case APPCOMMAND_MEDIA_PREVIOUSTRACK:
            previousTrack();
            *result = 1;
            return true;
        case APPCOMMAND_MEDIA_STOP:
            stopPlay();
            *result = 1;
            return true;
        case APPCOMMAND_MEDIA_PLAY_PAUSE:
            playPause();
            *result = 1;
            return true;
        default:
            break;
        }
    }
    return QWidget::nativeEvent(eventType, message, result);
}
#endif

static bool audioSuffixOk(const QString& suffix) {
    return suffix == "mp3" || suffix == "wav" || suffix == "flac" || suffix == "ogg"
        || suffix == "aac" || suffix == "m4a" || suffix == "wma"
        || suffix == "ape" || suffix == "mpga" || suffix == "opus" || suffix == "amr";
}

bool MusicPlayerWidget::isAudioFile(const QString& suffix) const {
    return audioSuffixOk(suffix);
}

// ---- 递归收集音乐文件（深度上限 2 层，与原有逻辑一致；顺带解析并缓存时长）----
static QStringList scanMusicDirImpl(const QString& path, bool recursive, int depth, int* shortCnt) {
    if (depth > 2) return QStringList();
    QStringList out;
    QDir dir(path);
    QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo& entry : entries) {
        if (entry.isDir()) {
            if (recursive) out += scanMusicDirImpl(entry.absoluteFilePath(), true, depth + 1, shortCnt);
        }
        else if (entry.isFile()) {
            if (audioSuffixOk(entry.suffix().toLower())) {
                double dur = audioDurationSec(entry.absoluteFilePath());
                if (dur > 0 && dur <= 30.0) {
                    (*shortCnt)++;
                    continue;
                }
                out.append(entry.absoluteFilePath());
            }
        }
    }
    return out;
}

static QStringList scanMusicDir(const QString& root, int* shortCnt) {
    return scanMusicDirImpl(root, true, 0, shortCnt);
}

// ---- 扫描结果持久化缓存：启动直接加载上次扫描结果，避免每次全库重扫 ----
static QString scanCachePath() {
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (dir.isEmpty()) dir = QDir::homePath() + QStringLiteral("/.restreminder");
    QDir().mkpath(dir);
    return dir + QStringLiteral("/music_scan_cache.json");
}

// 读缓存：root 匹配则视为有效。成功时把时长一并填入 g_durCache（列表展示不再解析文件头）
static bool loadScanCache(const QString& root, QStringList* outPaths) {
    QFile f(scanCachePath());
    if (!f.open(QIODevice::ReadOnly)) return false;
    QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    f.close();
    if (!doc.isObject()) return false;
    QJsonObject obj = doc.object();
    if (obj.value(QStringLiteral("root")).toString() != root) return false;
    QJsonArray arr = obj.value(QStringLiteral("entries")).toArray();
    QStringList paths;
    paths.reserve(arr.size());
    {
        QMutexLocker lock(&g_durMutex);
        for (const QJsonValue& v : arr) {
            QJsonObject e = v.toObject();
            QString p = e.value(QStringLiteral("p")).toString();
            if (p.isEmpty()) continue;
            g_durCache.insert(p, e.value(QStringLiteral("d")).toDouble(-1));
            paths.append(p);
        }
    }
    *outPaths = paths;
    return true;
}

static void saveScanCache(const QString& root, const QStringList& paths) {
    QJsonObject obj;
    obj.insert(QStringLiteral("root"), root);
    QJsonArray arr;
    {
        QMutexLocker lock(&g_durMutex);
        for (const QString& p : paths) {
            QJsonObject e;
            e.insert(QStringLiteral("p"), p);
            e.insert(QStringLiteral("d"), g_durCache.value(p, -1));
            arr.append(e);
        }
    }
    obj.insert(QStringLiteral("entries"), arr);
    QFile f(scanCachePath());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
        f.close();
    }
}

// 后台扫描线程：run 返回即结束（不依赖事件循环），结果存成员供主线程读取
class ScanThread : public QThread {
public:
    explicit ScanThread(const QString& root) : m_root(root) {}
    const QStringList& result() const { return m_paths; }
    int shortCount() const { return m_short; }
protected:
    void run() override {
        m_short = 0;
        m_paths = scanMusicDir(m_root, &m_short);
    }
private:
    QString m_root;
    QStringList m_paths;
    int m_short = 0;
};

// 乱码文件名修复：GBK 字节被 latin-1 误解码时还原
// 乱码文本修复：GBK 字节被 UTF-8/latin-1 误解码时还原为中文
QString MusicPlayerWidget::fixGarbledText(const QString& text) const {
    if (text.isEmpty()) return text;
    bool hasCn = false;
    bool hasNonAscii = false;
    for (QChar c : text) {
        if (c.unicode() >= 0x4e00 && c.unicode() <= 0x9fff) { hasCn = true; break; }
    }
    if (hasCn) return text;  // 已含中文，正常
    for (QChar c : text) {
        if (c.unicode() > 127) { hasNonAscii = true; break; }
    }
    if (!hasNonAscii) return text;  // 纯 ASCII（如英文歌名），正常
    // 含非 ASCII 但无中文：尝试 latin1 字节 -> GBK 还原
    QByteArray raw = text.toLatin1();
    if (raw.isEmpty() || raw.length() != text.length()) return text;
    QTextCodec* gbk = QTextCodec::codecForName("GBK");
    if (!gbk) return text;
    QString fixed = gbk->toUnicode(raw);
    int cn = 0;
    for (QChar c : fixed) {
        if (c.unicode() >= 0x4e00 && c.unicode() <= 0x9fff) cn++;
    }
    if (cn >= 2 && cn * 2 >= fixed.length()) return fixed;
    // 还原失败则尝试 UTF-8
    QByteArray rawUtf = text.toUtf8();
    if (!rawUtf.isEmpty()) {
        QTextCodec* utf8 = QTextCodec::codecForName("UTF-8");
        if (utf8) {
            QString fixedUtf = utf8->toUnicode(rawUtf);
            int cn2 = 0;
            for (QChar c : fixedUtf) {
                if (c.unicode() >= 0x4e00 && c.unicode() <= 0x9fff) cn2++;
            }
            if (cn2 >= 2 && cn2 * 2 >= fixedUtf.length()) return fixedUtf;
        }
    }
    return text;
}

QString MusicPlayerWidget::displayName(const QString& path) const {
    QString name = QFileInfo(path).fileName();
    if (name.isEmpty()) return name;
    // 快速路径：纯 ASCII 文件名直接返回（跳过 GBK 解码尝试）
    bool pureAscii = true;
    for (QChar c : name) {
        if (c.unicode() > 127) { pureAscii = false; break; }
    }
    if (pureAscii) return name;
    bool hasCn = false;
    for (QChar c : name) {
        if (c.unicode() >= 0x4e00 && c.unicode() <= 0x9fff) { hasCn = true; break; }
    }
    if (hasCn) return name;
    QByteArray raw = name.toLatin1();
    if (raw.isEmpty() || raw.length() != name.length()) return name;
    QTextCodec* gbk = QTextCodec::codecForName("GBK");
    if (!gbk) return name;
    QString fixed = gbk->toUnicode(raw);
    int cn = 0;
    for (QChar c : fixed) {
        if (c.unicode() >= 0x4e00 && c.unicode() <= 0x9fff) cn++;
    }
    if (cn >= 2 && cn * 2 >= fixed.length()) return fixed;
    return name;
}

QStringList MusicPlayerWidget::filterPaths(const QStringList& paths, const QString& key) const {
    if (key.isEmpty()) return paths;
    QStringList out;
    for (const QString& p : paths) {
        if (displayName(p).contains(key, Qt::CaseInsensitive)
            || QFileInfo(p).fileName().contains(key, Qt::CaseInsensitive)) {
            out.append(p);
        }
    }
    return out;
}

void MusicPlayerWidget::loadCustomPlaylists() {
    QFile f(playlistFilePath());
    if (!f.open(QIODevice::ReadOnly)) return;
    QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    f.close();
    if (!doc.isObject()) return;
    QJsonObject obj = doc.object();
    for (auto it = obj.begin(); it != obj.end(); ++it) {
        QStringList paths;
        QJsonArray arr = it.value().toArray();
        for (const QJsonValue& v : arr) {
            QString p = v.toString();
            if (QFileInfo::exists(p)) paths.append(p);
        }
        customPlaylists.insert(it.key(), paths);
    }
}

void MusicPlayerWidget::saveCustomPlaylists() {
    QJsonObject obj;
    for (auto it = customPlaylists.begin(); it != customPlaylists.end(); ++it) {
        QJsonArray arr;
        for (const QString& p : it.value()) arr.append(p);
        obj.insert(it.key(), arr);
    }
    QFile f(playlistFilePath());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    f.close();
}

void MusicPlayerWidget::loadRecent() {
    QFile f(recentFilePath());
    if (!f.open(QIODevice::ReadOnly)) return;
    QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    f.close();
    if (doc.isArray()) {
        QJsonArray arr = doc.array();
        for (const QJsonValue& v : arr) {
            QString p = v.toString();
            if (QFileInfo::exists(p)) recentList.append(p);
        }
    }
}

void MusicPlayerWidget::saveRecent() {
    QJsonArray arr;
    for (const QString& p : recentList) arr.append(p);
    QFile f(recentFilePath());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    f.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    f.close();
}

void MusicPlayerWidget::recordRecent(const QString& path) {
    if (path.isEmpty() || !QFileInfo::exists(path)) return;
    recentList.removeAll(path);
    recentList.prepend(path);
    if (recentList.size() > 50) recentList = recentList.mid(0, 50);
    // 限流写盘：3 秒内不重复保存（连续切歌时避免频繁磁盘 IO）
    qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - lastRecentSave > 3000) {
        lastRecentSave = now;
        saveRecent();
    }
}

void MusicPlayerWidget::loadMusicFromSettings() {
    QSettings settings(AppSettings::org(), AppSettings::app());
    QString lastDir = settings.value("lastMusicDir").toString();
    QString baseDir;
    if (!lastDir.isEmpty() && QDir(lastDir).exists()) {
        baseDir = lastDir;
    }
    else {
        baseDir = settings.value("musicPath").toString();
    }
    restoreTrackPath = settings.value("lastTrack").toString();
    restorePosition = settings.value("lastPosition", 0).toLongLong();
    restorePlay = settings.value("lastWasPlaying", false).toBool();

    loadedRootPath = baseDir;
    currentView = QStringLiteral("all");
    // 全库扫描与时长解析已移到后台线程（startMusicScan），窗口先显示、列表后填充
}

QStringList MusicPlayerWidget::collectMusicFromDir(const QString& path, bool recursive) const {
    int shortCnt = 0;
    QStringList out = scanMusicDirImpl(path, recursive, 0, &shortCnt);
    m_shortFiltered.fetch_add(shortCnt, std::memory_order_relaxed);
    return out;
}

void MusicPlayerWidget::startMusicScan() {
    if (scanThread) return;
    scanMode = 0;  // 启动全量扫描：完成后填充 UI 并写缓存
    if (loadedRootPath.isEmpty() || !QDir(loadedRootPath).exists()) {
        onScanFinished();  // 无音乐目录：直接完成（空列表）
        return;
    }
    ScanThread* th = new ScanThread(loadedRootPath);
    scanThread = th;
    connect(th, &QThread::finished, this, &MusicPlayerWidget::onScanFinished);
    th->start();
}

// 播放时后台静默刷新：只更新扫描缓存（下次启动直接加载最新列表），不打扰当前播放
void MusicPlayerWidget::startBackgroundRefresh() {
    if (scanThread || backgroundRefreshed) return;
    if (loadedRootPath.isEmpty() || !QDir(loadedRootPath).exists()) return;
    scanMode = 1;
    ScanThread* th = new ScanThread(loadedRootPath);
    scanThread = th;
    connect(th, &QThread::finished, this, &MusicPlayerWidget::onScanFinished);
    th->start();
}

void MusicPlayerWidget::onScanFinished() {
    QStringList paths;
    int shortCnt = 0;
    if (scanThread) {
        ScanThread* th = static_cast<ScanThread*>(scanThread);
        paths = th->result();
        shortCnt = th->shortCount();
        th->deleteLater();  // 线程已结束（finished 已发射），安全回收
        scanThread = nullptr;
    }
    m_shortFiltered.store(shortCnt, std::memory_order_relaxed);
    if (scanMode == 1) {
        // 后台刷新模式：仅写缓存供下次启动使用，不重建播放列表（避免中断播放）
        backgroundRefreshed = true;
        saveScanCache(loadedRootPath, paths);
        return;
    }
    scanMode = 0;
    currentView = QStringLiteral("all");
    playPaths(paths, -1);
    updateTitle();       // 清除“正在扫描音乐库…”占位
    restorePlayState();  // 恢复上次曲目/位置（列表就绪后才能恢复）
    saveScanCache(loadedRootPath, paths);  // 缓存本次扫描结果，下次启动免扫描
    // 托盘先点了“播放音乐”但当时列表还没就绪：现在开始播放
    if (trayPlayPending) {
        trayPlayPending = false;
        if (playlist->currentIndex() < 0) playlist->setCurrentIndex(0);
        player->play();
        setPlayPauseUi(true);
    }
}

// 启动时加载上次扫描结果缓存；返回 true 表示缓存可用（秒开）
bool MusicPlayerWidget::tryLoadScanCache() {
    if (loadedRootPath.isEmpty()) return false;
    QStringList paths;
    if (!loadScanCache(loadedRootPath, &paths)) return false;
    currentView = QStringLiteral("all");
    playPaths(paths, -1);
    updateTitle();
    restorePlayState();
    return true;
}

// 手动刷新某个文件夹：后台重新扫描，扫完更新播放列表并保持当前曲目不从头播放
void MusicPlayerWidget::refreshFolderMusic(const QString& path) {
    if (path.isEmpty() || !QDir(path).exists()) return;
    QString curPath;
    int ci = playlist->currentIndex();
    if (ci >= 0 && ci < currentPaths.size()) curPath = currentPaths.at(ci);
    qint64 pos = player->position();
    bool wasPlaying = (player->state() == QMediaPlayer::PlayingState);
    requestFolderScan(path, 1, curPath, pos, wasPlaying);
}

void MusicPlayerWidget::requestFolderScan(const QString& path, int kind, const QString& keepTrack,
                                          qint64 keepPos, bool keepPlaying) {
    if (path.isEmpty() || !QDir(path).exists()) return;
    if (folderScanThread) {
        // 上一次还没扫完：只记最后一次请求，当前这次完成后再扫
        pendingFolderScanPath = path;
        pendingFolderScanKind = kind;
        pendingFolderScanKeepTrack = keepTrack;
        pendingFolderScanKeepPos = keepPos;
        pendingFolderScanKeepPlaying = keepPlaying;
        return;
    }
    ScanThread* th = new ScanThread(path);
    folderScanThread = th;
    folderScanKind = kind;
    folderScanPath = path;
    folderScanKeepTrack = keepTrack;
    folderScanKeepPos = keepPos;
    folderScanKeepPlaying = keepPlaying;
    connect(th, &QThread::finished, this, &MusicPlayerWidget::onFolderScanFinished);
    th->start();
}

void MusicPlayerWidget::onFolderScanFinished() {
    QStringList files;
    if (folderScanThread) {
        ScanThread* th = static_cast<ScanThread*>(folderScanThread);
        files = th->result();
        m_shortFiltered.fetch_add(th->shortCount(), std::memory_order_relaxed);
        th->deleteLater();
        folderScanThread = nullptr;
    }
    const int kind = folderScanKind;
    const QString path = folderScanPath;
    const QString keepTrack = folderScanKeepTrack;
    const qint64 keepPos = folderScanKeepPos;
    const bool keepPlaying = folderScanKeepPlaying;

    if (kind == 0) {
        // 左侧文件夹面板选中目录 / 双击进入文件夹：换成这个目录的曲目
        currentView = path;
        playPaths(files, -1);
        applyDragMode();
    }
    else if (kind == 1) {
        // 刷新：当前曲目还在就接着放、接着进度
        currentView = path;
        playPaths(files, -1);
        if (!keepTrack.isEmpty() && files.contains(keepTrack)) {
            playlist->setCurrentIndex(files.indexOf(keepTrack));
            if (keepPlaying) {
                player->play();
                player->setPosition(keepPos);
            }
        }
    }
    else if (kind == 2) {
        // 更换音乐文件夹：整库换成新目录
        playPaths(files, -1);
        rebuildFolderView();
        applyDragMode();
        if (!currentPaths.isEmpty())
            playlist->setCurrentIndex(0);
        updateTitle();
    }

    if (!pendingFolderScanPath.isEmpty()) {
        const QString p = pendingFolderScanPath;
        const int k = pendingFolderScanKind;
        const QString kt = pendingFolderScanKeepTrack;
        const qint64 kp = pendingFolderScanKeepPos;
        const bool play = pendingFolderScanKeepPlaying;
        pendingFolderScanPath.clear();
        requestFolderScan(p, k, kt, kp, play);
    }
}

void MusicPlayerWidget::playPaths(const QStringList& paths, int startIdx) {
    currentPaths = paths;
    QList<QMediaContent> mediaList;
    mediaList.reserve(paths.size());
    for (const QString& p : paths) {
        mediaList.append(QUrl::fromLocalFile(p));
    }
    playlist->clear();
    playlist->addMedia(mediaList);
    refreshPlaylistView(currentPaths);
    lastPlaylistRow = -1;
    if (!paths.isEmpty()) {
        int idx = startIdx >= 0 ? startIdx : 0;
        playlist->setCurrentIndex(idx);
    }
}

void MusicPlayerWidget::refreshPlaylistView(const QStringList& paths) {
    playlistView->setUpdatesEnabled(false);
    playlistView->clear();
    lastPlaylistRow = -1;
    QString key = searchEdit ? searchEdit->text().trimmed() : QString();
    QStringList shown = filterPaths(paths, key);
    // filterPaths 保序输出（只过滤不重排），用递增游标替代 indexOf，避免 O(n²) 全量查找
    int realIdx = 0;
    for (int i = 0; i < shown.size(); ++i) {
        while (realIdx < paths.size() && paths.at(realIdx) != shown[i]) ++realIdx;
        if (realIdx >= paths.size()) break;
        QString meta = fileMetaLine(shown[i]);
        QListWidgetItem* item = new QListWidgetItem(
            meta.isEmpty() ? displayName(shown[i])
                           : (displayName(shown[i]) + QLatin1Char('\n') + meta),
            playlistView);
        item->setData(Qt::UserRole, realIdx);
        item->setData(Qt::UserRole + 2, meta);
        item->setToolTip(shown[i] + (meta.isEmpty() ? QString() : (QStringLiteral("\n") + meta)));
    }
    int cur = playlist->currentIndex();
    for (int row = 0; row < playlistView->count(); ++row) {
        if (playlistView->item(row)->data(Qt::UserRole).toInt() == cur) {
            playlistView->setCurrentRow(row);
            lastPlaylistRow = row;
            break;
        }
    }
    playlistView->setUpdatesEnabled(true);
}

// 文件信息行：大小 · 时长 · 平均码率（帮助分辨重复歌曲的音质）
QString MusicPlayerWidget::fileMetaLine(const QString& path) const {
    QFileInfo fi(path);
    if (!fi.exists()) return QString();
    qint64 bytes = fi.size();
    double dur = audioDurationSec(path);
    QString sizeStr;
    if (bytes >= 1024LL * 1024 * 1024) sizeStr = QStringLiteral("%1 GB").arg(bytes / (1024.0 * 1024 * 1024), 0, 'f', 1);
    else if (bytes >= 1024 * 1024) sizeStr = QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024), 0, 'f', 1);
    else sizeStr = QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 0);
    if (dur <= 0) return sizeStr;
    int mins = (int)(dur / 60);
    int secs = (int)dur % 60;
    QString timeStr = QStringLiteral("%1:%2").arg(mins).arg(secs, 2, 10, QLatin1Char('0'));
    int kbps = (int)(bytes * 8.0 / 1000.0 / dur);
    QString qStr;
    if (kbps >= 1000) qStr = QStringLiteral("%1kbps").arg(kbps / 1000.0, 0, 'f', 1);
    else qStr = QStringLiteral("%1kbps").arg(kbps);
    return QStringLiteral("%1 · %2 · %3").arg(sizeStr, timeStr, qStr);
}

void MusicPlayerWidget::rebuildPlaylistListView() {
    playlistListView->clear();
    QString heart = QString(QChar(0x2665));
    QListWidgetItem* recentItem = new QListWidgetItem(heart + QStringLiteral(" 最近播放"), playlistListView);
    recentItem->setData(Qt::UserRole, QStringLiteral("__recent__"));
    recentItem->setData(Qt::UserRole + 1, QStringLiteral("fixed"));
    for (const QString& name : customPlaylists.keys()) {
        QListWidgetItem* item = new QListWidgetItem(name, playlistListView);
        item->setData(Qt::UserRole, name);
    }
}

void MusicPlayerWidget::rebuildFolderView() {
    // 阻断信号：clear 会触发 currentRowChanged(-1)，再入 onFolderViewChanged 造成信号风暴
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
        QString label = displayName(entry.fileName());
        QListWidgetItem* item;
        if (entry.isDir()) {
            item = new QListWidgetItem(QStringLiteral("[目录] ") + label, folderView);
            item->setData(Qt::UserRole, entry.absoluteFilePath());
            item->setData(Qt::UserRole + 1, QStringLiteral("dir"));
        }
        else if (entry.isFile() && isAudioFile(entry.suffix().toLower())) {
            item = new QListWidgetItem(label, folderView);
            item->setData(Qt::UserRole, entry.absoluteFilePath());
            item->setData(Qt::UserRole + 1, QStringLiteral("file"));
        }
    }
}

void MusicPlayerWidget::onPlaylistListChanged(int row) {
    if (row < 0 || row >= playlistListView->count()) return;
    QString key = playlistListView->item(row)->data(Qt::UserRole).toString();
    if (key == QStringLiteral("__recent__")) {
        currentView = QStringLiteral("__recent__");
        playPaths(recentList, -1);
        applyDragMode();
        return;
    }
    if (!customPlaylists.contains(key)) return;
    currentView = key;
    playPaths(customPlaylists.value(key), -1);
    applyDragMode();
}

void MusicPlayerWidget::onFolderViewChanged(int row) {
    if (row < 0 || row >= folderView->count()) return;
    QListWidgetItem* item = folderView->item(row);
    if (!item) return;
    QString path = item->data(Qt::UserRole).toString();
    QString type = item->data(Qt::UserRole + 1).toString();
    if (type == QStringLiteral("dir")) {
        currentView = path;
        requestFolderScan(path, 0);
    }
    else if (type == QStringLiteral("file")) {
        QStringList one = QStringList() << path;
        currentView = path;
        playPaths(one, 0);
        applyDragMode();
    }
    else if (type == QStringLiteral("up")) {
        QString cur = QDir::cleanPath(folderNavPath);
        QString parent = QDir::cleanPath(cur + "/..");
        if (parent != cur) {
            // 延迟到事件循环再导航：navigateFolder 会 clear() 当前列表，
            // 若在信号槽栈内执行，clear 触发的 currentRowChanged(-1) 会再入本槽，
            // 且随后的 itemDoubleClicked 会拿到已删除的悬空 item 导致崩溃。
            QTimer::singleShot(0, this, [this, parent]() { navigateFolder(parent); });
        }
    }
}

void MusicPlayerWidget::onFolderDoubleClicked(QListWidgetItem* item) {
    if (!item) return;
    // 悬空检测：双击期间若列表被 clear/重建，旧 item 已被释放。
    // QListWidget::row() 只做指针比较，不解引用，可用于安全校验。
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

void MusicPlayerWidget::navigateFolder(const QString& path) {
    if (path.isEmpty() || !QDir(path).exists()) return;
    folderNavPath = path;
    rebuildFolderView();
    currentView = path;
    requestFolderScan(path, 0);
}
void MusicPlayerWidget::applyDragMode() {
    bool custom = customPlaylists.contains(currentView)
        || currentView == QStringLiteral("__recent__");
    if (custom) {
        playlistView->setDragDropMode(QAbstractItemView::InternalMove);
    }
    else {
        playlistView->setDragDropMode(QAbstractItemView::NoDragDrop);
    }
}

void MusicPlayerWidget::onRowsMoved(const QModelIndex& parent, int start, int end,
    const QModelIndex& dest, int row) {
    Q_UNUSED(parent); Q_UNUSED(end); Q_UNUSED(dest); Q_UNUSED(row);
    if (!customPlaylists.contains(currentView)) return;
    QStringList reordered;
    for (int i = 0; i < playlistView->count(); ++i) {
        int idx = playlistView->item(i)->data(Qt::UserRole).toInt();
        if (idx >= 0 && idx < currentPaths.size()) {
            reordered.append(currentPaths.at(idx));
        }
    }
    for (const QString& p : currentPaths) {
        if (!reordered.contains(p)) reordered.append(p);
    }
    customPlaylists[currentView] = reordered;
    saveCustomPlaylists();
    rebuildFromCurrentPaths();
}

void MusicPlayerWidget::rebuildFromCurrentPaths() {
    int cur = playlist->currentIndex();
    QString curPath;
    if (cur >= 0 && cur < currentPaths.size()) curPath = currentPaths.at(cur);
    playlist->clear();
    for (const QString& p : currentPaths) {
        playlist->addMedia(QUrl::fromLocalFile(p));
    }
    if (!curPath.isEmpty()) {
        int idx = currentPaths.indexOf(curPath);
        if (idx >= 0) {
            playlist->setCurrentIndex(idx);
            if (player->state() == QMediaPlayer::PlayingState) player->play();
        }
    }
    refreshPlaylistView(currentPaths);
}

void MusicPlayerWidget::restorePlayState() {
    if (restoreTrackPath.isEmpty()) return;
    int idx = currentPaths.indexOf(restoreTrackPath);
    if (idx < 0) return;
    playlist->setCurrentIndex(idx);
    if (restorePosition > 0) {
        positionRestored = false;
        connect(player, &QMediaPlayer::durationChanged,
            this, &MusicPlayerWidget::restorePositionAfterLoad, Qt::UniqueConnection);
    }
    if (restorePlay) {
        player->play();
        setPlayPauseUi(true);
    }
}

void MusicPlayerWidget::restorePositionAfterLoad() {
    if (positionRestored) return;
    if (player->duration() <= 0) return;
    positionRestored = true;
    player->setPosition(restorePosition);
}

void MusicPlayerWidget::saveStateToRegistry() {
    QSettings settings(AppSettings::org(), AppSettings::app());
    QUrl cur = playlist->currentMedia().canonicalUrl();
    if (!cur.isEmpty()) {
        settings.setValue("lastTrack", cur.toLocalFile());
        settings.setValue("lastPosition", player->position());
        settings.setValue("lastWasPlaying", player->state() == QMediaPlayer::PlayingState);
    }
    settings.setValue("lastMusicDir", loadedRootPath);
    settings.setValue("lastMusicView", currentView);
    settings.setValue("musicWinGeo", saveGeometry());
}

void MusicPlayerWidget::closeEvent(QCloseEvent* event) {
    saveStateToRegistry();
    event->ignore();
    hide();
}

void MusicPlayerWidget::keyPressEvent(QKeyEvent* event) {
    switch (event->key()) {
    case Qt::Key_Space:
        playPause();
        event->accept();
        return;
    case Qt::Key_M:
        muteBtn->click();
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
    case Qt::Key_Left:
        player->setPosition(player->position() - 5000);
        event->accept();
        return;
    case Qt::Key_Right:
        player->setPosition(player->position() + 5000);
        event->accept();
        return;
    default:
        QWidget::keyPressEvent(event);
    }
}

void MusicPlayerWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
    else {
        QWidget::dragEnterEvent(event);
    }
}

void MusicPlayerWidget::dropEvent(QDropEvent* event) {
    if (event->mimeData()->hasUrls()) {
        addDroppedUrls(event->mimeData()->urls());
        event->acceptProposedAction();
    }
    else {
        QWidget::dropEvent(event);
    }
}

void MusicPlayerWidget::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (!geomRestored) {
        QScreen* screen = QGuiApplication::primaryScreen();
        if (screen) {
            QRect scr = screen->availableGeometry();
            move(scr.center() - rect().center());
        }
        geomRestored = true;
    }
}

void MusicPlayerWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && titleBar
        && titleBar->geometry().contains(event->pos())) {
        dragging = true;
        dragStartPos = event->globalPos() - frameGeometry().topLeft();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void MusicPlayerWidget::mouseMoveEvent(QMouseEvent* event) {
    if (dragging && (event->buttons() & Qt::LeftButton)) {
        move(event->globalPos() - dragStartPos);
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void MusicPlayerWidget::mouseReleaseEvent(QMouseEvent* event) {
    dragging = false;
    QWidget::mouseReleaseEvent(event);
}

void MusicPlayerWidget::addDroppedUrls(const QList<QUrl>& urls) {
    QStringList added;
    for (const QUrl& url : urls) {
        QString path = url.toLocalFile();
        if (path.isEmpty()) continue;
        QFileInfo fi(path);
        if (fi.isDir()) {
            added += collectMusicFromDir(path, true);
        }
        else if (fi.isFile()) {
            QString suffix = fi.suffix().toLower();
            if (isAudioFile(suffix)) added.append(path);
        }
    }
    if (!added.isEmpty()) {
        currentView = QStringLiteral("all");
        playPaths(added, 0);
        applyDragMode();
    }
}

void MusicPlayerWidget::loadVolumeFromSettings() {
    QSettings settings(AppSettings::org(), AppSettings::app());
    int vol = settings.value("musicVolume", 80).toInt();
    if (vol < 0) vol = 0;
    if (vol > 100) vol = 100;
    volumeSlider->setValue(vol);
    player->setVolume(vol);
    lastVolume = vol;
}

void MusicPlayerWidget::playPause() {
    if (playlist->isEmpty()) return;
    if (player->state() == QMediaPlayer::PlayingState) {
        player->pause();
        setPlayPauseUi(false);
    }
    else {
        player->play();
        setPlayPauseUi(true);
    }
}

void MusicPlayerWidget::stopPlay() {
    player->stop();
    setPlayPauseUi(false);
    positionSlider->setValue(0);
    timeLabel->setText(QStringLiteral("00:00 / 00:00"));
    lyricLabel->hide();
}

void MusicPlayerWidget::nextTrack() {
    if (playlist->isEmpty()) return;
    playlist->next();
    player->play();
    setPlayPauseUi(true);
}

void MusicPlayerWidget::previousTrack() {
    if (playlist->isEmpty()) return;
    playlist->previous();
    player->play();
    setPlayPauseUi(true);
}

void MusicPlayerWidget::togglePlaybackMode() {
    QMediaPlaylist::PlaybackMode m = playlist->playbackMode();
    switch (m) {
    case QMediaPlaylist::Sequential: playlist->setPlaybackMode(QMediaPlaylist::Loop); break;
    case QMediaPlaylist::Loop: playlist->setPlaybackMode(QMediaPlaylist::CurrentItemInLoop); break;
    case QMediaPlaylist::CurrentItemInLoop: playlist->setPlaybackMode(QMediaPlaylist::Random); break;
    case QMediaPlaylist::Random: playlist->setPlaybackMode(QMediaPlaylist::Sequential); break;
    }
    // 记住本次选择的播放模式，重启后恢复
    QSettings settings(AppSettings::org(), AppSettings::app());
    settings.setValue("playbackMode", (int)playlist->playbackMode());
    updateModeButton();
}

void MusicPlayerWidget::updateModeButton() {
    const QColor iconClr(0xdb, 0xe4, 0xf0);
    QString name;
    QString tip;
    switch (playlist->playbackMode()) {
    case QMediaPlaylist::Sequential: name = QStringLiteral("order"); tip = QStringLiteral("顺序播放"); break;
    case QMediaPlaylist::Loop: name = QStringLiteral("repeat"); tip = QStringLiteral("循环播放"); break;
    case QMediaPlaylist::CurrentItemInLoop: name = QStringLiteral("repeat1"); tip = QStringLiteral("单曲循环"); break;
    case QMediaPlaylist::Random: name = QStringLiteral("shuffle"); tip = QStringLiteral("随机播放"); break;
    }
    modeBtn->setIcon(Ui::icon(name, iconClr));
    modeBtn->setToolTip(tip + QStringLiteral("；点击切换"));
}

// 播放/暂停按钮只放图标，说明放 tooltip；图标随状态换
void MusicPlayerWidget::setPlayPauseUi(bool playing) {
    playPauseBtn->setIcon(Ui::icon(playing ? QStringLiteral("pause") : QStringLiteral("play"),
                                   QColor(255, 255, 255)));
    playPauseBtn->setToolTip(playing ? QStringLiteral("暂停") : QStringLiteral("播放"));
}

void MusicPlayerWidget::updateMuteBtnUi() {
    const bool muted = muteBtn->isChecked();
    muteBtn->setIcon(Ui::icon(muted ? QStringLiteral("volume-x") : QStringLiteral("volume"),
                              QColor(0xdb, 0xe4, 0xf0)));
    muteBtn->setToolTip(muted ? QStringLiteral("取消静音") : QStringLiteral("静音"));
}

void MusicPlayerWidget::changeFolder() {
    QString path = QFileDialog::getExistingDirectory(this, QStringLiteral("选择音乐文件夹"), loadedRootPath,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (path.isEmpty()) return;
    QSettings settings(AppSettings::org(), AppSettings::app());
    settings.setValue("lastMusicDir", path);
    loadedRootPath = path;
    folderNavPath = path;
    currentView = QStringLiteral("all");
    requestFolderScan(path, 2);
}

void MusicPlayerWidget::toggleMute() {
    if (muteBtn->isChecked()) {
        lastVolume = player->volume();
        player->setVolume(0);
        volumeSlider->setValue(0);
    }
    else {
        player->setVolume(lastVolume);
        volumeSlider->setValue(lastVolume);
    }
}

void MusicPlayerWidget::playSelected(int row) {
    if (row < 0 || row >= playlistView->count()) return;
    int idx = playlistView->item(row)->data(Qt::UserRole).toInt();
    if (idx < 0 || idx >= playlist->mediaCount()) return;
    playlist->setCurrentIndex(idx);
    player->play();
    setPlayPauseUi(true);
}

void MusicPlayerWidget::onMediaError(QMediaPlayer::Error error) {
    if (error == QMediaPlayer::NoError) return;
    if (playlist->mediaCount() <= 1) return;
    errorCount++;
    // 熔断：连续 8 首出错视为大量损坏文件，停止自动跳歌，避免疯狂切歌卡死
    if (errorCount > 8) {
        errorCount = 0;
        player->stop();
        setPlayPauseUi(false);
        timeLabel->setText(QStringLiteral("00:00 / 00:00"));
        return;
    }
    QTimer::singleShot(200, this, [this]() {
        playlist->next();
        player->play();
        setPlayPauseUi(true);
    });
}

void MusicPlayerWidget::updateTitle() {
    errorCount = 0;  // 换歌成功，重置错误计数
    QUrl url = playlist->currentMedia().canonicalUrl();
    QString path = url.toLocalFile();
    QString name = QFileInfo(path).fileName();
    QString title = fixGarbledText(player->metaData(QMediaMetaData::Title).toString());
    QString artist = fixGarbledText(player->metaData(QMediaMetaData::ContributingArtist).toString());
    if (title.isEmpty() && artist.isEmpty()) {
        QString albumArtist = fixGarbledText(player->metaData(QMediaMetaData::AlbumArtist).toString());
        if (!albumArtist.isEmpty()) artist = albumArtist;
    }
    QString display;
    if (!title.isEmpty()) {
        display = artist.isEmpty() ? title : (artist + QStringLiteral(" - ") + title);
        bool bad = false;
        for (QChar c : display) if (c == QChar(0xFFFD)) { bad = true; break; }
        if (!bad) {
            // GBK 标签被 Qt 以 latin-1 替换为 '?'（字节丢失）：连续 2+ 问号即乱码特征
            int qRun = 0, maxRun = 0;
            for (QChar c : display) {
                if (c == QChar('?')) { qRun++; maxRun = qMax(maxRun, qRun); }
                else qRun = 0;
            }
            if (maxRun >= 2) bad = true;
        }
        if (bad) display = displayName(path);
    }
    if (display.isEmpty()) {
        display = displayName(path);
        if (display.isEmpty()) display = QStringLiteral("当前曲目");
    }
    titleLabel->setText(display);
    if (playlist->isEmpty()) setPlayPauseUi(false);

    // 轻量更新列表当前行：优先从上次行附近找，避免全列表遍历
    int cur = playlist->currentIndex();
    int row = -1;
    if (lastPlaylistRow >= 0 && lastPlaylistRow < playlistView->count()
        && playlistView->item(lastPlaylistRow)->data(Qt::UserRole).toInt() == cur) {
        row = lastPlaylistRow;
    }
    else {
        for (int r = 0; r < playlistView->count(); ++r) {
            if (playlistView->item(r)->data(Qt::UserRole).toInt() == cur) { row = r; break; }
        }
    }
    if (row >= 0) {
        QListWidgetItem* rowItem = playlistView->item(row);
        QString meta = rowItem ? rowItem->data(Qt::UserRole + 2).toString() : QString();
        QString full = meta.isEmpty() ? display : (display + QLatin1Char('\n') + meta);
        if (rowItem && rowItem->text() != full) {
            rowItem->setText(full);
        }
        if (playlistView->currentRow() != row) {
            playlistView->setCurrentRow(row);
        }
        lastPlaylistRow = row;
    }

    if (!path.isEmpty()) {
        // 封面缓存：同目录不重复做文件存在性检查与解码
        QString base = QFileInfo(path).absolutePath();
        if (lastCoverPath != base) {
            lastCoverPath = base;
            QPixmap cover;
            QStringList cands;
            cands << QDir(base).filePath(QStringLiteral("cover.jpg"))
                  << QDir(base).filePath(QStringLiteral("folder.jpg"))
                  << QDir(base).filePath(QStringLiteral("Cover.jpg"))
                  << QDir(base).filePath(QStringLiteral("cover.png"));
            QString stem = QFileInfo(path).completeBaseName();
            cands << QDir(base).filePath(stem + QStringLiteral(".jpg"))
                  << QDir(base).filePath(stem + QStringLiteral(".png"));
            for (const QString& c : cands) {
                if (QFile::exists(c) && cover.load(c)) break;
            }
            if (!cover.isNull()) {
                coverLabel->setPixmap(Ui::fitPixmap(cover, QSize(48, 48)));
                coverLabel->setStyleSheet(QStringLiteral("border-radius: 6px; border: 1px solid #2f4468;"));
            }
            else {
                coverLabel->clear();
                coverLabel->setStyleSheet(QStringLiteral("background: rgba(16,26,43,160); border-radius: 6px; border: 1px solid #243553;"));
            }
        }
        loadLyrics(path);
        recordRecent(path);
    }
}

void MusicPlayerWidget::loadLyrics(const QString& path) {
    lyricMap.clear();
    QFileInfo fi(path);
    QFileInfo lrc(fi.absolutePath() + "/" + fi.completeBaseName() + ".lrc");
    if (!lrc.exists()) {
        QFileInfo lrc2(fi.absolutePath() + "/" + fi.fileName() + ".lrc");
        if (lrc2.exists()) lrc = lrc2;
    }
    if (!lrc.exists()) {
        lyricLabel->hide();
        lyricTimer->stop();
        lastLyricText.clear();
        return;
    }
    QFile f(lrc.absoluteFilePath());
    if (!f.open(QIODevice::ReadOnly)) return;
    QByteArray data = f.readAll();
    f.close();
    QString text;
    QTextCodec* gbk = QTextCodec::codecForName("GBK");
    if (gbk) {
        QTextCodec::ConverterState st;
        text = gbk->toUnicode(data.constData(), data.size(), &st);
        if (st.invalidChars > 0 || st.remainingChars > 0) {
            text = QString::fromUtf8(data);
        }
    }
    else {
        text = QString::fromUtf8(data);
    }
    QRegularExpression re(QStringLiteral("\\[(\\d+):(\\d+(?:\\.\\d+)?)\\]"));
    QStringList lines = text.split(QRegularExpression(QStringLiteral("\\r?\\n")));
    for (const QString& line : lines) {
        QRegularExpressionMatchIterator it = re.globalMatch(line);
        while (it.hasNext()) {
            QRegularExpressionMatch m = it.next();
            int min = m.captured(1).toInt();
            double sec = m.captured(2).toDouble();
            lyricMap.insert(min * 60000 + qRound64(sec * 1000), line.mid(m.capturedEnd()));
        }
    }
    if (lyricMap.isEmpty()) {
        lyricLabel->hide();
        lyricTimer->stop();
        lastLyricText.clear();
        return;
    }
    lyricLabel->show();
    lyricTimer->start();
}

void MusicPlayerWidget::onLyricTick() {
    qint64 pos = player->position();
    QString text;
    int best = -1;
    for (auto it = lyricMap.begin(); it != lyricMap.end(); ++it) {
        if (it.key() <= pos) best = it.key();
        else break;
    }
    if (best >= 0) text = lyricMap.value(best);
    if (text != lastLyricText) {
        lastLyricText = text;
        lyricLabel->setText(text);
    }
}

void MusicPlayerWidget::addToQueue(const QString& path) {
    int ci = playlist->currentIndex();
    if (ci < 0) ci = 0;
    int ins = qMin(ci + 1, playlist->mediaCount());
    playlist->insertMedia(ins, QUrl::fromLocalFile(path));
    currentPaths.insert(ins, path);
    refreshPlaylistView(currentPaths);
}

void MusicPlayerWidget::updatePosition(qint64 pos) {
    positionSlider->setValue(static_cast<int>(pos));
    qint64 dur = player->duration();
    if (dur > 0) {
        timeLabel->setText(QString("%1 / %2")
            .arg(QTime(0, 0).addMSecs(static_cast<int>(pos)).toString(QStringLiteral("mm:ss")))
            .arg(QTime(0, 0).addMSecs(static_cast<int>(dur)).toString(QStringLiteral("mm:ss"))));
    }
}

void MusicPlayerWidget::updateDuration(qint64 dur) {
    positionSlider->setRange(0, static_cast<int>(dur));
    if (dur <= 0) {
        timeLabel->setText(QStringLiteral("00:00 / 00:00"));
    }
}

void MusicPlayerWidget::updateVolume(int v) {
    player->setVolume(v);
    lastVolume = v;
    QSettings settings(AppSettings::org(), AppSettings::app());
    settings.setValue("musicVolume", v);
    muteBtn->setChecked(v == 0);
    updateMuteBtnUi();
}

void MusicPlayerWidget::onSearchChanged(const QString& text) {
    Q_UNUSED(text);
    // 防抖：停止输入 250ms 后才重建列表，避免每敲一个字符全量重建
    if (searchTimer) searchTimer->stop();
    searchTimer = new QTimer(this);
    searchTimer->setSingleShot(true);
    connect(searchTimer, &QTimer::timeout, this, [this]() {
        refreshPlaylistView(currentPaths);
        searchTimer->deleteLater();
        searchTimer = nullptr;
    });
    searchTimer->start(250);
}

void MusicPlayerWidget::showContextMenu(const QPoint& pos) {
    QListWidgetItem* item = playlistView->itemAt(pos);
    if (!item) return;
    int realIdx = item->data(Qt::UserRole).toInt();
    if (realIdx < 0 || realIdx >= currentPaths.size()) return;
    QString path = currentPaths.at(realIdx);
    QMenu menu(this);
    QAction* playAct = menu.addAction(QStringLiteral("播放"));
    QAction* nextAct = menu.addAction(QStringLiteral("下一首播放"));
    QMenu* subMenu = menu.addMenu(QStringLiteral("添加到播放列表"));
    QList<QAction*> subActs;
    for (const QString& name : customPlaylists.keys()) {
        subActs.append(subMenu->addAction(name));
    }
    QAction* newListAct = subMenu->addAction(QStringLiteral("＋ 新建列表..."));
    QAction* delAct = menu.addAction(QStringLiteral("从播放列表移除"));
    QAction* renameAct = menu.addAction(QStringLiteral("重命名..."));
    QAction* moveAct = menu.addAction(QStringLiteral("移动到文件夹..."));
    QAction* delFileAct = menu.addAction(QStringLiteral("删除音乐文件"));
    QAction* chosen = menu.exec(playlistView->mapToGlobal(pos));
    if (chosen == playAct) {
        playlist->setCurrentIndex(realIdx);
        player->play();
        setPlayPauseUi(true);
    }
    else if (chosen == nextAct) {
        addToQueue(path);
    }
    else if (chosen == newListAct) {
        bool ok = false;
        QString name = QInputDialog::getText(this, QStringLiteral("新建播放列表"),
            QStringLiteral("播放列表名称："), QLineEdit::Normal, QString(), &ok);
        if (ok && !name.trimmed().isEmpty()) {
            name = name.trimmed();
            if (!customPlaylists.contains(name)) {
                customPlaylists.insert(name, QStringList());
                rebuildPlaylistListView();
                saveCustomPlaylists();
            }
            addToCustomPlaylist(realIdx, name);
        }
    }
    else if (chosen && subActs.contains(chosen)) {
        addToCustomPlaylist(realIdx, chosen->text());
    }
    else if (chosen == delAct) {
        QString name = currentView;
        if (customPlaylists.contains(name) || name == QStringLiteral("__recent__")) {
            if (customPlaylists.contains(name)) {
                customPlaylists[name].removeOne(path);
                saveCustomPlaylists();
                playPaths(customPlaylists.value(name), -1);
            }
            else {
                recentList.removeOne(path);
                saveRecent();
                playPaths(recentList, -1);
            }
        }
        else {
            playlist->removeMedia(realIdx);
            currentPaths.removeAt(realIdx);
            refreshPlaylistView(currentPaths);
        }
    }
    else if (chosen == moveAct) {
        moveFile(path);
    }
    else if (chosen == renameAct) {
        renameFile(path);
    }
    else if (chosen == delFileAct) {
        deleteFile(path);
    }
}

void MusicPlayerWidget::addToCustomPlaylist(int globalIdx, const QString& listName) {
    if (!customPlaylists.contains(listName)) return;
    if (globalIdx < 0 || globalIdx >= currentPaths.size()) return;
    QString path = currentPaths.at(globalIdx);
    QStringList& list = customPlaylists[listName];
    if (!list.contains(path)) {
        list.append(path);
        saveCustomPlaylists();
    }
}

void MusicPlayerWidget::showPlaylistMenu(const QPoint& pos) {
    QListWidgetItem* item = playlistListView->itemAt(pos);
    QMenu menu(this);
    QAction* newAct = menu.addAction(QStringLiteral("新建播放列表..."));
    QAction* exportAct = menu.addAction(QStringLiteral("导出当前列表(.m3u)..."));
    QAction* importAct = menu.addAction(QStringLiteral("导入 .m3u 播放列表..."));
    QAction* renameAct = nullptr;
    QAction* delAct = nullptr;
    QString name;
    if (item && item->data(Qt::UserRole + 1).toString() != QStringLiteral("fixed")) {
        name = item->data(Qt::UserRole).toString();
        renameAct = menu.addAction(QStringLiteral("重命名..."));
        delAct = menu.addAction(QStringLiteral("删除播放列表"));
    }
    QAction* chosen = menu.exec(playlistListView->mapToGlobal(pos));
    if (chosen == newAct) {
        bool ok = false;
        QString newName = QInputDialog::getText(this, QStringLiteral("新建播放列表"),
            QStringLiteral("播放列表名称："), QLineEdit::Normal, QString(), &ok);
        if (ok && !newName.trimmed().isEmpty()) {
            newName = newName.trimmed();
            if (!customPlaylists.contains(newName)) {
                customPlaylists.insert(newName, QStringList());
                saveCustomPlaylists();
                rebuildPlaylistListView();
            }
        }
    }
    else if (chosen == exportAct) {
        exportM3U();
    }
    else if (chosen == importAct) {
        importM3U();
    }
    else if (chosen == renameAct && !name.isEmpty()) {
        bool ok = false;
        QString newName = QInputDialog::getText(this, QStringLiteral("重命名播放列表"),
            QStringLiteral("新名称："), QLineEdit::Normal, name, &ok);
        if (ok && !newName.trimmed().isEmpty() && newName.trimmed() != name) {
            newName = newName.trimmed();
            customPlaylists.insert(newName, customPlaylists.take(name));
            saveCustomPlaylists();
            rebuildPlaylistListView();
        }
    }
    else if (chosen == delAct && !name.isEmpty()) {
        if (Ui::confirm(this, QStringLiteral("删除播放列表"),
                        QStringLiteral("确定删除播放列表“%1”？\n（不会删除音乐文件）").arg(name),
                        QStringLiteral("删除"), true)) {
            customPlaylists.remove(name);
            saveCustomPlaylists();
            rebuildPlaylistListView();
        }
    }
}

void MusicPlayerWidget::exportM3U() {
    if (currentPaths.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("导出播放列表"), QStringLiteral("当前列表为空。"));
        return;
    }
    QString file = QFileDialog::getSaveFileName(this, QStringLiteral("导出播放列表"),
        QString(), QStringLiteral("M3U 播放列表 (*.m3u)"));
    if (file.isEmpty()) return;
    QFile f(file);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    QTextStream out(&f);
    out.setCodec("UTF-8");
    out << "#EXTM3U\n";
    for (const QString& p : currentPaths) {
        out << QDir::toNativeSeparators(p) << "\n";
    }
    f.close();
    QMessageBox::information(this, QStringLiteral("导出播放列表"),
        QStringLiteral("已导出 %1 首到：\n%2").arg(currentPaths.size()).arg(file));
}

void MusicPlayerWidget::importM3U() {
    QString file = QFileDialog::getOpenFileName(this, QStringLiteral("导入播放列表"),
        QString(), QStringLiteral("M3U 播放列表 (*.m3u *.m3u8)"));
    if (file.isEmpty()) return;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return;
    QStringList paths;
    QTextStream in(&f);
    in.setCodec("UTF-8");
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
        if (line.startsWith(QStringLiteral("file:///"))) {
            line = line.mid(8);
        }
        QFileInfo fi(line);
        if (fi.exists() && fi.isFile() && isAudioFile(fi.suffix().toLower())) {
            paths.append(fi.absoluteFilePath());
        }
    }
    f.close();
    if (paths.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("导入播放列表"), QStringLiteral("没有找到有效的音乐文件。"));
        return;
    }
    bool ok = false;
    QString name = QInputDialog::getText(this, QStringLiteral("导入播放列表"),
        QStringLiteral("保存为播放列表名称："), QLineEdit::Normal,
        QFileInfo(file).completeBaseName(), &ok);
    if (!ok) return;
    name = name.trimmed();
    if (name.isEmpty()) return;
    if (!customPlaylists.contains(name)) {
        customPlaylists.insert(name, QStringList());
    }
    for (const QString& p : paths) {
        if (!customPlaylists[name].contains(p)) customPlaylists[name].append(p);
    }
    saveCustomPlaylists();
    rebuildPlaylistListView();
    QMessageBox::information(this, QStringLiteral("导入播放列表"),
        QStringLiteral("已导入 %1 首到列表“%2”。").arg(paths.size()).arg(name));
}

void MusicPlayerWidget::showFolderMenu(const QPoint& pos) {
    QListWidgetItem* item = folderView->itemAt(pos);
    QMenu menu(this);
    QAction* refreshAct = menu.addAction(QStringLiteral("刷新文件夹列表"));
    QAction* playAct = nullptr;
    QAction* browseAct = nullptr;
    QAction* refreshMusicAct = nullptr;
    if (item) {
        QString itype = item->data(Qt::UserRole + 1).toString();
        if (itype == QStringLiteral("dir")) {
            refreshMusicAct = menu.addAction(QStringLiteral("刷新此文件夹的音乐"));
        }
        playAct = menu.addAction(QStringLiteral("播放该文件夹"));
        browseAct = menu.addAction(QStringLiteral("在资源管理器中打开"));
    }
    QAction* chosen = menu.exec(folderView->mapToGlobal(pos));
    if (chosen == refreshAct) {
        rebuildFolderView();
        return;
    }
    if (!item) return;
    QString path = item->data(Qt::UserRole).toString();
    QString type = item->data(Qt::UserRole + 1).toString();
    if (chosen == refreshMusicAct) {
        if (type == QStringLiteral("dir")) refreshFolderMusic(path);
        return;
    }
    if (chosen == playAct) {
        if (type == QStringLiteral("dir")) {
            currentView = path;
            QStringList files = collectMusicFromDir(path, true);
            playPaths(files, -1);
            if (!files.isEmpty()) {
                playlist->setCurrentIndex(0);
                player->play();  // 播放该文件夹：加载后自动开始播放
            }
            applyDragMode();
        }
        else if (type == QStringLiteral("file")) {
            currentView = path;
            playPaths(QStringList() << path, 0);
            applyDragMode();
        }
    }
    else if (chosen == browseAct) {
        QProcess::startDetached(QStringLiteral("explorer.exe"),
            QStringList() << QDir::toNativeSeparators(path));
    }
}

void MusicPlayerWidget::deleteFile(const QString& path) {
    if (path.isEmpty()) return;
    QFileInfo fi(path);
    if (!Ui::confirm(this, QStringLiteral("删除音乐"),
                     QStringLiteral("确定要把这个音乐文件移到回收站？\n%1\n\n之后可从回收站还原。")
                         .arg(fi.fileName()),
                     QStringLiteral("移到回收站"), true))
        return;
#ifdef Q_OS_WIN
    const bool removed = moveFileToRecycleBin(path);
#else
    const bool removed = QFile::remove(path);
#endif
    if (removed) {
        int idx = currentPaths.indexOf(path);
        if (idx >= 0) {
            currentPaths.removeAt(idx);
            refreshPlaylistView(currentPaths);
        }
    }
    else {
        QMessageBox::information(this, QStringLiteral("删除音乐"), QStringLiteral("删除失败，文件可能被占用。"));
    }
}

void MusicPlayerWidget::runMusicSorter() {
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("音乐整理（歌手识别归类）"));
    dlg.resize(680, 620);
    QVBoxLayout* lay = new QVBoxLayout(&dlg);

    QLabel* tip = new QLabel(QStringLiteral(
        "扫描音乐库里的散曲/纯音乐/未知歌手文件，按识别方法自动归类到对应语言池歌手目录。"), &dlg);
    tip->setWordWrap(true);
    lay->addWidget(tip);

    // 识别方法说明
    QTextBrowser* methodDoc = new QTextBrowser(&dlg);
    methodDoc->setReadOnly(true);
    methodDoc->setMaximumHeight(170);
    methodDoc->setHtml(QStringLiteral(
        "<b>识别方法（按优先级依次尝试）：</b>"
        "<ol>"
        "<li><b>音频标签</b>：读取歌曲内嵌的歌手/专辑歌手信息，自动修复 GBK 乱码 → <i>L1-tag</i></li>"
        "<li><b>文件名解析</b>：解析“歌手 - 歌名”“（歌手）歌名”“034 歌手 - 歌名”“歌手《歌名》”等格式 → <i>L1-name</i></li>"
        "<li><b>古典关键词</b>：歌手/歌名命中古典作曲家名单（肖邦/莫扎特/贝多芬/约翰·施特劳斯 等 40+）"
        "或含 钢琴/交响/圆舞曲 等 → 归 <i>classic</i></li>"
        "<li><b>AcoustID 指纹</b>（需 Key，可选）：以上都失败时，用音频指纹查 MusicBrainz 数据库 → <i>L2-fingerprint</i></li>"
        "<li><b>本地模型声纹聚类</b>（B 路线，离线批处理）：指纹也识别不出的，用 demucs 分离人声、"
        "speechbrain 提取声纹向量（本地模型 85MB）做聚类，把同一歌手的散文件归组移动，"
        "并可与已知歌曲合并 → <i>B-cluster</i></li>"
        "</ol>"
        "<b>归类规则：</b>中文歌手 → <i>中文\\&lt;歌手&gt;</i>；英文歌手 → <i>英文\\&lt;歌手&gt;</i>；"
        "古典 → <i>classic\\&lt;歌手&gt;</i><br>"
        "<b>已识别记录：</b>每次整理的歌手/方式/置信度/时间全部写入 <i>&lt;音乐库&gt;\\归类记录.csv</i>。"
        "已经识别过的文件不会重复整理（按原路径自动跳过）。"));
    lay->addWidget(methodDoc);

    QHBoxLayout* rootRow = new QHBoxLayout;
    rootRow->addWidget(new QLabel(QStringLiteral("音乐库："), &dlg));
    QLineEdit* rootEdit = new QLineEdit(loadedRootPath, &dlg);
    rootEdit->setMinimumWidth(300);
    rootRow->addWidget(rootEdit, 1);
    QPushButton* browseBtn = Ui::makeIconBtn(QStringLiteral("folder"), QStringLiteral("选择音乐库文件夹"), &dlg);
    rootRow->addWidget(browseBtn);
    lay->addLayout(rootRow);

    QHBoxLayout* keyRow = new QHBoxLayout;
    keyRow->addWidget(new QLabel(QStringLiteral("AcoustID Key（可选）："), &dlg));
    QLineEdit* keyEdit = new QLineEdit(&dlg);
    keyEdit->setPlaceholderText(QStringLiteral("留空则只用标签/文件名识别；填写则加指纹识别兜底"));
    QSettings settings(AppSettings::org(), AppSettings::app());
    QString savedKey = settings.value("sorterAcoustidKey").toString();
    if (savedKey.isEmpty()) savedKey = QStringLiteral("XpBzK8pEes");  // 老韩的 Key
    keyEdit->setText(savedKey);
    keyRow->addWidget(keyEdit, 1);
    lay->addLayout(keyRow);

    QPlainTextEdit* log = new QPlainTextEdit(&dlg);
    log->setReadOnly(true);
    log->setMaximumBlockCount(3000);
    lay->addWidget(log, 1);

    QHBoxLayout* btnRow = new QHBoxLayout;
    QPushButton* startBtn = new QPushButton(QStringLiteral("开始整理"), &dlg);
    QPushButton* recBtn = new QPushButton(QStringLiteral("查看归类记录"), &dlg);
    QPushButton* closeBtn = new QPushButton(QStringLiteral("关闭"), &dlg);
    btnRow->addStretch(1);
    btnRow->addWidget(startBtn);
    btnRow->addWidget(recBtn);
    btnRow->addWidget(closeBtn);
    lay->addLayout(btnRow);

    QProcess* proc = new QProcess(&dlg);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    auto appendLog = [log](const QByteArray& data) {
        QString text = QString::fromUtf8(data).trimmed();
        if (!text.isEmpty()) log->appendPlainText(text);
    };
    connect(proc, &QProcess::readyReadStandardOutput, log, [proc, appendLog]() {
        appendLog(proc->readAllStandardOutput());
    });
    connect(browseBtn, &QPushButton::clicked, &dlg, [this, &dlg, rootEdit]() {
        QString dir = QFileDialog::getExistingDirectory(&dlg, QStringLiteral("选择音乐库文件夹"),
            rootEdit->text().isEmpty() ? loadedRootPath : rootEdit->text(),
            QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
        if (!dir.isEmpty()) rootEdit->setText(dir);
    });
    connect(keyEdit, &QLineEdit::editingFinished, &dlg, [&dlg, keyEdit]() {
        QSettings s(AppSettings::org(), AppSettings::app());
        s.setValue("sorterAcoustidKey", keyEdit->text().trimmed());
    });
    connect(recBtn, &QPushButton::clicked, &dlg, [this, &dlg, rootEdit, log]() {
        QString root = rootEdit->text().trimmed();
        if (root.isEmpty()) root = loadedRootPath;
        QString csv = QDir(root).filePath(QStringLiteral("归类记录.csv"));
        if (!QFileInfo::exists(csv)) {
            // 兼容：记录可能在 MusicSorter 目录
            QString alt = sorterEngineDir();
            QString altCsv = QDir(alt).filePath(QStringLiteral("归类记录.csv"));
            if (QFileInfo::exists(altCsv)) csv = altCsv;
        }
        if (QFileInfo::exists(csv)) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(csv));
        }
        else {
            log->appendPlainText(QStringLiteral("未找到归类记录：%1").arg(csv));
        }
    });
    connect(startBtn, &QPushButton::clicked, &dlg, [proc, rootEdit, keyEdit, startBtn, recBtn, closeBtn, log]() {
        QString root = rootEdit->text().trimmed();
        if (root.isEmpty() || !QDir(root).exists()) {
            log->appendPlainText(QStringLiteral("错误：音乐库路径不存在"));
            return;
        }
        if (!QFileInfo::exists(sorterPythonPath()) || !QFileInfo::exists(sorterScriptPath())) {
            log->appendPlainText(QStringLiteral("错误：识别引擎未找到，请确认 MusicSorter 目录完整"));
            return;
        }
        QStringList args;
        args << sorterScriptPath() << QStringLiteral("--root") << root;
        if (!keyEdit->text().trimmed().isEmpty()) {
            args << QStringLiteral("--key") << keyEdit->text().trimmed();
        }
        log->appendPlainText(QStringLiteral("== 开始整理 =="));
        startBtn->setEnabled(false);
        recBtn->setEnabled(false);
        closeBtn->setEnabled(false);
        proc->start(sorterPythonPath(), args);
    });
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
        &dlg, [this, proc, startBtn, recBtn, closeBtn, log](int code, QProcess::ExitStatus) {
        log->appendPlainText(QStringLiteral("== 整理结束（退出码 %1）==").arg(code));
        startBtn->setEnabled(true);
        recBtn->setEnabled(true);
        closeBtn->setEnabled(true);
        if (code == 0) {
            // 整理完成：刷新文件夹与播放列表
            if (QDir(folderNavPath).exists()) rebuildFolderView();
            QTimer::singleShot(300, this, [this]() {
                if (QDir(folderNavPath).exists()) {
                    playPaths(collectMusicFromDir(folderNavPath, true), -1);
                }
            });
        }
    });
    dlg.exec();
}

void MusicPlayerWidget::renameCurrentSelected() {
    int row = playlistView->currentRow();
    if (row < 0 || row >= playlistView->count()) return;
    QListWidgetItem* item = playlistView->item(row);
    if (!item) return;
    int realIdx = item->data(Qt::UserRole).toInt();
    if (realIdx < 0 || realIdx >= currentPaths.size()) return;
    renameFile(currentPaths.at(realIdx));
}

void MusicPlayerWidget::renameFile(const QString& path) {
    if (path.isEmpty()) return;
    QFileInfo fi(path);
    if (!fi.exists()) return;
    bool ok = false;
    QString newBase = QInputDialog::getText(this, QStringLiteral("重命名"),
        QStringLiteral("新文件名（不含扩展名）："), QLineEdit::Normal, fi.completeBaseName(), &ok);
    if (!ok || newBase.trimmed().isEmpty()) return;
    newBase = newBase.trimmed();
    // 非法字符校验：\/:*?"<>|
    static const QString kBadChars = QStringLiteral("\\/:*?\"<>|");
    for (QChar c : newBase) {
        if (kBadChars.contains(c)) {
            QMessageBox::warning(this, QStringLiteral("重命名"),
                QStringLiteral("文件名包含非法字符（\\ / : * ? \" < > |）。"));
            return;
        }
    }
    QString newPath = fi.absolutePath() + QLatin1Char('/') + newBase
        + (fi.suffix().isEmpty() ? QString() : (QLatin1Char('.') + fi.suffix()));
    if (QDir::cleanPath(newPath) == QDir::cleanPath(path)) return;
    if (QFileInfo::exists(newPath)) {
        QMessageBox::warning(this, QStringLiteral("重命名"), QStringLiteral("同名文件已存在。"));
        return;
    }
    if (!QFile::rename(path, newPath)) {
        QMessageBox::warning(this, QStringLiteral("重命名"),
            QStringLiteral("重命名失败：文件可能正在播放或被占用，请先停止播放后重试。"));
        return;
    }
    // 更新所有路径引用
    int idx = currentPaths.indexOf(path);
    if (idx >= 0) currentPaths.replace(idx, newPath);
    for (auto it = customPlaylists.begin(); it != customPlaylists.end(); ++it) {
        int i2 = it.value().indexOf(path);
        if (i2 >= 0) it.value().replace(i2, newPath);
    }
    saveCustomPlaylists();
    int ri = recentList.indexOf(path);
    if (ri >= 0) {
        recentList.replace(ri, newPath);
        saveRecent();
    }
    // 若正在播放的是被重命名文件：切到新路径继续播放
    int cur = playlist->currentIndex();
    if (cur >= 0 && cur < playlist->mediaCount()
        && playlist->currentMedia().canonicalUrl().toLocalFile() == path) {
        qint64 pos = player->position();
        playlist->removeMedia(cur);
        playlist->insertMedia(cur, QUrl::fromLocalFile(newPath));
        playlist->setCurrentIndex(cur);
        player->play();
        player->setPosition(pos);
    }
    refreshPlaylistView(currentPaths);
    rebuildFolderView();
}

void MusicPlayerWidget::moveFile(const QString& path) {
    if (path.isEmpty()) return;
    QFileInfo fi(path);
    QString destDir = QFileDialog::getExistingDirectory(this, QStringLiteral("选择目标文件夹"), fi.absolutePath(),
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (destDir.isEmpty()) return;
    if (QDir::cleanPath(destDir) == QDir::cleanPath(fi.absolutePath())) {
        QMessageBox::information(this, QStringLiteral("移动音乐"), QStringLiteral("文件已在目标文件夹中。"));
        return;
    }
    QString target = QDir(destDir).filePath(fi.fileName());
    bool ok = QFile::rename(path, target);
    if (!ok) {
        if (QFile::copy(path, target)) {
            ok = QFile::remove(path);
        }
    }
    if (ok) {
        int idx = currentPaths.indexOf(path);
        if (idx >= 0) {
            currentPaths.removeAt(idx);
            refreshPlaylistView(currentPaths);
        }
        rebuildFolderView();
    }
    else {
        QMessageBox::information(this, QStringLiteral("移动音乐"), QStringLiteral("移动失败，文件可能被占用或目标不可写。"));
    }
}

void MusicPlayerWidget::pauseForRest() {
    if (player->state() == QMediaPlayer::PlayingState) {
        player->pause();
        setPlayPauseUi(false);
    }
}

bool MusicPlayerWidget::isPlayingNow() const {
    return player && player->state() == QMediaPlayer::PlayingState;
}

// 托盘菜单：不显示窗口，直接在后台播放/暂停
void MusicPlayerWidget::togglePlayFromTray() {
    if (!player || !playlist) return;
    if (player->state() == QMediaPlayer::PlayingState) {
        player->pause();
        setPlayPauseUi(false);
        return;
    }
    if (playlist->mediaCount() == 0) {
        // 列表还没准备好（首次运行仍在扫描），扫描完成后自动开始播放
        trayPlayPending = true;
        return;
    }
    if (playlist->currentIndex() < 0) playlist->setCurrentIndex(0);
    player->play();
    setPlayPauseUi(true);
}
