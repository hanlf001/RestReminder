#ifndef UPDATECHECKER_H
#define UPDATECHECKER_H

#include <QObject>
#include <QPointer>
#include <QString>
#include <atomic>
#include <memory>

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
    // 手动检查（设置 →「软件更新」）：无论成功失败都给反馈。
    // window 是结果弹窗挂靠的窗口；它中途被关掉时，弹窗自动改挂主窗口
    void checkManually(QWidget* window = nullptr);
    // 是否正在检查，或正在下载安装包
    bool isBusy() const { return busy_; }

signals:
    // 一次检查 / 下载开始（true）和结束（false）
    void busyChanged(bool busy);

private:
    void check(bool silent, QWidget* window);
    // 本轮检查的结果弹窗挂在这个窗口上：发起检查的窗口（比如设置窗口）已经关了就退回主窗口
    QWidget* dialogParent() const;
    void handleManifest(bool ok, const QString& body, const QString& error, bool silent);
    void downloadAndInstall(const QString& version, const QString& url,
                            const QString& sha256, const QString& notes);
    void installAndRestart(const QString& filePath);

    QWidget* window_;
    QPointer<QWidget> flowWindow_;     // 本轮检查的结果弹窗挂在这个窗口上；发起检查的窗口已经关了就退回主窗口
    QThread* thread_ = nullptr;
    std::shared_ptr<std::atomic_bool> exitFlag_;   // 析构时置位：后台线程看到后尽快收手，不再碰已销毁的对象
    bool busy_ = false;                // 正在检查，或正在下载安装包
};

#endif // UPDATECHECKER_H
