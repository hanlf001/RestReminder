#ifndef MUSICPLAYERWIDGET_H
#define MUSICPLAYERWIDGET_H

#include <QWidget>
#include <QMediaPlayer>
#include <QMediaPlaylist>
#include <QDir>
#include <QMap>
#include <atomic>

class QPushButton;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QSlider;
class QLineEdit;
class QTimer;
class QDragEnterEvent;
class QDropEvent;
class QKeyEvent;
class QCloseEvent;
class QModelIndex;
class QMouseEvent;
class QShowEvent;
class QPoint;
class QThread;

class MusicPlayerWidget : public QWidget {
    Q_OBJECT

public:
    explicit MusicPlayerWidget(QWidget* parent = nullptr);
    ~MusicPlayerWidget() override;
    void pauseForRest();
    void togglePlayFromTray();   // 托盘菜单：后台播放/暂停，不显示窗口
    bool isPlayingNow() const;   // 托盘菜单：当前是否在播放

protected:
    void closeEvent(QCloseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    bool nativeEvent(const QByteArray& eventType, void* message, long* result) override;

private slots:
    void playPause();
    void stopPlay();
    void nextTrack();
    void previousTrack();
    void togglePlaybackMode();
    void changeFolder();
    void runMusicSorter();
    void toggleMute();
    void playSelected(int row);
    void updateTitle();
    void updatePosition(qint64 pos);
    void updateDuration(qint64 dur);
    void updateVolume(int v);
    void restorePositionAfterLoad();
    void showContextMenu(const QPoint& pos);
    void showPlaylistMenu(const QPoint& pos);
    void showFolderMenu(const QPoint& pos);
    void onPlaylistListChanged(int row);
    void onFolderViewChanged(int row);
    void onSearchChanged(const QString& text);
    void onFolderDoubleClicked(QListWidgetItem* item);
    void onLyricTick();
    void onMediaError(QMediaPlayer::Error error);
    void onRowsMoved(const QModelIndex& parent, int start, int end,
        const QModelIndex& dest, int row);
    void onScanFinished();
    void onFolderScanFinished();

private:
    void loadMusicFromSettings();
    void startMusicScan();
    void startBackgroundRefresh();
    bool tryLoadScanCache();
    void refreshFolderMusic(const QString& path);
    // 后台线程扫一个文件夹；kind: 0=换成这个文件夹的列表 1=刷新并保持当前曲目 2=更换音乐文件夹
    void requestFolderScan(const QString& path, int kind, const QString& keepTrack = QString(),
                           qint64 keepPos = 0, bool keepPlaying = false);
    void refreshPlaylistView(const QStringList& paths);
    void rebuildPlaylistListView();
    void rebuildFolderView();
    void saveStateToRegistry();
    void restorePlayState();
    void loadVolumeFromSettings();
    void updateModeButton();
    // 播放/暂停、静音按钮只放图标，说明放 tooltip；图标随状态换
    void setPlayPauseUi(bool playing);
    void updateMuteBtnUi();
    void addDroppedUrls(const QList<QUrl>& urls);
    bool isAudioFile(const QString& suffix) const;
    void loadCustomPlaylists();
    void saveCustomPlaylists();
    QStringList collectMusicFromDir(const QString& path, bool recursive) const;
    void playPaths(const QStringList& paths, int startIdx);
    void addToCustomPlaylist(int globalIdx, const QString& listName);
    void moveFile(const QString& path);
    void renameFile(const QString& path);
    void renameCurrentSelected();
    void deleteFile(const QString& path);
    QString displayName(const QString& path) const;
    QString fixGarbledText(const QString& text) const;
    QString fileMetaLine(const QString& path) const;
    QStringList filterPaths(const QStringList& paths, const QString& key) const;
    void rebuildFromCurrentPaths();
    void loadLyrics(const QString& path);
    void addToQueue(const QString& path);
    void recordRecent(const QString& path);
    void saveRecent();
    void loadRecent();
    void exportM3U();
    void importM3U();
    void navigateFolder(const QString& path);
    void applyDragMode();

    QMediaPlayer* player;
    QMediaPlaylist* playlist;
    QPushButton* playPauseBtn;
    QPushButton* stopBtn;
    QPushButton* prevBtn;
    QPushButton* nextBtn;
    QPushButton* modeBtn;
    QPushButton* folderBtn;
    QPushButton* sorterBtn = nullptr;   // 音乐整理功能已屏蔽，见 .cpp 里的 kMusicSorterEnabled
    QPushButton* refreshBtn;
    QPushButton* muteBtn;
    QPushButton* addPlaylistBtn;
    QLabel* titleLabel;
    QLabel* timeLabel;
    QLabel* playlistTitle;
    QLabel* folderTitle;
    QLabel* coverLabel;
    QLabel* lyricLabel;
    QLabel* titleBarLabel;
    QPushButton* minBtn;
    QPushButton* closeBtn;
    QWidget* titleBar;
    QListWidget* playlistView;      // 右侧当前播放列表
    QListWidget* playlistListView;  // 左侧自定义播放列表
    QListWidget* folderView;        // 左侧文件夹浏览
    QSlider* positionSlider;
    QSlider* volumeSlider;
    QLineEdit* searchEdit;
    QTimer* lyricTimer;
    int lastVolume = 80;

    QMap<QString, QStringList> customPlaylists;  // 自定义播放列表名 -> 歌曲路径
    QString currentView;            // "all" / 自定义列表名 / 文件夹路径
    QStringList currentPaths;
    QString loadedRootPath;
    QString folderNavPath;          // 当前浏览的文件夹
    QStringList recentList;         // 最近播放（路径，上限 50）
    QMap<int, QString> lyricMap;    // 时间(ms) -> 歌词行

    QString restoreTrackPath;
    qint64 restorePosition = 0;
    bool restorePlay = false;
    bool positionRestored = false;
    QString lastLyricText;
    QPoint dragStartPos;
    bool dragging = false;
    bool geomRestored = false;
    int lastPlaylistRow = -1;   // 当前播放行缓存（避免全列表查找）
    QTimer* searchTimer = nullptr;
    qint64 lastRecentSave = 0;  // 最近播放写盘限流
    QString lastCoverPath;      // 封面缓存（避免重复文件检查）
    int errorCount = 0;         // 连续播放错误计数（熔断保护）
    QThread* scanThread = nullptr;      // 后台音乐库扫描线程（打开窗口不阻塞）
    mutable std::atomic<int> m_shortFiltered{0};  // 过滤掉的 30 秒内短音频计数
    int scanMode = 0;                   // 0=启动全量扫描(填充UI) 1=播放时后台刷新(静默写缓存)
    bool backgroundRefreshed = false;   // 本次会话是否已后台刷新过扫描缓存
    bool trayPlayPending = false;       // 托盘点了播放但列表尚未就绪（扫描中），完成后自动播放
    // 文件夹浏览 / 刷新 / 换目录的后台扫描（避免点大目录时界面卡住）
    QThread* folderScanThread = nullptr;
    int folderScanKind = 0;
    QString folderScanPath;
    QString folderScanKeepTrack;
    qint64 folderScanKeepPos = 0;
    bool folderScanKeepPlaying = false;
    QString pendingFolderScanPath;      // 扫描进行中又来请求：只记最后一次，当前完成后接着扫
    int pendingFolderScanKind = 0;
    QString pendingFolderScanKeepTrack;
    qint64 pendingFolderScanKeepPos = 0;
    bool pendingFolderScanKeepPlaying = false;
};

#endif // MUSICPLAYERWIDGET_H
