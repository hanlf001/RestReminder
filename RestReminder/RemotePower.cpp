#include "RemotePower.h"

#include <QRegularExpression>
#include <QtDebug>

RemotePower::RemotePower(QObject* parent) : QObject(parent) {
    connect(&m_pingProcess,
            static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
            this, [this](int, QProcess::ExitStatus) {
        const QString s = QString::fromLocal8Bit(m_pingProcess.readAllStandardOutput());
        const bool online = s.contains(QStringLiteral("TTL="), Qt::CaseInsensitive);
        int latency = -1;
        const auto m = QRegularExpression(QStringLiteral("=([0-9]+)ms")).match(s);
        if (m.hasMatch())
            latency = m.captured(1).toInt();
        emit pingFinished(online, latency);
    });
}

RemotePower::~RemotePower() {
    releaseToken();
}

void RemotePower::releaseToken() {
    if (m_token) {
        CloseHandle(m_token);
        m_token = nullptr;
    }
}

// ---------------- 通道初始化 ----------------

bool RemotePower::connectSession(const RemoteComputerInfo& c, QString* errMessage) {
    auto fail = [errMessage](const QString& text) {
        if (errMessage)
            *errMessage = text;
        qWarning() << "远程通道建立失败:" << text;
        return false;
    };

    disconnectSession();

    // SSH 通道：每次调用 ssh.exe 都是独立会话，无需预先建立连接
    if (c.useSsh()) {
        if (c.host.isEmpty())
            return fail(QStringLiteral("SSH 通道缺少主机地址。"));
        if (c.user.isEmpty())
            return fail(QStringLiteral("SSH 通道缺少登录用户。"));
        m_host = c.host;
        return true;
    }

    // RPC 通道：先登录取得冒充令牌，再建立 IPC$ 会话
    if (c.user.isEmpty())
        return fail(QStringLiteral("未填写关机账号。"));

    // 解析账号：支持 计算机名\用户、域\用户、user@domain
    QString account = c.user.trimmed();
    QString domain;
    const int slash = account.indexOf(QLatin1Char('\\'));
    if (slash >= 0) {
        domain = account.left(slash);
        account = account.mid(slash + 1);
    }
    else if (account.contains(QLatin1Char('@'))) {
        domain.clear();                 // UPN 形式，域留空
    }
    else {
        domain = QStringLiteral(".");   // 本地账号
    }

    const std::wstring accountW = account.toStdWString();
    const std::wstring domainW = domain.toStdWString();
    const std::wstring pwdW = c.password.toStdWString();

    HANDLE token = nullptr;
    if (!LogonUserW(accountW.c_str(),
                    domainW.empty() ? nullptr : domainW.c_str(),
                    pwdW.c_str(),
                    LOGON32_LOGON_NEW_CREDENTIALS,
                    LOGON32_PROVIDER_WINNT50,
                    &token)) {
        const DWORD err = GetLastError();
        QString detail;
        switch (err) {
        case ERROR_LOGON_FAILURE:
            detail = QStringLiteral("用户名或密码错误(1326)。"); break;
        case ERROR_ACCOUNT_RESTRICTION:
            detail = QStringLiteral("账号限制(1327)：空密码账号默认禁止远程登录。"); break;
        case ERROR_ACCOUNT_DISABLED:
            detail = QStringLiteral("账号已被禁用(1331)。"); break;
        case ERROR_ACCOUNT_LOCKED_OUT:
            detail = QStringLiteral("账号已被锁定(1909)。"); break;
        case ERROR_PASSWORD_EXPIRED:
            detail = QStringLiteral("密码已过期(1330)。"); break;
        default:
            detail = QStringLiteral("登录失败，系统错误码 %1").arg(static_cast<int>(err));
        }
        return fail(detail);
    }
    m_token = token;

    const QString remote = QStringLiteral("\\\\") + c.host + QStringLiteral("\\IPC$");
    const std::wstring remoteW = remote.toStdWString();
    NETRESOURCEW nr;
    ZeroMemory(&nr, sizeof(nr));
    nr.dwType = RESOURCETYPE_ANY;
    nr.lpRemoteName = const_cast<LPWSTR>(remoteW.c_str());

    const DWORD st = WNetAddConnection2W(&nr, pwdW.c_str(),
                                         c.user.toStdWString().c_str(), 0);
    if (st != NO_ERROR) {
        QString detail;
        switch (st) {
        case ERROR_ACCESS_DENIED:
            detail = QStringLiteral("拒绝访问(5)：账号或密码错误，或没有远程访问权限。"); break;
        case ERROR_SESSION_CREDENTIAL_CONFLICT:
            detail = QStringLiteral("凭据冲突(1219)：已用另一个账号连过这台电脑，需重启本机或断开原会话。"); break;
        case ERROR_BAD_NETPATH:
            detail = QStringLiteral("网络路径不存在(53)：IP 不通或对方关闭了共享服务。"); break;
        case ERROR_BAD_NET_NAME:
            detail = QStringLiteral("找不到 IPC$ 共享(67)：对方未启用“文件和打印机共享”或防火墙拦截。"); break;
        default:
            detail = QStringLiteral("IPC$ 连接失败，系统错误码 %1").arg(static_cast<int>(st));
        }
        releaseToken();
        return fail(detail);
    }

    m_host = c.host;
    return true;
}

void RemotePower::disconnectSession() {
    if (!m_host.isEmpty()) {
        const QString remote = QStringLiteral("\\\\") + m_host + QStringLiteral("\\IPC$");
        const std::wstring remoteW = remote.toStdWString();
        WNetCancelConnection2W(remoteW.c_str(), 0, TRUE);
    }
    releaseToken();
    m_host.clear();
}

// ---------------- 执行 ----------------

bool RemotePower::execute(const RemoteComputerInfo& c, Action action, int delaySec,
                          bool force, QString& errMessage) {
    return c.useSsh() ? executeSsh(c, action, delaySec, force, errMessage)
                      : executeRpc(c, action, delaySec, force, errMessage);
}

bool RemotePower::executeSsh(const RemoteComputerInfo& c, Action action, int delaySec,
                             bool force, QString& errMessage) {
    QStringList args;
    if (!c.sshKeyPath.trimmed().isEmpty())
        args << QStringLiteral("-i") << c.sshKeyPath.trimmed();
    args << QStringLiteral("-o") << QStringLiteral("BatchMode=yes")
         << QStringLiteral("-o") << QStringLiteral("StrictHostKeyChecking=no")
         << QStringLiteral("-o") << QStringLiteral("ConnectTimeout=8")
         << QStringLiteral("-p") << QString::number(c.sshPort)
         << (c.user.trimmed().isEmpty() ? c.host : c.user.trimmed() + QStringLiteral("@") + c.host);

    QString remoteCmd;
    switch (action) {
    case Shutdown:
        remoteCmd = QStringLiteral("shutdown /s /t %1%2")
                        .arg(delaySec)
                        .arg(force ? QStringLiteral(" /f") : QString());
        break;
    case Reboot:
        remoteCmd = QStringLiteral("shutdown /r /t %1%2")
                        .arg(delaySec)
                        .arg(force ? QStringLiteral(" /f") : QString());
        break;
    case Abort:
        remoteCmd = QStringLiteral("shutdown /a");
        break;
    }
    args << remoteCmd;

    QProcess p;
    p.start(QStringLiteral("ssh.exe"), args);
    if (!p.waitForStarted(5000)) {
        errMessage = QStringLiteral("无法启动 ssh.exe：检查本机 OpenSSH 客户端是否安装。");
        return false;
    }
    p.waitForFinished(15000);

    const QString out = QString::fromLocal8Bit(p.readAllStandardOutput());
    const QString errOut = QString::fromLocal8Bit(p.readAllStandardError());
    const QString detail = errOut.trimmed().isEmpty() ? out.trimmed() : errOut.trimmed();

    if (p.exitCode() == 0)
        return true;

    // 取消关机时，1116 = 本来就没有待取消的关机，视为成功（无操作）
    if (action == Abort && p.exitCode() == 1116)
        return true;

    if (p.exitCode() == 255) {
        if (detail.contains(QStringLiteral("Permission denied"), Qt::CaseInsensitive))
            errMessage = QStringLiteral("SSH 认证失败：登录用户或私钥不被远程机接受。");
        else if (detail.contains(QStringLiteral("Connection timed out"), Qt::CaseInsensitive)
                 || detail.contains(QStringLiteral("Connection refused"), Qt::CaseInsensitive))
            errMessage = QStringLiteral("SSH 连接失败：端口不通，或远程机未开启 SSH 服务。");
        else
            errMessage = QStringLiteral("SSH 连接失败：%1").arg(detail);
    }
    else {
        errMessage = QStringLiteral("远程执行 shutdown 失败(退出码 %1)：%2")
                         .arg(p.exitCode()).arg(detail);
    }
    return false;
}

bool RemotePower::executeRpc(const RemoteComputerInfo& c, Action action, int delaySec,
                             bool force, QString& errMessage) {
    const std::wstring hostW = c.host.toStdWString();

    if (!m_token) {
        errMessage = QStringLiteral("尚未登录远程账号，请先在“修改”里填写关机账号和密码。");
        return false;
    }
    if (!ImpersonateLoggedOnUser(m_token)) {
        errMessage = QStringLiteral("切换到远程账号身份失败，系统错误码 %1")
                         .arg(static_cast<int>(GetLastError()));
        return false;
    }

    BOOL ok = FALSE;
    DWORD err = 0;
    if (action == Abort) {
        ok = AbortSystemShutdownW(const_cast<LPWSTR>(hostW.c_str()));
        err = GetLastError();
    }
    else {
        ok = InitiateSystemShutdownW(const_cast<LPWSTR>(hostW.c_str()),
                                     nullptr,
                                     static_cast<DWORD>(delaySec),
                                     force ? TRUE : FALSE,
                                     action == Reboot ? TRUE : FALSE);
        err = GetLastError();
    }
    RevertToSelf();

    if (ok)
        return true;

    switch (err) {
    case ERROR_ACCESS_DENIED:
        errMessage = QStringLiteral(
            "拒绝访问(5)：该账号在远程电脑上没有管理员权限。\n"
            "工作组环境下 Windows 默认会剥离本地账号的网络管理员权限；\n"
            "可改用 SSH 通道，或在远程电脑上放开 UAC 远程限制。");
        break;
    case ERROR_INVALID_COMPUTERNAME:
        errMessage = QStringLiteral("找不到远程电脑(1367)：IP / 计算机名错误。"); break;
    case ERROR_SHUTDOWN_IN_PROGRESS:
        errMessage = QStringLiteral("远程电脑已在关机过程中(1115)。"); break;
    default:
        errMessage = QStringLiteral("失败，系统错误码 %1").arg(static_cast<int>(err));
        break;
    }
    qWarning() << "RPC 远程指令失败:" << errMessage;
    return false;
}

void RemotePower::pingAsync(const QString& host) {
    if (m_pingProcess.state() != QProcess::NotRunning)
        return;
    m_pingProcess.start(QStringLiteral("ping"),
                        QStringList() << QStringLiteral("-n") << QStringLiteral("1")
                                      << QStringLiteral("-w") << QStringLiteral("1000") << host);
}
