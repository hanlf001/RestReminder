#include "RestReminder.h"
#include "version.h"

#include <QMenu>
#include <QMessageBox>
#include <QSettings>
#include <QTimer>
#include <QApplication>
#include <QAction>
#include <QCloseEvent>
#include <QIcon>
#include <QCoreApplication>
#include <QVBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <ReminderWindow.h>
#include "SettingsDialog.h"
#include "MusicPlayer.h"
#include <MusicPlayerWidget.h>
#include <VideoPlayerWidget.h>
#include "CryptoVault.h"
#include "MasterPasswordDialog.h"
#include "PasswordVaultDialog.h"
#include "UpdateChecker.h"
#include "BackupDialog.h"

// Windows 系统事件监听（锁屏 / 睡眠）
#include <windows.h>
#include <wtsapi32.h>
#ifndef WM_WTSSESSION_CHANGE
#define WM_WTSSESSION_CHANGE 0x02B1
#endif
#ifndef WTS_SESSION_LOCK
#define WTS_SESSION_LOCK 0x7
#endif
#ifndef WTS_SESSION_UNLOCK
#define WTS_SESSION_UNLOCK 0x8
#endif
#ifndef PBT_APMSUSPEND
#define PBT_APMSUSPEND 0x0004
#endif

RestReminder::RestReminder(QWidget* parent) : QWidget(parent) {
    setupTrayIcon();
    setupAutoStart();
    startReminderTimer();
    setupIdleWatcher();   // 电脑长时间无人操作时自动暂停倒计时

    // 自动更新：启动 15 秒后静默检查一次（没配置更新地址时内部会直接跳过）
    updater_ = new UpdateChecker(this, this);
    QTimer::singleShot(15000, this, [this]() {
        if (updater_)
            updater_->checkAtStartup();
    });

    // 强制创建原生窗口句柄，用于接收系统广播消息（锁屏/睡眠）
    winId();
    WTSRegisterSessionNotification(reinterpret_cast<HWND>(winId()),
                                   NOTIFY_FOR_THIS_SESSION);

    hide(); // 隐藏主窗口
}

void RestReminder::closeEvent(QCloseEvent* event) {
    event->ignore();
    hide();
}

void RestReminder::showReminder() {
    // 暂停状态下即使收到超时事件也不弹出提醒（防御残留的 timeout 事件）
    if (pausedRemainingMs >= 0)
        return;

    // 休息弹窗期间停掉主计时器：休息这段时间不计入下一轮工作时间。
    // 无论窗口是自然倒计时结束，还是被快捷键强制退出，restFinished 里都会
    // 重新从头开始完整一轮，避免退出后沿用旧剩余时间、很快又弹提醒。
    if (reminderTimer && reminderTimer->isActive())
        reminderTimer->stop();

    ReminderWindow* window = new ReminderWindow();
    window->showFullScreen();
    window->activateWindow();
    window->raise();
    connect(window, &ReminderWindow::restFinished, this, [this]() {
        if (musicPlayerWidget && musicPlayerWidget->isVisible()) {
            musicPlayerWidget->pauseForRest();
        }
        // 一轮休息完成：清掉可能残留的暂停状态，从头计完整间隔。
        // 休息窗能弹出说明进入时并非暂停态，这里清残留不会破坏"手动暂停不被自动恢复"。
        pausedRemainingMs = -1;
        autoPausedBySystem = false;
        restartReminderTimer();
    });
}

void RestReminder::onQuit() {
    WTSUnRegisterSessionNotification(reinterpret_cast<HWND>(winId()));
    trayIcon->hide();
    QApplication::quit();
}

void RestReminder::showAbout() {
    QString text = QStringLiteral(
        "<h3>RestReminder %1</h3>"
        "<p>休息提醒 · 音乐与视频播放 · 本地密码库 · 文件备份</p>"
        "<p>开发者：%2<br>%3</p>"
        "<p>本程序以 GNU GPL v3.0 发布，附带完整源代码，"
        "按现状提供且不附带任何担保。</p>"
        "<p>第三方组件：Qt（LGPL-3.0）、libmpv（GPL-2.0-or-later）、"
        "Kopia（Apache-2.0）。许可证全文与第三方声明见程序目录下的 "
        "licenses 文件夹与 THIRD-PARTY-NOTICES.md。</p>"
        "<p>密码库与备份仓库都只保存在本机，密码均无法找回："
        "密码库请自行备份 vault.dat；备份仓库密码一旦忘记，"
        "历史快照将无法解密。</p>")
        .arg(QStringLiteral(APP_VERSION_STR),
             QStringLiteral(APP_COMPANY_NAME),
             QStringLiteral(APP_COPYRIGHT));

    // APP_REPO_URL 目前可能为空，用 fromLatin1 而不是 QStringLiteral（后者不支持空串）
    const QString repoUrl = QString::fromLatin1(APP_REPO_URL);
    if (!repoUrl.isEmpty()) {
        text += QStringLiteral("<p>项目地址：<a href=\"%1\">%1</a></p>").arg(repoUrl);
        text += QStringLiteral("<p>许可证全文：<a href=\"%1/blob/main/LICENSE\">LICENSE</a></p>")
                    .arg(repoUrl);
    }

    QMessageBox box(QMessageBox::NoIcon, QStringLiteral("关于 RestReminder"), text,
                    QMessageBox::Ok, this);
    QIcon icon = QApplication::windowIcon();
    if (!icon.isNull())
        box.setIconPixmap(icon.pixmap(64, 64));
    box.exec();
}

void RestReminder::setupTrayIcon() {
    trayIcon = new QSystemTrayIcon(this);
    trayIcon->setIcon(QApplication::windowIcon());
    trayIcon->show();
    rebuildTrayMenu();
}

// 按设置里的勾选项重建托盘右键菜单。设置保存后立即调用，改完马上生效。
// "设置""关于""退出"始终保留，否则隐藏后用户无法再回到设置界面。
void RestReminder::rebuildTrayMenu() {
    if (!trayIcon)
        return;

    QSettings settings("MyCompany", "RestReminderApp");
    const bool showQuickPlay = settings.value("menuShowQuickPlay", true).toBool();
    const bool showMusic = settings.value("menuShowMusic", true).toBool();
    const bool showVideo = settings.value("menuShowVideo", true).toBool();
    const bool showVault = settings.value("menuShowVault", true).toBool();
    const bool showBackup = settings.value("menuShowBackup", true).toBool();
    const bool showUpdate = settings.value("menuShowUpdate", true).toBool();

    QMenu* menu = new QMenu(this);

    // 托盘快捷播放：不打开播放器窗口，直接在后台播放/暂停
    if (showQuickPlay) {
        QAction* playMusicAction = new QAction(QStringLiteral("播放音乐"), menu);
        connect(playMusicAction, &QAction::triggered, this, [this, playMusicAction]() {
            if (!musicPlayerWidget) {
                musicPlayerWidget = new MusicPlayerWidget();  // 构造不显示窗口
                // 上次关闭播放器时若正在播放，构造时会自动续播；否则手动开始
                if (!musicPlayerWidget->isPlayingNow()) {
                    musicPlayerWidget->togglePlayFromTray();
                }
            }
            else {
                musicPlayerWidget->togglePlayFromTray();
            }
            playMusicAction->setText(musicPlayerWidget->isPlayingNow()
                ? QStringLiteral("暂停音乐") : QStringLiteral("播放音乐"));
        });
        connect(menu, &QMenu::aboutToShow, this, [this, playMusicAction]() {
            bool playing = musicPlayerWidget && musicPlayerWidget->isPlayingNow();
            playMusicAction->setText(playing ? QStringLiteral("暂停音乐") : QStringLiteral("播放音乐"));
        });
        menu->addAction(playMusicAction);
    }

    if (showMusic) {
        QAction* musicAction = new QAction(QStringLiteral("音乐播放器"), menu);
        connect(musicAction, &QAction::triggered, this, [this]() {
            showMusicPlayer();
        });
        menu->addAction(musicAction);
    }

    if (showVideo) {
        QAction* videoAction = new QAction(QStringLiteral("视频播放器"), menu);
        connect(videoAction, &QAction::triggered, this, [this]() {
            showVideoPlayer();
        });
        menu->addAction(videoAction);
    }

    if (showVault) {
        QAction* vaultAction = new QAction(QStringLiteral("密码库"), menu);
        connect(vaultAction, &QAction::triggered, this, [this]() {
            showPasswordVault();
        });
        menu->addAction(vaultAction);
    }

    if (showBackup) {
        QAction* backupAction = new QAction(QStringLiteral("备份与恢复"), menu);
        connect(backupAction, &QAction::triggered, this, [this]() {
            showBackupDialog();
        });
        menu->addAction(backupAction);
    }

    QAction* settingsAction = new QAction(QStringLiteral("设置"), menu);
    connect(settingsAction, &QAction::triggered, this, [this]() {
        SettingsDialog dlg;
        dlg.setRemainingTimeProvider([this]() -> qint64 {
            if (pausedRemainingMs >= 0)
                return pausedRemainingMs;
            return reminderTimer ? reminderTimer->remainingTime() : 0;
        });
        dlg.setPaused(pausedRemainingMs >= 0);
        dlg.setAutoPausedProvider([this]() { return autoPausedBySystem; });
        dlg.setPausedProvider([this]() { return pausedRemainingMs >= 0; });
        connect(&dlg, &SettingsDialog::resetRequested, this, [this]() {
            pausedRemainingMs = -1;  // 重置时清除暂停状态，从头开始计时
            autoPausedBySystem = false;
            restartReminderTimer();
        });
        connect(&dlg, &SettingsDialog::pauseToggleRequested, this, [this]() {
            if (pausedRemainingMs >= 0)
                resumeReminderTimer();
            else
                pauseReminderTimer();
        });
        if (dlg.exec() == QDialog::Accepted) {
            dlg.saveSettings();
            setupAutoStart();      // 自启开关改动后立即生效，不用等下次启动
            restartReminderTimer();
            rebuildTrayMenu();     // 托盘菜单勾选项改动立即生效，不用重启程序
        }
    });
    menu->addAction(settingsAction);

    if (showUpdate) {
        QAction* updateAction = new QAction(QStringLiteral("检查更新"), menu);
        connect(updateAction, &QAction::triggered, this, [this]() {
            if (updater_)
                updater_->checkManually();
        });
        menu->addAction(updateAction);
    }

    menu->addSeparator();
    QAction* aboutAction = new QAction(QStringLiteral("关于 RestReminder"), menu);
    connect(aboutAction, &QAction::triggered, this, &RestReminder::showAbout);
    menu->addAction(aboutAction);

    QAction* quitAction = new QAction(QStringLiteral("退出"), menu);
    connect(quitAction, &QAction::triggered, this, &RestReminder::onQuit);
    menu->addAction(quitAction);

    // 替换旧菜单；旧菜单由 this 托管，延迟删除避免悬挂引用
    QMenu* previous = trayMenu;
    trayMenu = menu;
    trayIcon->setContextMenu(trayMenu);
    if (previous)
        previous->deleteLater();
}

void RestReminder::setupAutoStart() {
    QSettings appSettings(QStringLiteral("MyCompany"), QStringLiteral("RestReminderApp"));
    const bool enabled = appSettings.value(QStringLiteral("autoStart"), true).toBool();

    QSettings runKey("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run",
        QSettings::NativeFormat);

    // 用户关掉自启时，把注册表里的启动项删掉，不能只是不写
    if (!enabled) {
        runKey.remove(QStringLiteral("RestReminder"));
        return;
    }

    QString appPath = QCoreApplication::applicationFilePath();
    appPath.replace("/", "\\");
    runKey.setValue(QStringLiteral("RestReminder"), "\"" + appPath + "\"");
}

void RestReminder::startReminderTimer() {
    if (!reminderTimer) {
        reminderTimer = new QTimer(this);
        connect(reminderTimer, &QTimer::timeout, this, &RestReminder::showReminder);
    }
    restartReminderTimer();
}

void RestReminder::restartReminderTimer() {
    if (!reminderTimer)
        return;

    QSettings settings("MyCompany", "RestReminderApp");
    int interval = settings.value("interval", 60).toInt();  // 单位:分钟
    // 下限保护：配置非法或为 0 时回退默认 60 分钟，避免 start(0) 让计时器空转连发
    if (interval < 1)
        interval = 60;
    const qint64 intervalMs = static_cast<qint64>(interval) * 60 * 1000;

    // 暂停中：保存设置不应偷偷恢复计时，保持暂停，只按新间隔约束冻结的剩余时间
    if (pausedRemainingMs >= 0) {
        if (pausedRemainingMs > intervalMs)
            pausedRemainingMs = intervalMs;
        if (reminderTimer->isActive())
            reminderTimer->stop();
        return;
    }

    if (reminderTimer->isActive()) {
        reminderTimer->stop();
    }
    reminderTimer->start(static_cast<int>(intervalMs));
}

void RestReminder::pauseReminderTimer(bool bySystem) {
    if (!reminderTimer || pausedRemainingMs >= 0)
        return;
    if (!reminderTimer->isActive())
        return;
    pausedRemainingMs = reminderTimer->remainingTime();
    reminderTimer->stop();
    autoPausedBySystem = bySystem;  // 记录暂停原因：手动还是空闲自动
}

void RestReminder::resumeReminderTimer(bool bySystem) {
    if (!reminderTimer || pausedRemainingMs < 0)
        return;
    // 自动恢复只针对"空闲自动暂停"；手动暂停必须由用户自己点"开始"
    if (bySystem && !autoPausedBySystem)
        return;
    qint64 ms = pausedRemainingMs;
    pausedRemainingMs = -1;
    autoPausedBySystem = false;
    // 下限保护：暂停瞬间剩余时间可能已接近 0，start(0) 会让计时器以 0 间隔空转连发；
    // 不足 1 秒按 1 秒计，避免恢复后立刻连续触发提醒。
    if (ms < 1000)
        ms = 1000;
    reminderTimer->start(static_cast<int>(ms));
}

void RestReminder::setupIdleWatcher() {
    idleCheckTimer = new QTimer(this);
    idleCheckTimer->setInterval(2000);  // 每 2 秒检查一次系统空闲时长
    connect(idleCheckTimer, &QTimer::timeout, this, &RestReminder::checkIdleState);
    idleCheckTimer->start();
}

qint64 RestReminder::systemIdleMs() {
    LASTINPUTINFO lii;
    lii.cbSize = sizeof(LASTINPUTINFO);
    lii.dwTime = 0;
    if (!GetLastInputInfo(&lii))
        return 0;

    // dwTime 是 32 位 tick（约 49.7 天回绕），用低 32 位相减并处理回绕
    qint64 nowLow = static_cast<qint64>(GetTickCount64() & 0xFFFFFFFFULL);
    qint64 last = static_cast<qint64>(lii.dwTime);
    qint64 diff = nowLow - last;
    if (diff < 0)
        diff += 0x100000000LL;
    return diff;
}

void RestReminder::checkIdleState() {
    QSettings settings("MyCompany", "RestReminderApp");
    int idleMinutes = settings.value("idlePauseMinutes", 10).toInt();

    const qint64 idleMs = systemIdleMs();
    // idle 只会随时间增长，本次读数比上次小说明出现了新的键鼠输入。
    // 不能只看"idle 很小"：检查间隔 2 秒，用户只动一下鼠标时，
    // 检查可能落在输入后 1.8 秒，此时 idle 已超过 1.5 秒门槛，会永远等不到恢复。
    const bool newInput = (idleMs < lastIdleMs) || (idleMs < 1000);
    lastIdleMs = idleMs;

    // 0 = 关闭该功能；若当前正是自动暂停造成的暂停，立即恢复正常计时
    if (idleMinutes <= 0) {
        if (autoPausedBySystem)
            resumeReminderTimer(true);
        return;
    }

    const qint64 thresholdMs = static_cast<qint64>(idleMinutes) * 60 * 1000;

    if (idleMs >= thresholdMs) {
        // 超过设定时长无键鼠操作：自动暂停（已经暂停则保持原状态）
        if (pausedRemainingMs < 0)
            pauseReminderTimer(true);
    } else if (pausedRemainingMs >= 0 && autoPausedBySystem && newInput) {
        // 有新输入，且是空闲自动暂停：自动继续
        resumeReminderTimer(true);
    }
}

void RestReminder::showMusicPlayer() {
    if (!musicPlayerWidget) {
        musicPlayerWidget = new MusicPlayerWidget();
    }
    musicPlayerWidget->show();
    musicPlayerWidget->raise();
    musicPlayerWidget->activateWindow();
}

void RestReminder::showVideoPlayer() {
    VideoPlayerWidget* videoWidget = new VideoPlayerWidget();
    videoWidget->setAttribute(Qt::WA_DeleteOnClose);
    videoWidget->show();
    videoWidget->raise();
    videoWidget->activateWindow();
}

void RestReminder::showPasswordVault() {
    CryptoVault& vault = CryptoVault::instance();

    if (!vault.isUnlocked()) {
        // 首次使用 / 锁屏后 / 重启后：需要主密码
        bool needSetup = !vault.vaultExists();
        MasterPasswordDialog dlg(needSetup, this);
        if (dlg.exec() != QDialog::Accepted) return;

        QString pw = dlg.password();
        bool ok = false;
        if (needSetup) {
            ok = vault.create(pw);
            if (!ok) {
                QMessageBox::warning(this, QStringLiteral("错误"),
                    QStringLiteral("创建密码库失败，文件可能已存在。"));
                return;
            }
        } else {
            ok = vault.unlock(pw);
            if (!ok) {
                QMessageBox::warning(this, QStringLiteral("错误"),
                    QStringLiteral("主密码不正确，或密码库文件已损坏。"));
                return;
            }
        }
        // 立即清掉 QString 里的密码
        pw.clear();
    }

    // 已解锁，打开主窗口
    if (!vaultDialog_) {
        vaultDialog_ = new PasswordVaultDialog(this);
        // 外部锁仓时（比如密码库窗口开着时锁屏），vaultDialog 自己会 close
    }
    vaultDialog_->show();
    vaultDialog_->raise();
    vaultDialog_->activateWindow();
}

void RestReminder::lockVaultNow() {
    CryptoVault& vault = CryptoVault::instance();
    if (vault.isUnlocked()) {
        vault.lock();   // 会发出 locked 信号，PasswordVaultDialog 收到后自己关闭
    }
}

// 备份与恢复：复用 Kopia 内核（kopia.exe + 本机回环 API），窗口只开一个
void RestReminder::showBackupDialog() {
    if (!backupDialog_) {
        backupDialog_ = new BackupDialog(this);
        backupDialog_->setAttribute(Qt::WA_DeleteOnClose, false);
    }
    backupDialog_->show();
    backupDialog_->raise();
    backupDialog_->activateWindow();
}

bool RestReminder::nativeEvent(const QByteArray& eventType, void* message, long* result) {
    MSG* msg = reinterpret_cast<MSG*>(message);
    if (msg && msg->message == WM_WTSSESSION_CHANGE) {
        if (msg->wParam == WTS_SESSION_LOCK) {
            lockVaultNow();
        }
    } else if (msg && msg->message == WM_POWERBROADCAST) {
        if (msg->wParam == PBT_APMSUSPEND) {
            lockVaultNow();
        }
    }
    return QWidget::nativeEvent(eventType, message, result);
}
