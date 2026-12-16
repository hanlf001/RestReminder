#ifndef REMOTECOMPUTERS_H
#define REMOTECOMPUTERS_H

#include <QString>
#include <QVector>

/** 一台可控电脑的配置 */
struct RemoteComputerInfo {
    QString name;       // 显示名称，如 "客厅电脑"
    QString host;       // IP 或计算机名
    QString mac;        // 网卡 MAC，用于网络唤醒
    QString user;       // 登录账号：RPC 管理员账号 / SSH 登录用户
    QString password;   // RPC 密码（内存中明文，落盘时 DPAPI 加密）；SSH 密钥登录不使用
    int wolPort = 9;    // WOL 端口

    // 控制通道："rpc" = Windows 远程管理 API；"ssh" = 远程 ssh.exe 执行 shutdown
    QString channel = QStringLiteral("ssh");
    int sshPort = 22;
    QString sshKeyPath; // SSH 私钥路径；为空则交给 ssh 默认 / ssh-agent

    bool isValid() const { return !name.trimmed().isEmpty() && !host.trimmed().isEmpty(); }
    bool useSsh() const { return channel.compare(QStringLiteral("ssh"), Qt::CaseInsensitive) == 0; }
};

/**
 * 电脑列表的持久化：JSON 文件，存放在 %APPDATA%\Rest Reminder\remote_computers.json
 * 密码字段用 Windows DPAPI（CryptProtectData）加密后 Base64 存放，仅本机当前用户可解密。
 */
class RemoteComputerStore {
public:
    static RemoteComputerStore& instance();

    QString filePath() const;

    /** 读取全部电脑；文件不存在或损坏时返回空列表 */
    QVector<RemoteComputerInfo> load();

    /** 覆盖保存全部电脑 */
    bool save(const QVector<RemoteComputerInfo>& computers);

    /** 按显示名称或 IP 查找，找不到返回 -1 */
    static int indexOf(const QVector<RemoteComputerInfo>& list, const QString& nameOrHost);

    // DPAPI 加解密（供界面复用）
    static QByteArray encrypt(const QByteArray& plain);
    static QByteArray decrypt(const QByteArray& cipher);

private:
    RemoteComputerStore() = default;
};

#endif // REMOTECOMPUTERS_H
