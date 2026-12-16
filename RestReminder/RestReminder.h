#ifndef RESTREMINDER_H
#define RESTREMINDER_H

#include <QWidget>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QPointer>

class MusicPlayerWidget;
class VideoPlayerWidget;
class PasswordVaultDialog;
class UpdateChecker;
class BackupDialog;
class RemotePowerDialog;
class QMenu;

class RestReminder : public QWidget {
    Q_OBJECT
public:
    explicit RestReminder(QWidget* parent = nullptr);
    void showMusicPlayer();
    void showVideoPlayer();
    void showPasswordVault();
    void showBackupDialog();   // 备份与恢复（内置 Kopia）
    void showRemotePower();    // 远程开关机（网络唤醒 / 远程关机重启）
    void setupAutoStart(bool force = false);   // 按设置项 autoStart 写入/删除开机启动项

protected:
    void closeEvent(QCloseEvent* event) override;
    bool nativeEvent(const QByteArray& eventType, void* message, long* result) override;

private slots:
    void showReminder();
    void onQuit();

private:
    void setupTrayIcon();
    void rebuildTrayMenu();    // 按设置项重建托盘右键菜单（设置保存后立即调用）
    void startReminderTimer();
    void restartReminderTimer();
    void pauseReminderTimer(bool bySystem = false);
    void resumeReminderTimer(bool bySystem = false);
    void setupIdleWatcher();   // 启动空闲检测定时器
    void checkIdleState();     // 检查系统空闲时长，自动暂停/恢复倒计时
    static qint64 systemIdleMs();  // 系统无键鼠操作的毫秒数
    void lockVaultNow();       // 锁屏/睡眠时调用，清空内存密钥
    void showAbout();          // 关于对话框：版本、开发者、许可与免责声明（GPLv3 §5(d) 要求可查）

    QTimer* reminderTimer = nullptr;
    QTimer* idleCheckTimer = nullptr;
    qint64 pausedRemainingMs = -1;
    qint64 lastIdleMs = 0;            // 上次检查到的系统空闲毫秒数，用于判断有无新输入
    int idlePauseMinutesCache = -1;   // 缓存 idlePauseMinutes（每 2 秒查一次注册表太浪费），-1 = 待读
    bool autoPausedBySystem = false;  // true 表示本次暂停是空闲自动触发，用户回来可自动恢复
    QSystemTrayIcon* trayIcon;
    QMenu* trayMenu = nullptr;
    MusicPlayerWidget* musicPlayerWidget = nullptr;
    VideoPlayerWidget* videoPlayerWidget = nullptr;   // 只保留一个视频窗口，关掉（自动销毁）后清空
    QPointer<PasswordVaultDialog> vaultDialog_;
    QPointer<BackupDialog> backupDialog_;
    QPointer<RemotePowerDialog> remotePowerDialog_;
    UpdateChecker* updater_ = nullptr;
};

#endif // RESTREMINDER_H
