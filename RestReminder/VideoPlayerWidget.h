#ifndef VIDEOPLAYERWIDGET_H
#define VIDEOPLAYERWIDGET_H

#include <QWidget>
#include "MpvWidget.h"
#include <QStringList>
#include <QList>
#include <atomic>
#include <memory>

class QPushButton;
class QThread;
class QSlider;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QLineEdit;
class QMouseEvent;
class QKeyEvent;
class QPoint;

class VideoPlayerWidget : public QWidget {
    Q_OBJECT
public:
    explicit VideoPlayerWidget(QWidget* parent = nullptr);
    ~VideoPlayerWidget() override;

protected:
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    bool eventFilter(QObject* obj, QEvent* ev) override;

private slots:
    void openFolder();
    void playPause();
    void nextVideo();
    void prevVideo();
    void stopPlay();
    void toggleFullscreen();
    void toggleMute();
    void toggleLeftPanel();
    void hideFullscreenControls();
    void cyclePlayMode();
    void cycleSpeed();
    void onGlReady();
    void updatePosition(qint64 pos);
    void updateDuration(qint64 dur);
    void updateVolume(int v);
    void onFolderViewChanged(int row);
    void onFolderDoubleClicked(QListWidgetItem* item);
    void updateTitle();

private:
    void setupUi();
    void rebuildFolderView();
    void navigateFolder(const QString& path);
    void playPaths(const QStringList& paths, int startIdx);
    int playlistIndex() const;
    bool playlistHasMore() const;
    void playPauseBtnIdle();
    void setPlayPauseUi(bool playing);   // 播放/暂停按钮的图标和说明
    void updateMuteBtnUi();              // 静音按钮的图标（静音 ↔ 有声）
    QString displayName(const QString& path) const;
    QString fileMetaLine(const QString& path) const;
    bool isVideoFile(const QString& suffix) const;
    void loadVolumeFromSettings();
    void saveGeometry();
    void restoreGeometry();
    QString formatTime(qint64 ms) const;
    void showFullscreenControls();
    void restartControlsHideTimer();
    void seekRelative(qint64 deltaMs, bool repeat);
    void playAt(int idx);
    void playRandom();
    void loadPlayModeFromSettings();
    void applyPlayModeUI();
    void restoreLastSession();
    void showAudioTrackMenu(const QPoint& gpos);
    QString displayTrackName(const MpvWidget::AudioTrack& t) const;
    void loadSpeedFromSettings();
    void applySpeedUI();

    MpvWidget* player;

    QWidget* titleBar;
    QLabel* titleBarLabel;
    QPushButton* panelBtn;      // 显示/隐藏左侧列表
    QPushButton* minBtn;
    QPushButton* closeBtn;

    QListWidget* folderView;      // 左侧文件夹导航
    QWidget* leftBox;
    QWidget* infoRowWidget;
    QWidget* ctrlRowWidget;

    QPushButton* openFolderBtn;
    QPushButton* prevBtn;
    QPushButton* playBtn;
    QPushButton* nextBtn;
    QPushButton* stopBtn;
    QPushButton* fullscreenBtn;
    QPushButton* muteBtn;
    QPushButton* modeBtn;         // 顺序/循环/随机
    QPushButton* speedBtn;        // 倍速
    QSlider* positionSlider;
    QSlider* volumeSlider;
    QLabel* timeLabel;
    QLabel* titleLabel;

    QStringList currentPaths;     // 当前播放列表（视频路径）
    QString folderNavPath;        // 当前导航目录
    QString currentView;
    enum class PlayMode { Order, Loop, Shuffle };
    PlayMode playMode = PlayMode::Order;
    int currentIndex = -1;        // 当前播放列表中的位置（不依赖 mpv 异步状态）
    int lastVolume = 80;
    bool fullscreen = false;
    QRect _normalGeo;
    bool _normalGeoValid = false;
    QPoint _dragOffset;          // 标题栏拖动偏移
    bool _dragging = false;      // 是否正在拖动窗口
    QTimer* controlsHideTimer = nullptr;   // 全屏时控制条自动隐藏
    QTimer* volumeSaveTimer = nullptr;     // 音量写入节流
    qint64 _lastSeekTarget = -1;           // 上次跳转目标（支持长按连续跳转）
    qint64 _pendingSeek = -1;              // 恢复会话时待跳转的位置（等待媒体加载完成）
    int speedIndex = 0;                    // 当前倍速档位
    QTimer* singleClickTimer = nullptr;    // 单击延迟判断（区分单击暂停与双击全屏）
    bool clickPending = false;
    bool restorePending = true;            // 会话恢复待执行（等 GL 就绪）
    // 左侧列表在后台线程里扫：编号用来丢弃过期结果，标记让作废的扫描提前收工
    quint64 folderScanGen = 0;
    QThread* folderScanThread = nullptr;
    std::shared_ptr<std::atomic_bool> folderScanCancel;
    QStringList folderVideos;             // 当前文件夹（含所有子文件夹）里全部能播的视频
    bool playAfterScan = false;           // 列表扫完后开始播放（进入新文件夹时，从第一个视频播起）
    bool adoptScanPlaylist = false;       // 列表扫完后把播放列表换成整个文件夹的（恢复上次播放时视频已在播）
};

#endif // VIDEOPLAYERWIDGET_H
