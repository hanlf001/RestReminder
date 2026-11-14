#ifndef UPDATECHECKER_H
#define UPDATECHECKER_H

#include <QObject>
#include <QString>

class QWidget;
class QThread;

// 自动更新：读取服务器上的 version.json，比对版本号，下载安装包并静默调起安装程序。
// 网络层用 Windows 自带的 WinHTTP，不依赖 Qt 的 OpenSSL 运行库，也不占用 Qt5Network 模块。
class UpdateChecker : public QObject {
    Q_OBJECT
public:
    explicit UpdateChecker(QWidget* window, QObject* parent = nullptr);
    ~UpdateChecker() override;

    // 启动后延迟调用：没配置更新地址就直接跳过，任何失败都不打扰用户
    void checkAtStartup();
    // 托盘菜单"检查更新"：无论成功失败都给反馈
    void checkManually();

private:
    void check(bool silent);
    void handleManifest(bool ok, const QString& body, const QString& error, bool silent);
    void downloadAndInstall(const QString& version, const QString& url,
                            const QString& sha256, const QString& notes);
    void installAndRestart(const QString& filePath);

    QWidget* window_;
    QThread* thread_ = nullptr;
    bool busy_ = false;
};

#endif // UPDATECHECKER_H
