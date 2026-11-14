#ifndef SETTINGSDIALOG_H
#define SETTINGSDIALOG_H

#include <QDialog>
#include <functional>

class QWidget;
class QLineEdit;
class QSpinBox;
class QSlider;
class QLabel;
class QTimer;
class QPushButton;
class QCheckBox;
class QKeySequenceEdit;

class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    explicit SettingsDialog(QWidget* parent = nullptr);
    void saveSettings();
    void loadSettings();
    // 设置"距离下次休息"剩余毫秒数的获取器；由主窗口传入
    void setRemainingTimeProvider(std::function<qint64()> provider);
    // 设置当前是否处于暂停状态（由主窗口在打开对话框时传入）
    void setPaused(bool paused);
    // 查询是否为空闲自动暂停（非手动暂停），用于显示暂停原因
    void setAutoPausedProvider(std::function<bool()> provider);
    // 查询当前是否暂停；对话框打开期间每秒同步一次，
    // 这样空闲自动暂停/恢复在对话框里也能实时反映
    void setPausedProvider(std::function<bool()> provider);

protected:
    // 关闭时记住窗口大小，下次打开时恢复
    void done(int r) override;

signals:
    void resetRequested();  // 点击"重置计时"时发出，由主窗口重启提醒计时器
    void pauseToggleRequested();  // 点击"暂停/开始"时发出，由主窗口切换暂停状态

private:
    QWidget* createReminderTab();
    QWidget* createMusicTab();
    QWidget* createVideoTab();
    QWidget* createVaultTab();
    QWidget* createTrayTab();

    void refreshRemainingTime();
    void updatePauseButtonText();

    QSpinBox* intervalSpinBox;
    QSpinBox* restSpinBox;
    QSpinBox* idlePauseSpinBox;
    QLineEdit* musicPathEdit;
    QSlider* musicVolumeSlider;
    QLabel* musicVolumeLabel;
    QSlider* videoVolumeSlider;
    QLabel* videoVolumeLabel;
    QLabel* remainingTimeLabel;
    QPushButton* resetBtn;
    QPushButton* pauseBtn;
    QTimer* refreshTimer;
    std::function<qint64()> remainingProvider;
    std::function<bool()> autoPausedProvider;
    std::function<bool()> pausedProvider;
    bool paused = false;

    QLineEdit* vaultPathEdit = nullptr;
    QCheckBox* autoStartCheck = nullptr;
    QLineEdit* restImageDirEdit = nullptr;   // 休息图片目录（留空=用内置图）
    QKeySequenceEdit* exitHotkeyEdit = nullptr;  // 全屏提醒强制退出快捷键
    QCheckBox* menuQuickPlayCheck = nullptr;     // 托盘菜单：快捷播放音乐
    QCheckBox* menuMusicCheck = nullptr;         // 托盘菜单：音乐播放器
    QCheckBox* menuVideoCheck = nullptr;         // 托盘菜单：视频播放器
    QCheckBox* menuVaultCheck = nullptr;         // 托盘菜单：密码库
    QCheckBox* menuUpdateCheck = nullptr;        // 托盘菜单：检查更新
};

#endif // SETTINGSDIALOG_H
