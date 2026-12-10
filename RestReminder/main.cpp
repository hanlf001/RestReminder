#include <QApplication>
#include <QSharedMemory>
#include <QMessageBox>
#include "RestReminder.h"
#include "version.h"

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    app.setApplicationName("Rest Reminder");
    app.setApplicationVersion(QStringLiteral(APP_VERSION_STR));
    app.setWindowIcon(QIcon(":/RestReminder/Resources/icon.ico"));

    // 单实例：第二个进程给出提示，而不是静默退出
    QSharedMemory sharedMem("RestReminderApp");
    if (!sharedMem.create(1) && sharedMem.error() == QSharedMemory::AlreadyExists) {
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
    return app.exec();
}
