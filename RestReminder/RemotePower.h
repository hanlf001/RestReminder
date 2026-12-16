#ifndef REMOTEPOWER_H
#define REMOTEPOWER_H

#include <QObject>
#include <QProcess>
#include <QString>

#include <windows.h>

#include "RemoteComputers.h"

/**
 * 远程关机 / 重启 / 取消关机
 *
 * 支持两种通道：
 *  - RPC：Windows 远程管理 API（InitiateSystemShutdown）。
 *    注意：RPC 走网络登录令牌，必须先用 LogonUser + ImpersonateLoggedOnUser
 *    冒充目标账号；工作组环境下还可能需要远程机放开 UAC 远程限制。
 *  - SSH：调用本机 OpenSSH 客户端 ssh.exe，在远程机上执行 shutdown 命令，
 *    不受 RPC 权限策略限制，前提是远程机开启了 SSH 服务且本机已授权私钥。
 */
class RemotePower : public QObject {
    Q_OBJECT
public:
    enum Action { Shutdown, Reboot, Abort };

    explicit RemotePower(QObject* parent = nullptr);
    ~RemotePower() override;

    /** 初始化通道；RPC 建立 IPC$ + 登录令牌，SSH 仅校验配置。失败时返回可读原因 */
    bool connectSession(const RemoteComputerInfo& c, QString* errMessage = nullptr);

    /** 断开通道，释放令牌 */
    void disconnectSession();

    /** 执行远程操作（需先 connectSession） */
    bool execute(const RemoteComputerInfo& c, Action action, int delaySec,
                 bool force, QString& errMessage);

    /** 异步 ping 一次，结果通过 pingFinished 返回 */
    void pingAsync(const QString& host);

signals:
    void pingFinished(bool online, int latencyMs);

private:
    bool executeRpc(const RemoteComputerInfo& c, Action action, int delaySec,
                    bool force, QString& errMessage);
    bool executeSsh(const RemoteComputerInfo& c, Action action, int delaySec,
                    bool force, QString& errMessage);
    void releaseToken();

    HANDLE m_token = nullptr;    // 冒充用的登录令牌
    QString m_host;
    QProcess m_pingProcess;
};

#endif // REMOTEPOWER_H
