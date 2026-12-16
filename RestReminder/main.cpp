#include <QApplication>
#include <QSharedMemory>
#include <QMessageBox>
#include <QThread>
#include "RestReminder.h"
#include "UiKit.h"
#include "version.h"

int main(int argc, char* argv[]) {
    // 界面跟随 Windows 显示缩放（125% / 150%…）：样式表里的字号和控件尺寸都是按逻辑像素写的，
    // 设好缩放比例后字体、控件、图标一起变大。必须在创建 QApplication 之前做
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
    Ui::applyDisplayScaling();
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    app.setApplicationName("Rest Reminder");
    app.setApplicationVersion(QStringLiteral(APP_VERSION_STR));
    app.setWindowIcon(QIcon(":/RestReminder/Resources/icon.ico"));

    // 全程序统一的字体和基础样式（托盘菜单、消息框、标准按钮文字…）
    Ui::applyAppTheme();
    // 旧版记下的窗口大小在新比例下会偏大，第一次运行时清掉
    Ui::migrateWindowGeometry();
    // 运行中在 Windows 里改了显示缩放（或换了 DPI 不同的屏）时，按新比例重启自己
    Ui::followDisplayScaleChanges();

    // 单实例：第二个进程给出提示，而不是静默退出
    const QStringList args = app.arguments();
    const bool autoRestarted = args.contains(QStringLiteral("--restart"));   // 改显示缩放后由自己拉起来的
    QSharedMemory sharedMem("RestReminderApp");
    bool created = sharedMem.create(1);
    const int attempts = autoRestarted ? 50 : 12;   // 自动重启时多等几秒，好让上一个进程彻底退出
    for (int i = 0; i < attempts && !created; ++i) {
        if (sharedMem.error() != QSharedMemory::AlreadyExists)
            break;
        QThread::msleep(200);
        created = sharedMem.create(1);
    }
    if (!created && sharedMem.error() == QSharedMemory::AlreadyExists) {
        if (autoRestarted)
            return 0;   // 旧的那份还在跑，就让它继续，别弹框打扰
        QMessageBox::information(nullptr, QStringLiteral(APP_PRODUCT_NAME),
            QStringLiteral("RestReminder 已经在运行，请查看屏幕右下角的托盘图标。"));
        return 0;
    }

    RestReminder reminder;
    // 命令行开关（--music/--video/…）和“重启前开着的窗口”都可能要给，用 if 而不是 else if
    if (args.contains(QStringLiteral("--music")))
        reminder.showMusicPlayer();
    if (args.contains(QStringLiteral("--video")))
        reminder.showVideoPlayer();
    if (args.contains(QStringLiteral("--backup")))
        reminder.showBackupDialog();
    if (args.contains(QStringLiteral("--power")))
        reminder.showRemotePower();
    // 改显示缩放触发的重启：把重启前开着的窗口重新打开
    for (int i = 0; i + 1 < args.size(); ++i) {
        if (args.at(i) != QStringLiteral("--reopen"))
            continue;
        const QStringList tokens = args.at(i + 1).split(QLatin1Char(','), QString::SkipEmptyParts);
        for (const QString& token : tokens) {
            if (token == QLatin1String("music"))
                reminder.showMusicPlayer();
            else if (token == QLatin1String("video"))
                reminder.showVideoPlayer();
            else if (token == QLatin1String("vault"))
                reminder.showPasswordVault();
            else if (token == QLatin1String("backup"))
                reminder.showBackupDialog();
            else if (token == QLatin1String("power"))
                reminder.showRemotePower();
        }
    }
    return app.exec();
}
