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
    QSharedMemory sharedMem("RestReminderApp");
    bool created = sharedMem.create(1);
    for (int i = 0; i < 20 && !created; ++i) {
        // 改缩放触发的自动重启里，上一个进程可能还没把共享内存放掉，多试两秒再报“已经在运行”
        if (sharedMem.error() != QSharedMemory::AlreadyExists)
            break;
        QThread::msleep(150);
        created = sharedMem.create(1);
    }
    if (!created && sharedMem.error() == QSharedMemory::AlreadyExists) {
        QMessageBox::information(nullptr, QStringLiteral(APP_PRODUCT_NAME),
            QStringLiteral("RestReminder 已经在运行，请查看屏幕右下角的托盘图标。"));
        return 0;
    }

    RestReminder reminder;
    const QStringList args = app.arguments();
    if (args.contains(QStringLiteral("--music"))) {
        reminder.showMusicPlayer();
    }
    else if (args.contains(QStringLiteral("--video"))) {
        reminder.showVideoPlayer();
    }
    else if (args.contains(QStringLiteral("--backup"))) {
        reminder.showBackupDialog();
    }
    else if (args.contains(QStringLiteral("--power"))) {
        reminder.showRemotePower();
    }
    return app.exec();
}
