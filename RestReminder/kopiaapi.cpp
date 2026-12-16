#include "kopiaapi.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QJsonArray>
#include <QJsonValue>
#include <QNetworkRequest>
#include <QNetworkCookieJar>
#include <QTimer>
#include <QDateTime>
#include <QUrl>
#include <QUrlQuery>
#include <QRegularExpression>
#include <QDirIterator>
#include <QSettings>
#include <QElapsedTimer>
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>

#ifdef Q_OS_WIN
#include <windows.h>
#include <tlhelp32.h>
#endif

static void logx(const QString &m);

// 找 kopia.exe，不写死任何目录，工程搬到哪儿都能跑：
//   1) 程序同目录 —— 安装包 / 绿色版的布局；
//   2) 从程序目录逐级往上找 ThirdParty/kopia/kopia.exe —— 在源码树里直接编译运行的布局
//      （exe 在 <工程>\x64\Release 下，离工程根两层）。
// 都没有就返回空串，由 ensureServer() 报错。
static QString locateKopiaExe()
{
    QString dir = QDir(QCoreApplication::applicationDirPath()).absolutePath();
    for (int level = 0; level < 8; ++level) {
        const QString beside = dir + QLatin1String("/kopia.exe");
        if (QFileInfo::exists(beside)) return beside;
        const QString inTree = dir + QLatin1String("/ThirdParty/kopia/kopia.exe");
        if (QFileInfo::exists(inTree)) return inTree;

        const QString parent = QDir::cleanPath(QFileInfo(dir).absolutePath());
        if (parent == dir) break;   // 到盘符根目录了
        dir = parent;
    }
    return QString();
}

KopiaApi::KopiaApi(QObject *parent) : QObject(parent)
{
    // 服务只监听回环地址，密码每次启动随机生成，不落盘
    m_serverUser = QStringLiteral("kopia");
    m_serverPass = QUuid::createUuid().toString().remove(QLatin1Char('{')).remove(QLatin1Char('}'));
    logx(QStringLiteral("服务密码 ") + m_serverPass);   // 仅本机回环，调试用

    m_nam.setCookieJar(new QNetworkCookieJar(this));   // 自动保存会话 Cookie

    m_kopiaExe = locateKopiaExe();
}

// ---------------------------------------------------------------- 基础状态

void KopiaApi::setServerReady(bool v)
{
    if (m_serverReady == v) return;
    m_serverReady = v;
    // 服务最终还是起来了（启动慢，超时的提示已经报出去了），撤掉失败状态
    if (v && serverFailed()) setServerError(QString());
    emit serverReadyChanged();
}

// 备份服务起不来（kopia.exe 缺失、进程拉不起、启动超时）：记下原因，
// 界面据此把“启动中”换成失败提示，之后的请求也带上这个原因
void KopiaApi::setServerError(const QString &e)
{
    m_serverError = e;
    setError(e);
    emit serverFailedChanged();
}

// 服务地址还没拿到时请求会立刻失败，把原因带上，别只说“未就绪”
QString KopiaApi::notReadyError() const
{
    if (m_serverError.isEmpty()) return QStringLiteral("服务未就绪");
    return QStringLiteral("备份服务没有启动（%1）").arg(m_serverError.section(QLatin1Char('\n'), 0, 0));
}

void KopiaApi::setBusy(bool v)
{
    if (m_busy == v) return;
    m_busy = v;
    emit busyChanged();
}

void KopiaApi::setError(const QString &e)
{
    m_lastError = e;
    logx(QStringLiteral("错误: ") + e);
    emit lastErrorChanged();
    if (!e.isEmpty())
        emit errorOccurred(e);
}

// ---------------------------------------------------------------- 诊断日志

static void logx(const QString &m)
{
    QFile f(QDir::tempPath() + QLatin1String("/kopia-qml.log"));
    if (f.open(QIODevice::Append | QIODevice::Text))
        f.write((QDateTime::currentDateTime().toString("HH:mm:ss.zzz ") + m + "\n").toUtf8());
}

// ---------------------------------------------------------------- HTTP

void KopiaApi::getJson(const QString &path, Callback cb)
{
    if (m_base.isEmpty()) { cb(QJsonDocument(), notReadyError()); return; }
    QNetworkRequest req(QUrl(m_base + path));
    applyHeaders(req);
    QNetworkReply *reply = m_nam.get(req);

    connect(reply, &QNetworkReply::finished, this, [this, reply, cb]() {
        reply->deleteLater();
        const QByteArray body = reply->readAll();
        if (reply->error() != QNetworkReply::NoError) {
            cb(QJsonDocument(), QString::fromUtf8(body).trimmed().isEmpty()
                                    ? reply->errorString()
                                    : QString::fromUtf8(body));
            return;
        }
        QJsonParseError pe;
        QJsonDocument doc = QJsonDocument::fromJson(body, &pe);
        if (pe.error != QJsonParseError::NoError) {
            cb(QJsonDocument(), QStringLiteral("返回内容无法解析"));
            return;
        }
        cb(doc, QString());
    });
}

void KopiaApi::sendJson(const QByteArray &method, const QString &path,
                        const QJsonObject &body, Callback cb)
{
    if (m_base.isEmpty()) { cb(QJsonDocument(), notReadyError()); return; }
    QNetworkRequest req(QUrl(m_base + path));
    applyHeaders(req);
    const QByteArray payload = QJsonDocument(body).toJson(QJsonDocument::Compact);

    QNetworkReply *reply = nullptr;
    if (method == "POST")
        reply = m_nam.post(req, payload);
    else if (method == "PUT")
        reply = m_nam.put(req, payload);
    else if (method == "DELETE")
        reply = m_nam.deleteResource(req);

    connect(reply, &QNetworkReply::finished, this, [reply, cb]() {
        reply->deleteLater();
        const QByteArray body = reply->readAll();
        QJsonParseError pe;
        QJsonDocument doc = QJsonDocument::fromJson(body, &pe);
        if (reply->error() != QNetworkReply::NoError) {
            QString msg = QString::fromUtf8(body);
            // kopia 的错误体是 {"error":"...","code":...}
            if (pe.error == QJsonParseError::NoError && doc.isObject())
                if (doc.object().contains("error"))
                    msg = doc.object().value("error").toString();
            cb(QJsonDocument(), msg.trimmed().isEmpty() ? reply->errorString() : msg);
            return;
        }
        cb(doc, QString());
    });
}

// ---------------------------------------------------------------- 服务进程

KopiaApi::~KopiaApi()
{
    if (m_proc) {
        if (m_proc->state() != QProcess::NotRunning) {
            m_proc->terminate();
            if (!m_proc->waitForFinished(2000))
                m_proc->kill();
        }
    }
#ifdef Q_OS_WIN
    if (m_job) {
        CloseHandle(static_cast<HANDLE>(m_job));
        m_job = nullptr;
    }
#endif
}

void KopiaApi::stopServer()
{
    if (!m_proc)
        return;
    if (m_statusTimer)
        m_statusTimer->stop();
    if (m_proc->state() != QProcess::NotRunning) {
        m_proc->terminate();
        if (!m_proc->waitForFinished(2000))
            m_proc->kill();
    }
    m_proc->deleteLater();
    m_proc = nullptr;
#ifdef Q_OS_WIN
    if (m_job) {
        CloseHandle(static_cast<HANDLE>(m_job));
        m_job = nullptr;
    }
#endif
    m_base.clear();
    m_csrf.clear();
    if (m_connected) {
        m_connected = false;
        emit connectedChanged();
    }
    setServerReady(false);
}

// 界面上的输入校验也走这里，保证红字常驻、不会被提示条一闪而过带过去
void KopiaApi::reportError(const QString &text)
{
    setError(text);
}

void KopiaApi::boot()
{
    // 兜底心跳：服务和界面状态不同步时（例如仓库在后台已经连上），自动纠正
    if (!m_statusTimer) {
        m_statusTimer = new QTimer(this);
        m_statusTimer->setInterval(3000);
        connect(m_statusTimer, &QTimer::timeout, this, [this]() {
            if (m_serverReady && !m_connected && !m_busy) fetchStatus();
        });
    }
    ensureServer();
    m_statusTimer->start();   // stopServer() 会停掉它，重新打开窗口时再起
}

// 配置里记的仓库路径打不开时（移动硬盘没插、共享没连），
    // kopia 服务会一直卡在打开仓库、不返回地址，所以先把配置挪开再启动。
void KopiaApi::checkStaleConfig()
{
    const QString cfg = qEnvironmentVariable("APPDATA") + QLatin1String("/kopia/repository.config");

    QFile f(cfg);
    if (!f.exists()) return;
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    f.close();

    const QJsonObject storage = o.value("storage").toObject();
    if (storage.value("type").toString() != QLatin1String("filesystem")) return;

    const QString path = storage.value("config").toObject().value("path").toString();
    if (path.isEmpty() || QFileInfo::exists(path)) return;

    const QString bak = cfg + QLatin1String(".stale-")
            + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QFile::rename(cfg, bak);

    QTimer::singleShot(0, this, [this, path]() {
        setError(QStringLiteral("上次的仓库位置 %1 现在打不开（移动硬盘没插或共享未连接），已跳过自动连接").arg(path));
    });
}

#ifdef Q_OS_WIN
// 上次程序被任务管理器强杀 / 崩溃时，kopia 服务进程可能还留着（成了孤儿，白占 50 多 MB）。
// 本程序单实例，拉起服务前先把同一份 kopia.exe 的残留服务清掉。
// 只认 exe 路径完全相同的进程，不影响别处或别的程序起的 kopia。
static void killStaleKopiaServers(const QString &exePath)
{
    const QString target = QDir::toNativeSeparators(QFileInfo(exePath).absoluteFilePath());
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return;
    PROCESSENTRY32W pe;
    ZeroMemory(&pe, sizeof(pe));
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, L"kopia.exe") != 0)
                continue;
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE, FALSE, pe.th32ProcessID);
            if (!h)
                continue;
            wchar_t buf[MAX_PATH * 2];
            DWORD len = MAX_PATH * 2;
            if (QueryFullProcessImageNameW(h, 0, buf, &len)) {
                const QString img = QDir::toNativeSeparators(QString::fromWCharArray(buf, len));
                if (img.compare(target, Qt::CaseInsensitive) == 0)
                    TerminateProcess(h, 0);
            }
            CloseHandle(h);
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
}
#endif

void KopiaApi::ensureServer()
{
    if (m_proc) return;

    checkStaleConfig();

    if (m_kopiaExe.isEmpty()) {
        // 程序开着的时候目录被移动或改名，进程记住的还是旧路径，哪儿都找不到了
        const QString appDir = QDir::toNativeSeparators(QCoreApplication::applicationDirPath());
        if (!QFileInfo::exists(appDir)) {
            setServerError(QStringLiteral("程序目录现在访问不到（程序开着时被移动或改名，"
                                          "或所在的移动硬盘、网络共享已断开），找不到 kopia.exe。"
                                          "目录挪过位置的话，重启程序即可。\n%1").arg(appDir));
        } else {
            setServerError(QStringLiteral("找不到 kopia.exe：程序目录及其上级目录下的 ThirdParty\\kopia 里都没有。"
                                          "安装版请重新安装；源码运行请按 docs\\BUILD.md 放到 ThirdParty\\kopia\\ 下。\n%1").arg(appDir));
        }
        return;
    }

#ifdef Q_OS_WIN
    killStaleKopiaServers(m_kopiaExe);
#endif

    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::MergedChannels);

#ifdef Q_OS_WIN
    m_proc->setCreateProcessArgumentsModifier(
        [](QProcess::CreateProcessArguments *args) {
            args->flags |= CREATE_NO_WINDOW;
            args->startupInfo->dwFlags |= STARTF_USESHOWWINDOW;
            args->startupInfo->wShowWindow = SW_HIDE;
        });
#endif

    // 从 stdout 里解析 "SERVER ADDRESS: http://127.0.0.1:PORT"
    connect(m_proc, &QProcess::readyReadStandardOutput, this, [this]() {
        const QString chunk = QString::fromUtf8(m_proc->readAllStandardOutput());
        if (m_base.isEmpty()) {
            const int i = chunk.indexOf(QLatin1String("SERVER ADDRESS:"));
            if (i >= 0) {
                QString addr = chunk.mid(i + 15).trimmed();
                addr = addr.section(QLatin1Char('\n'), 0, 0).trimmed();
                addr = addr.section(QLatin1Char('\r'), 0, 0).trimmed();
                if (!addr.isEmpty()) {
                    m_base = addr;
                    bootstrapSession();
                }
            }
        }
    });

    QStringList args;
    args << QStringLiteral("server") << QStringLiteral("start")
         << QStringLiteral("--ui")
         << QStringLiteral("--insecure")
         << QStringLiteral("--server-username=") + m_serverUser
         << QStringLiteral("--server-password=") + m_serverPass
         << QStringLiteral("--address=127.0.0.1:0")
         << QStringLiteral("--log-level=warning");

    m_proc->start(m_kopiaExe, args);
    if (!m_proc->waitForStarted(4000)) {
        setServerError(QStringLiteral("无法启动备份服务"));
        return;
    }

#ifdef Q_OS_WIN
    // 把 kopia 服务绑到作业对象上：主进程不管是正常退出、被强杀还是崩溃，
    // 系统都会把作业里的 kopia 一起结束，不再留孤儿进程
    m_job = CreateJobObjectW(nullptr, nullptr);
    if (m_job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info;
        ZeroMemory(&info, sizeof(info));
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(static_cast<HANDLE>(m_job), JobObjectExtendedLimitInformation,
                                &info, sizeof(info));
        HANDLE hProc = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE,
                                   static_cast<DWORD>(m_proc->processId()));
        if (hProc) {
            AssignProcessToJobObject(static_cast<HANDLE>(m_job), hProc);
            CloseHandle(hProc);
        }
    }
#endif

    // 兜底：15 秒内没拿到地址就报错
    QTimer::singleShot(15000, this, [this]() {
        if (m_base.isEmpty() && !m_serverReady)
            setServerError(QStringLiteral("备份服务启动超时"));
    });
}

void KopiaApi::applyHeaders(QNetworkRequest &req) const
{
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    if (!m_csrf.isEmpty())
        req.setRawHeader("X-Kopia-Csrf-Token", m_csrf.toUtf8());
    if (!m_serverPass.isEmpty()) {
        const QString token = m_serverUser + QLatin1Char(':') + m_serverPass;
        req.setRawHeader("Authorization", QByteArray("Basic ") + token.toUtf8().toBase64());
    }
}

// 访问首页取得会话 Cookie 与 CSRF 令牌（Kopia 的 API 默认校验二者）
void KopiaApi::bootstrapSession()
{
    QNetworkRequest req(QUrl(m_base + QLatin1String("/")));
    applyHeaders(req);
    QNetworkReply *reply = m_nam.get(req);

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        const QString html = QString::fromUtf8(reply->readAll());

        static const QRegularExpression re(QStringLiteral("kopia-csrf-token\" content=\"([0-9a-fA-F]+)\""));
        const QRegularExpressionMatch m = re.match(html);
        if (m.hasMatch())
            m_csrf = m.captured(1);

        pollServer(0);
    });
}

void KopiaApi::pollServer(int attempt)
{
    if (m_base.isEmpty()) return;
    if (attempt > 60) {
        setServerError(QStringLiteral("备份服务启动超时"));
        return;
    }
    QTimer::singleShot(400, this, [this, attempt]() {
        getJson(QStringLiteral("/api/v1/repo/status"), [this, attempt](const QJsonDocument &doc, const QString &err) {
            if (err.isEmpty()) {
                const bool conn = doc.object().value("connected").toBool();
                // 仓库是后台异步打开的，启动时可能先返回未连接，再等几轮
                if (conn || attempt >= 6) {
                    setServerReady(true);
                    handleStatus(doc);
                    if (conn) refreshSources();
                    return;
                }
            }
            pollServer(attempt + 1);
        });
    });
}

void KopiaApi::fetchStatus()
{
    getJson(QStringLiteral("/api/v1/repo/status"), [this](const QJsonDocument &doc, const QString &err) {
        if (!err.isEmpty()) { setError(err); return; }
        handleStatus(doc);
    });
}

void KopiaApi::handleStatus(const QJsonDocument &doc)
{
    const QJsonObject o = doc.object();
    const bool wasConnected = m_connected;
    m_connected = o.value("connected").toBool();

    if (m_connected) {
        // 优先用仓库描述里的真实路径（形如 "Repository in Filesystem: D:\备份\kopia"）
        QString desc = o.value("description").toString();
        QString loc;
        const int sep = desc.indexOf(QLatin1String(": "));
        if (desc.startsWith(QLatin1String("Repository in ")) && sep > 0)
            loc = desc.mid(sep + 2).trimmed();
        if (loc.isEmpty()) loc = o.value("storage").toString();
        if (loc.isEmpty()) loc = o.value("configFile").toString();
        m_repoLocation = loc;
    } else {
        m_repoLocation.clear();
    }

    // 只在连上 / 断开的瞬间通知一次：没连仓库时每 3 秒一次的心跳也会走到这里，
    // 每次都通知的话界面会反复弹“已断开仓库”
    if (wasConnected != m_connected)
        emit connectedChanged();
}

// ---------------------------------------------------------------- 仓库

// 把 Kopia 的英文报错翻成能看懂的中文
static QString errZh(const QString &e)
{
    const QString l = e.toLower();
    if (l.contains(QLatin1String("repository not initialized")))
        return QStringLiteral("这个文件夹里还没有仓库，请点「新建仓库」");
    if (l.contains(QLatin1String("already connected"))) return QStringLiteral("仓库已经在连接状态");
    if (l.contains(QLatin1String("invalid password")) || l.contains(QLatin1String("wrong password")))
        return QStringLiteral("密码不对，请重新输入");
    if (l.contains(QLatin1String("no such file")) || l.contains(QLatin1String("not exist")))
        return QStringLiteral("找不到这个路径，请检查地址是否正确、共享是否已打开");
    if (l.contains(QLatin1String("access is denied")) || l.contains(QLatin1String("permission denied")))
        return QStringLiteral("没有访问该路径的权限");
    if (l.contains(QLatin1String("is not connected")))
        return QStringLiteral("服务尚未连接仓库");
    if (l.contains(QLatin1String("timeout")) || l.contains(QLatin1String("deadline exceeded")))
        return QStringLiteral("连接超时，请检查网络或共享是否可访问");
    if (l.contains(QLatin1String("not a valid repository")) || l.contains(QLatin1String("unable to open repository")))
        return QStringLiteral("该文件夹不是有效的 Kopia 仓库");
    if (l.contains(QLatin1String("top-level directory not found"))
            || l.contains(QLatin1String("cannot create temporary file"))
            || l.contains(QLatin1String("cannot create directory")))
        return QStringLiteral("这个位置写不进去：文件夹不存在、网络共享已断开，或者没有写入权限。"
                              "请先在资源管理器里能打开该文件夹、能新建文件，再来新建仓库");
    if (l.contains(QLatin1String("cannot access storage path"))
            || l.contains(QLatin1String("filename, directory name, or volume label syntax is incorrect")))
        return QStringLiteral("打不开这个位置：地址写法不对，或者网络共享当前访问不到"
                              "（路径应形如 \\\\台式机名\\共享名，可先在本机资源管理器里打开确认）");
    if (l.contains(QLatin1String("network path was not found")) || l.contains(QLatin1String("network name is no longer available")))
        return QStringLiteral("找不到这个网络共享：台式机没开机、共享没打开，或者主机名解析不到（可改用 IP）");
    return e;
}

// 统一把用户输入/文件对话框给出的地址变成 Kopia 能用的路径：
// 去掉 file: 前缀，并换成 Windows 原生的反斜杠。
// 注意：网络共享（\\主机\共享名）必须用反斜杠传给 Kopia——
// 实测正斜杠写法 //主机/共享名 建库会报 "top-level directory not found"。
static QString normalizeRepoPath(const QString &raw)
{
    QString p = raw.trimmed();
    if (p.startsWith(QLatin1String("file:///")))       p = p.mid(8);              // file:///D:/x
    else if (p.startsWith(QLatin1String("file://")))   p = QStringLiteral("//") + p.mid(7);  // file://host/share
    else if (p.startsWith(QLatin1String("file:")))     p = p.mid(5);

    p.replace(QLatin1Char('/'), QLatin1Char('\\'));
    return p;
}

// 建库/连库之前先看看这个位置到底能不能打开，能给出的中文原因比 Kopia 的英文报错清楚得多。
// allowCreate 为真时，本地最后一层文件夹不存在会顺手建出来。
static QString checkRepoDir(const QString &rawPath, bool allowCreate)
{
    const QString p = normalizeRepoPath(rawPath);
    if (p.isEmpty()) return QStringLiteral("仓库位置不能为空");

    QFileInfo fi(p);
    if (fi.exists() && fi.isDir()) return QString();

    const QString shown = p;

    // 网络共享 \\主机\共享名[\子目录]（统一按正斜杠解析，Win32 两种斜杠都认）
    if (p.startsWith(QLatin1String("\\\\"))) {
        const QString fwd = QString(p).replace(QLatin1Char('\\'), QLatin1Char('/'));  // \\h\s -> //h/s
        const QString rest = fwd.mid(2);
        const QString host = rest.section(QLatin1Char('/'), 0, 0);
        const QString share = rest.section(QLatin1Char('/'), 1, 1);
        const QString hostRoot = QStringLiteral("\\\\") + host;

        if (!QFileInfo(hostRoot).exists()) {
            return QStringLiteral("连不上「%1」这台机器：机器没开机、主机名写错了，或者不在同一个网络。\n"
                                  "可先在资源管理器地址栏输入 \\\\%1 试一下；主机名不通就换成 IP，"
                                  "例如 \\\\192.168.31.63\\共享名").arg(host);
        }
        const QString shareRoot = QStringLiteral("\\\\") + host + QLatin1Char('\\') + share;
        if (share.isEmpty() || !QFileInfo(shareRoot).exists())
            return QStringLiteral("已经能连上「%1」，但它上面没有名为「%2」的共享文件夹。\n"
                                  "请在台式机上右键该文件夹 → 属性 → 共享，添加共享并给「读取/写入」权限").arg(host, share);

        if (allowCreate && QDir().mkpath(p)) return QString();
        return QStringLiteral("在「%1」的「%2」里建不了文件夹：可能是共享只读，或没有写入权限").arg(host, share);
    }

    // 本地盘
    if (allowCreate) {
        const QString parent = QFileInfo(p).absolutePath();
        if (QFileInfo(parent).exists() && QDir().mkpath(p)) return QString();
    }
    return QStringLiteral("文件夹不存在：%1\n可以点右边的「浏览…」选一个已有的文件夹，或先在资源管理器里建好它").arg(shown);
}

void KopiaApi::createRepository(const QString &path, const QString &password)
{
    if (path.isEmpty() || password.isEmpty()) {
        logx(QStringLiteral("create 被拦：路径或密码为空"));
        setError(QStringLiteral("路径和密码不能为空"));
        return;
    }
    logx(QStringLiteral("create 开始 path=") + path + QStringLiteral(" 服务=") + m_base);

    const QString dirErr = checkRepoDir(path, true);
    if (!dirErr.isEmpty()) {
        logx(QStringLiteral("create 被拦：位置不可用"));
        setError(QStringLiteral("新建仓库失败：") + dirErr);
        return;
    }

    setError(QString());
    setBusy(true);

    QJsonObject storage;
    storage.insert("type", "filesystem");
    QJsonObject cfg;
    cfg.insert("path", normalizeRepoPath(path));
    storage.insert("config", cfg);

    QJsonObject body;
    body.insert("storage", storage);
    body.insert("password", password);
    body.insert("options", QJsonObject());

    sendJson("POST", QStringLiteral("/api/v1/repo/create"), body, [this](const QJsonDocument &doc, const QString &err) {
        logx(QStringLiteral("create 返回 err=[") + err + QStringLiteral("] connected=")
             + (doc.object().value("connected").toBool() ? "true" : "false"));
        if (!err.isEmpty()) {
            setBusy(false);
            // 服务其实已经连着某个仓库（常见于上次的连接没退干净），
            // 这时不该报错，直接把界面刷新到已连接状态。
            if (err.contains(QLatin1String("already connected"), Qt::CaseInsensitive)) {
                logx(QStringLiteral("create 时服务已连接，转为刷新状态"));
                waitConnected(0);
                return;
            }
            setError(QStringLiteral("新建仓库失败：") + errZh(err));
            return;
        }
        if (doc.object().value("connected").toBool()) { finishConnect(doc); return; }
        emit message(QStringLiteral("正在初始化仓库…"));
        waitConnected(0);
    });
}

void KopiaApi::connectRepository(const QString &path, const QString &password)
{
    if (path.isEmpty() || password.isEmpty()) {
        setError(QStringLiteral("路径和密码不能为空"));
        return;
    }

    const QString dirErr = checkRepoDir(path, false);
    if (!dirErr.isEmpty()) {
        logx(QStringLiteral("connect 被拦：位置不可用"));
        setError(QStringLiteral("连接失败：") + dirErr);
        return;
    }

    setBusy(true);

    QJsonObject storage;
    storage.insert("type", "filesystem");
    QJsonObject cfg;
    cfg.insert("path", normalizeRepoPath(path));
    storage.insert("config", cfg);

    QJsonObject body;
    body.insert("storage", storage);
    body.insert("password", password);

    sendJson("POST", QStringLiteral("/api/v1/repo/connect"), body, [this](const QJsonDocument &doc, const QString &err) {
        if (!err.isEmpty()) {
            setBusy(false);
            if (err.contains(QLatin1String("already connected"), Qt::CaseInsensitive)) {
                waitConnected(0);
                return;
            }
            setError(QStringLiteral("连接失败：") + errZh(err));
            return;
        }
        if (doc.object().value("connected").toBool()) { finishConnect(doc); return; }
        emit message(QStringLiteral("正在连接仓库…"));
        waitConnected(0);
    });
}

// 连接/新建是异步任务，接口先返回 connected:false，需要轮询直到真正连上
void KopiaApi::waitConnected(int attempt)
{
    if (attempt > 40) {
        setBusy(false);
        setError(QStringLiteral("连接仓库超时，请检查路径和密码"));
        return;
    }
    QTimer::singleShot(400, this, [this, attempt]() {
        getJson(QStringLiteral("/api/v1/repo/status"), [this, attempt](const QJsonDocument &doc, const QString &err) {
            if (err.isEmpty() && doc.object().value("connected").toBool()) {
                finishConnect(doc);
                return;
            }
            waitConnected(attempt + 1);
        });
    });
}

void KopiaApi::finishConnect(const QJsonDocument &doc)
{
    setBusy(false);
    handleStatus(doc);
    refreshSources();
    emit message(QStringLiteral("仓库已连接"));
}

void KopiaApi::disconnectRepository()
{
    sendJson("POST", QStringLiteral("/api/v1/repo/disconnect"), QJsonObject(),
             [this](const QJsonDocument &, const QString &err) {
        if (!err.isEmpty()) {
            logx(QStringLiteral("disconnect 失败: ") + err);
            // 服务端其实早就没连着（例如别处已经断开、或上次建库失败把连接丢了），
            // 这时不该卡在“已连接”界面，直接回到连接页。
            if (err.contains(QLatin1String("not connected"), Qt::CaseInsensitive)) {
                logx(QStringLiteral("服务端已是未连接状态，界面同步回连接页"));
                setError(QString());
                clearConnectedState();
                return;
            }
            setError(err);
            return;
        }
        logx(QStringLiteral("disconnect 成功"));
        clearConnectedState();
    });
}

void KopiaApi::clearConnectedState()
{
    m_connected = false;
    m_repoLocation.clear();
    m_sources.clear();
    m_snapshots.clear();
    m_selPath.clear();
    emit connectedChanged();
    emit sourcesChanged();
    emit snapshotsChanged();
    emit selectionChanged();
}

// ---------------------------------------------------------------- 源

static qint64 toMs(const QJsonValue &v);

// ---------- 备份目录显示顺序（上移/下移/置顶/置底）----------
// 顺序存在本机 QSettings 的 sourceOrder 里，不写进仓库，重启客户端后保持。
// 存的时候把路径做百分号编码，ini 里只有 ASCII，中文路径不会因编码问题对不上。
static QString srcOrderKey(const QString &path)
{
    return QString::fromLatin1(QUrl::toPercentEncoding(path));
}

QStringList KopiaApi::sourceOrder() const
{
    QSettings st(QSettings::IniFormat, QSettings::UserScope,
                 QStringLiteral("KopiaQml"), QStringLiteral("settings"));
    return st.value(QStringLiteral("sourceOrder")).toStringList();
}

void KopiaApi::saveSourceOrder(const QStringList &order)
{
    QSettings st(QSettings::IniFormat, QSettings::UserScope,
                 QStringLiteral("KopiaQml"), QStringLiteral("settings"));
    st.setValue(QStringLiteral("sourceOrder"), order);
    st.sync();
}

// 按自定义顺序重排：在顺序表里的按表排，新出现的（表里没有的）接在后面
void KopiaApi::applySourceOrder(QVariantList &list)
{
    QMap<QString, QVariant> byKey;
    QStringList keys;
    for (const QVariant &v : list) {
        const QString k = srcOrderKey(v.toMap().value("path").toString());
        byKey.insert(k, v);
        keys.append(k);
    }

    QStringList ordered;
    for (const QString &k : sourceOrder())
        if (byKey.contains(k) && !ordered.contains(k))
            ordered.append(k);

    for (const QString &k : keys)
        if (!ordered.contains(k))
            ordered.append(k);

    list.clear();
    for (const QString &k : ordered)
        list.append(byKey.value(k));
}

void KopiaApi::moveSource(const QString &path, int action)
{
    logx(QStringLiteral("排序请求 path=%1 action=%2").arg(path).arg(action));
    QStringList order;
    for (const QVariant &v : m_sources)
        order.append(srcOrderKey(v.toMap().value("path").toString()));

    const int i = order.indexOf(srcOrderKey(path));
    if (i < 0 || order.size() < 2) return;

    int j = i;
    if (action == 0)      j = i - 1;              // 上移
    else if (action == 1) j = i + 1;              // 下移
    else if (action == 2) j = 0;                  // 置顶
    else if (action == 3) j = order.size() - 1;   // 置底
    if (j < 0 || j >= order.size() || j == i) return;

    order.move(i, j);
    saveSourceOrder(order);
    applySourceOrder(m_sources);
    emit sourcesChanged();
}

void KopiaApi::refreshSources()
{
    getJson(QStringLiteral("/api/v1/sources"), [this](const QJsonDocument &doc, const QString &err) {
        if (!err.isEmpty()) {
            // 服务端已不再连接仓库时，界面要跟着回到连接页，别停在“已连接”的假状态
            if (err.contains(QLatin1String("not connected"), Qt::CaseInsensitive)) {
                logx(QStringLiteral("refreshSources 发现服务端未连接，界面同步回连接页"));
                clearConnectedState();
                return;
            }
            setError(err);
            return;
        }

        const QJsonObject root = doc.object();
        m_localHost = root.value("localHost").toString();
        m_localUser = root.value("localUsername").toString();

        QVariantList list;
        const QJsonArray arr = root.value("sources").toArray();
        for (const QJsonValue &v : arr) {
            const QJsonObject s = v.toObject();
            const QJsonObject src = s.value("source").toObject();

            QVariantMap m;
            m["host"] = src.value("host").toString();
            m["user"] = src.value("userName").toString();
            m["path"] = src.value("path").toString();
            m["status"] = s.value("status").toString();
            m["currentTask"] = s.value("currentTask").toString();

            const QJsonObject last = s.value("lastSnapshot").toObject();
            if (!last.isEmpty()) {
                const qint64 end = toMs(last.value("endTime"));
                m["lastTime"] = end;
                m["lastTimeText"] = formatTime(end);
                m["lastAgo"] = relativeTime(end);

                QJsonObject sum = last.value("stats").toObject();
                if (sum.isEmpty()) sum = last.value("summary").toObject();
                const double total = sum.contains("totalSize") ? sum.value("totalSize").toDouble()
                                                               : sum.value("size").toDouble();
                // 增量快照里 fileCount 只记本次新处理的数量，
                // 总文件数要用「本次 + 已缓存」；老格式只有 fileCount 就直接用
                const int cached = sum.value("cachedFiles").toInt();
                const int fresh  = sum.value("nonCachedFiles").toInt();
                const int files  = qMax(sum.value("fileCount").toInt(), cached + fresh) > 0
                                                       ? qMax(sum.value("fileCount").toInt(), cached + fresh)
                                                       : sum.value("files").toInt();
                m["size"] = (qint64)total;
                m["sizeText"] = formatSize((qint64)total);
                m["files"] = files;
            } else {
                m["lastTime"] = (qint64)0;
                m["lastTimeText"] = QStringLiteral("还没有备份");
                m["lastAgo"] = QStringLiteral("—");
                m["size"] = (qint64)0;
                m["sizeText"] = QStringLiteral("—");
                m["files"] = 0;
            }
            list.append(m);
        }

        m_sources = list;
        applySourceOrder(m_sources);      // 按用户排好的顺序显示
        emit sourcesChanged();

        // 未选中目录时自动选第一个，避免右侧空白
        if (m_selPath.isEmpty() && !list.isEmpty()) {
            const QVariantMap first = list.first().toMap();
            const QString h = first.value("host").toString();
            const QString u = first.value("user").toString();
            const QString p = first.value("path").toString();
            QMetaObject::invokeMethod(this, [this, h, u, p]() { selectSource(h, u, p); }, Qt::QueuedConnection);
        }
    });
}

void KopiaApi::addSource(const QString &path)
{
    if (path.isEmpty()) return;
    setBusy(true);

    QJsonObject retention;
    retention.insert("keepLatest", 3);
    QJsonObject policy;
    policy.insert("retention", retention);

    QJsonObject body;
    body.insert("path", QDir::fromNativeSeparators(path));
    body.insert("createSnapshot", false);
    body.insert("policy", policy);

    sendJson("POST", QStringLiteral("/api/v1/sources"), body, [this](const QJsonDocument &, const QString &err) {
        setBusy(false);
        if (!err.isEmpty()) { setError(QStringLiteral("添加失败：") + err); return; }
        refreshSources();
        emit message(QStringLiteral("已添加备份目录"));
    });
}

// 从这个备份列表里移除一个目录。
// 目录下已经有快照的，走 snapshots/delete 并置 deleteSourceAndPolicy，
// 连它的历史快照一起删掉；没有快照的，直接删策略即可。
void KopiaApi::removeSource(const QString &host, const QString &user, const QString &path)
{
    if (path.isEmpty()) { setError(QStringLiteral("没有选中目录")); return; }
    setBusy(true);

    // 界面只传路径时，主机名和用户名用当前选中源的，绝不能留空
    const QString h = host.isEmpty() ? m_selHost : host;
    const QString u = user.isEmpty() ? m_selUser : user;

    auto finish = [this, path](const QString &err) {
        setBusy(false);
        if (!err.isEmpty()) { setError(QStringLiteral("移除失败：") + errZh(err)); return; }
        if (m_selPath == path) {
            m_selHost.clear(); m_selUser.clear(); m_selPath.clear();
            m_snapshots.clear();
            m_lastBackupText.clear();
            m_lastBackupPath.clear();
            emit selectionChanged();
            emit snapshotsChanged();
        }
        refreshSources();
        emit message(QStringLiteral("已从列表移除该目录"));
    };

    QJsonObject src;
    src.insert("host", h);
    src.insert("userName", u);
    src.insert("path", path);

    QJsonObject body;
    body.insert("source", src);
    body.insert("snapshotManifestIds", QJsonArray());
    body.insert("deleteSourceAndPolicy", true);

    // 先尝试「删快照 + 删策略」；该源还没有快照时服务端会报 unknown source，
    // 这时退回只删策略。
    sendJson("POST", QStringLiteral("/api/v1/snapshots/delete"), body,
             [this, h, u, path, finish](const QJsonDocument &, const QString &err) {
        if (err.isEmpty()) { finish(QString()); return; }
        sendJson("DELETE", QStringLiteral("/api/v1/policy") + sourceQuery(h, u, path),
                 QJsonObject(), [finish](const QJsonDocument &, const QString &e2) {
            const QString l = e2.toLower();
            if (e2.isEmpty() || l.contains(QLatin1String("not found")))
                finish(QString());
            else
                finish(e2);
        });
    });
}

// 改路径：先按新路径加一条，再把旧条目（连同它的快照）移除
void KopiaApi::changeSourcePath(const QString &host, const QString &user,
                                const QString &oldPath, const QString &newPath)
{
    const QString np = newPath.trimmed();
    if (np.isEmpty()) { setError(QStringLiteral("新路径不能为空")); return; }
    if (QDir::fromNativeSeparators(np).compare(QDir::fromNativeSeparators(oldPath),
                                               Qt::CaseInsensitive) == 0) {
        setError(QStringLiteral("新路径和原来一样"));
        return;
    }

    addSource(np);
    QTimer::singleShot(900, this, [this, host, user, oldPath]() {
        removeSource(host, user, oldPath);
    });
}

QString KopiaApi::sourceQuery(const QString &host, const QString &user, const QString &path)
{
    QUrlQuery q;
    if (!host.isEmpty()) q.addQueryItem("host", host);
    if (!user.isEmpty()) q.addQueryItem("userName", user);
    if (!path.isEmpty()) q.addQueryItem("path", path);
    return QStringLiteral("?") + q.query(QUrl::FullyEncoded);
}

void KopiaApi::setSnapProgress(bool running, const QString &text)
{
    const bool changed = (m_snapRunning != running) || (m_snapProgress != text);
    m_snapRunning = running;
    m_snapProgress = text;
    if (changed) emit snapshotProgressChanged();
}

void KopiaApi::watchSnapshot()
{
    m_snapStartMs = QDateTime::currentMSecsSinceEpoch();
    m_snapTicks = 0;
    setSnapProgress(true, QStringLiteral("正在扫描文件，请稍候…"));

    if (!m_snapTimer) {
        m_snapTimer = new QTimer(this);
        m_snapTimer->setInterval(800);
        connect(m_snapTimer, &QTimer::timeout, this, &KopiaApi::pollSnapshotTask);
    }
    m_snapTimer->start();
}

void KopiaApi::pollSnapshotTask()
{
    ++m_snapTicks;
    if (m_snapTicks > 2250) {          // 30 分钟兜底
        m_snapTimer->stop();
        setSnapProgress(false, QString());
        return;
    }

    getJson(QStringLiteral("/api/v1/tasks"), [this](const QJsonDocument &doc, const QString &err) {
        if (!err.isEmpty()) return;

        static const auto counterVal = [](const QJsonObject &counters, const char *k) -> qint64 {
            return (qint64)counters.value(QLatin1String(k)).toObject().value("value").toDouble();
        };

        bool sawRunning = false;
        QJsonObject finished;
        bool hasFinished = false;

        for (const QJsonValue &v : doc.object().value("tasks").toArray()) {
            const QJsonObject t = v.toObject();
            if (t.value("kind").toString() != QLatin1String("Snapshot")) continue;

            const QString st = t.value("status").toString();
            if (st == QLatin1String("RUNNING") || st == QLatin1String("WAITING")) {
                sawRunning = true;
                const QJsonObject c = t.value("counters").toObject();
                const qint64 files = counterVal(c, "Processed Files");
                const qint64 bytes = counterVal(c, "Processed Bytes");
                const qint64 up    = counterVal(c, "Uploaded Bytes");
                const qint64 secs  = (QDateTime::currentMSecsSinceEpoch() - m_snapStartMs) / 1000;
                QString text;
                if (files > 0)
                    text = QStringLiteral("已处理 %1 个文件 · %2，已上传 %3（用时 %4 秒）")
                           .arg(files).arg(formatSize(bytes)).arg(formatSize(up)).arg(secs);
                else
                    text = QStringLiteral("正在统计文件（用时 %1 秒）").arg(secs);
                if (!t.value("progressInfo").toString().isEmpty())
                    text = t.value("progressInfo").toString() + QStringLiteral("　") + text;
                setSnapProgress(true, text);
            } else if (st == QLatin1String("SUCCESS") || st == QLatin1String("FAILED")) {
                // 认这次点击之后结束的那一条
                const qint64 end = toMs(t.value("endTime"));
                if (end >= m_snapStartMs - 2000) { finished = t; hasFinished = true; }
            }
        }

        if (!hasFinished) {
            if (!sawRunning)
                setSnapProgress(true, QStringLiteral("正在准备备份…"));
            return;
        }

        if (m_snapTimer) m_snapTimer->stop();
        const bool ok = finished.value("status").toString() == QLatin1String("SUCCESS");
        const QJsonObject c = finished.value("counters").toObject();
        const qint64 files = counterVal(c, "Processed Files");
        const qint64 bytes = counterVal(c, "Processed Bytes");
        const qint64 up    = counterVal(c, "Uploaded Bytes");
        const qint64 secs  = (QDateTime::currentMSecsSinceEpoch() - m_snapStartMs) / 1000;

        if (ok) {
            setSnapProgress(false, QString());
            m_lastBackupText = QStringLiteral("成功 · %1 个文件，%2，新上传 %3，用时 %4 秒（%5）")
                    .arg(files).arg(formatSize(bytes)).arg(formatSize(up)).arg(secs)
                    .arg(QDateTime::currentDateTime().toString(QStringLiteral("MM-dd HH:mm")));
            m_lastBackupPath = m_snapTargetPath;
            emit snapshotProgressChanged();
            emit message(QStringLiteral("备份完成：%1 个文件，%2，新上传 %3，用时 %4 秒")
                         .arg(files).arg(formatSize(bytes)).arg(formatSize(up)).arg(secs));
            refreshSources();
            if (!m_selPath.isEmpty()) loadSnapshots(m_selHost, m_selUser, m_selPath);
        } else {
            setSnapProgress(false, QString());
            QString e = finished.value("errorMessage").toString();
            if (e.isEmpty()) e = QStringLiteral("未知原因");
            setError(QStringLiteral("备份失败：") + errZh(e));
        }
    });
}

// ---------------------------------------------------------------- 清理无用数据

qint64 KopiaApi::dirSize(const QString &path)
{
    qint64 total = 0;
    QDirIterator it(path, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
    }
    return total;
}

static QString repoDirFromConfig()
{
    const QString cfg = qEnvironmentVariable("APPDATA") + QLatin1String("/kopia/repository.config");
    QFile f(cfg);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    return o.value("storage").toObject().value("config").toObject().value("path").toString();
}

// 仓库维护：删掉没有任何快照引用的数据块，真正释放磁盘空间。
// 这一步会永久删除这些块，删完就再也还原不回来了。
void KopiaApi::runMaintenance(const QString &password)
{
    if (m_maintRunning) return;
    if (password.isEmpty()) {
        setError(QStringLiteral("请输入仓库密码，维护需要打开仓库"));
        return;
    }

    const QString cfg = qEnvironmentVariable("APPDATA") + QLatin1String("/kopia/repository.config");
    const QString repoDir = repoDirFromConfig();
    m_repoBytesBefore = repoDir.isEmpty() ? 0 : dirSize(repoDir);

    m_maintRunning = true;
    emit maintenanceChanged();
    setError(QString());
    emit message(QStringLiteral("正在清理无用数据，请勿关闭程序…"));

    QProcess *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::MergedChannels);
#ifdef Q_OS_WIN
    p->setCreateProcessArgumentsModifier(
        [](QProcess::CreateProcessArguments *args) {
            args->flags |= CREATE_NO_WINDOW;
            args->startupInfo->dwFlags |= STARTF_USESHOWWINDOW;
            args->startupInfo->wShowWindow = SW_HIDE;
        });
#endif

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("KOPIA_PASSWORD"), password);
    p->setProcessEnvironment(env);

    connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, p, repoDir](int code, QProcess::ExitStatus) {
        const QString out = QString::fromUtf8(p->readAll());
        p->deleteLater();

        m_maintRunning = false;
        emit maintenanceChanged();

        if (code != 0) {
            QString reason = QStringLiteral("未知原因");
            if (out.contains(QLatin1String("invalid password"), Qt::CaseInsensitive))
                reason = QStringLiteral("密码不对，无法打开仓库");
            else if (out.contains(QLatin1String("already running"), Qt::CaseInsensitive))
                reason = QStringLiteral("已有维护任务在跑，请稍后再试");
            else {
                const QStringList lines = out.split(QLatin1Char('\n'), QString::SkipEmptyParts);
                if (!lines.isEmpty()) reason = lines.last().trimmed();
            }
            setError(QStringLiteral("清理失败：") + reason);
            return;
        }

        const qint64 after = repoDir.isEmpty() ? 0 : dirSize(repoDir);
        const qint64 freed = qMax<qint64>(0, m_repoBytesBefore - after);
        emit message(QStringLiteral("清理完成，释放了 %1，仓库现占 %2")
                     .arg(formatSize(freed)).arg(formatSize(after)));
        refreshSources();
        refreshTasks();
    });

    p->start(m_kopiaExe, QStringList()
             << QStringLiteral("maintenance") << QStringLiteral("run")
             << QStringLiteral("--full")
             << QStringLiteral("--safety=none")
             << QStringLiteral("--config-file=") + cfg);
    if (!p->waitForStarted(4000)) {
        m_maintRunning = false;
        emit maintenanceChanged();
        setError(QStringLiteral("无法启动清理进程"));
    }
}

void KopiaApi::refreshAll()
{
    refreshSources();
    if (!m_selPath.isEmpty()) loadSnapshots(m_selHost, m_selUser, m_selPath);
}

void KopiaApi::snapshotNow(const QString &host, const QString &user, const QString &path)
{
    setBusy(true);
    sendJson("POST", QStringLiteral("/api/v1/sources/upload") + sourceQuery(host, user, path),
             QJsonObject(), [this, path](const QJsonDocument &, const QString &err) {
        setBusy(false);
        if (!err.isEmpty()) { setError(QStringLiteral("快照失败：") + errZh(err)); return; }
        emit message(QStringLiteral("已开始备份"));
        m_snapTargetPath = path.isEmpty() ? m_selPath : path;
        m_lastBackupText.clear();          // 清掉上一个目录的旧结果
        m_lastBackupPath.clear();
        emit snapshotProgressChanged();
        watchSnapshot();
        refreshSources();
    });
}

void KopiaApi::selectSource(const QString &host, const QString &user, const QString &path)
{
    m_selHost = host;
    m_selUser = user;
    m_selPath = path;
    if (m_lastBackupPath != path) {      // 换目录就别显示别的目录的备份结果
        m_lastBackupText.clear();
        m_lastBackupPath.clear();
    }
    emit selectionChanged();
    emit snapshotProgressChanged();
    loadSnapshots(host, user, path);

    // 读取当前保留策略
    QUrlQuery q;
    q.addQueryItem("userName", user);
    q.addQueryItem("host", host);
    q.addQueryItem("path", path);

    sendJson("POST", QStringLiteral("/api/v1/policy/resolve?") + q.query(QUrl::FullyEncoded),
             QJsonObject(), [this](const QJsonDocument &doc, const QString &err) {
        if (!err.isEmpty()) return;
        const QJsonObject eff = doc.object().value("effective").toObject();
        const QJsonObject ret = eff.value("retention").toObject();
        m_keepLatest = ret.value("keepLatest").toInt(3);
        emit selectionChanged();
    });
}

void KopiaApi::loadSnapshots(const QString &host, const QString &user, const QString &path)
{
    getJson(QStringLiteral("/api/v1/snapshots") + sourceQuery(host, user, path) + QStringLiteral("&all=1"),
            [this, path](const QJsonDocument &doc, const QString &err) {
        if (!err.isEmpty()) { setError(err); return; }

        QVariantList list;
        const QJsonArray arr = doc.object().value("snapshots").toArray();
        for (const QJsonValue &v : arr) {
            const QJsonObject s = v.toObject();
            const QJsonObject sum = s.value("summary").toObject();

            QVariantMap m;
            m["id"] = s.value("id").toString();
            m["rootId"] = s.value("rootID").toString();
            const qint64 st = toMs(s.value("startTime"));
            m["time"] = st;
            m["timeText"] = formatTime(st);
            m["ago"] = relativeTime(st);
            m["desc"] = s.value("description").toString();
            m["sizeText"] = formatSize((qint64)sum.value("size").toDouble());
            m["files"] = (int)sum.value("files").toDouble();

            QStringList pins;
            for (const QJsonValue &p : s.value("pins").toArray()) pins << p.toString();
            m["pinned"] = !pins.isEmpty();
            list.append(m);
        }

        m_snapshots = list;
        logx(QStringLiteral("快照列表 %1 条（%2）").arg(list.size()).arg(path));
        emit snapshotsChanged();
    });
}

void KopiaApi::saveRetention(int keepLatest)
{
    if (m_selPath.isEmpty()) return;
    m_keepLatest = keepLatest;

    QUrlQuery q;
    q.addQueryItem("userName", m_selUser);
    q.addQueryItem("host", m_selHost);
    q.addQueryItem("path", m_selPath);
    const QString target = q.query(QUrl::FullyEncoded);

    // 先取当前定义，改成新值再写回，避免覆盖别的策略项
    sendJson("POST", QStringLiteral("/api/v1/policy/resolve?") + target, QJsonObject(),
             [this, target](const QJsonDocument &doc, const QString &err) {
        if (!err.isEmpty()) { setError(err); return; }

        QJsonObject defined = doc.object().value("defined").toObject();
        QJsonObject retention = defined.value("retention").toObject();
        retention.insert("keepLatest", m_keepLatest);
        defined.insert("retention", retention);

        sendJson("PUT", QStringLiteral("/api/v1/policy?") + target, defined,
                 [this](const QJsonDocument &, const QString &e2) {
            if (!e2.isEmpty()) { setError(QStringLiteral("保存策略失败：") + e2); return; }
            emit message(QStringLiteral("策略已保存"));
        });
    });
}

void KopiaApi::deleteSnapshot(const QString &snapshotId)
{
    QJsonObject src;
    src.insert("host", m_selHost);
    src.insert("userName", m_selUser);
    src.insert("path", m_selPath);

    QJsonArray ids;
    ids.append(snapshotId);

    QJsonObject body;
    body.insert("source", src);
    body.insert("snapshotManifestIds", ids);
    body.insert("deleteSourceAndPolicy", false);

    sendJson("POST", QStringLiteral("/api/v1/snapshots/delete"), body,
             [this](const QJsonDocument &, const QString &err) {
        if (!err.isEmpty()) { setError(QStringLiteral("删除失败：") + err); return; }
        emit message(QStringLiteral("快照已删除"));
        loadSnapshots(m_selHost, m_selUser, m_selPath);
        refreshSources();
    });
}

void KopiaApi::setRestoreProgress(bool running, const QString &text)
{
    const bool changed = (m_restRunning != running) || (m_restProgress != text);
    m_restRunning = running;
    m_restProgress = text;
    if (changed) emit restoreChanged();
}

void KopiaApi::watchRestore()
{
    m_restStartMs = QDateTime::currentMSecsSinceEpoch();
    m_restTicks = 0;
    setRestoreProgress(true, QStringLiteral("正在准备还原…"));

    if (!m_restTimer) {
        m_restTimer = new QTimer(this);
        m_restTimer->setInterval(700);
        connect(m_restTimer, &QTimer::timeout, this, &KopiaApi::pollRestoreTask);
    }
    m_restTimer->start();
}

void KopiaApi::pollRestoreTask()
{
    ++m_restTicks;
    if (m_restTicks > 4300) {          // 50 分钟兜底
        m_restTimer->stop();
        setRestoreProgress(false, QString());
        return;
    }

    getJson(QStringLiteral("/api/v1/tasks"), [this](const QJsonDocument &doc, const QString &err) {
        if (!err.isEmpty()) return;

        static const auto val = [](const QJsonObject &counters, const char *k) -> qint64 {
            return (qint64)counters.value(QLatin1String(k)).toObject().value("value").toDouble();
        };

        bool running = false;
        QJsonObject finished;
        bool hasFinished = false;

        for (const QJsonValue &v : doc.object().value("tasks").toArray()) {
            const QJsonObject t = v.toObject();
            if (t.value("kind").toString() != QLatin1String("Restore")) continue;

            const QString st = t.value("status").toString();
            if (st == QLatin1String("RUNNING") || st == QLatin1String("WAITING")) {
                running = true;
                const QJsonObject c = t.value("counters").toObject();
                const qint64 files = val(c, "Restored Files");
                const qint64 dirs  = val(c, "Restored Directories");
                const qint64 bytes = val(c, "Restored Bytes");
                const qint64 secs  = (QDateTime::currentMSecsSinceEpoch() - m_restStartMs) / 1000;
                setRestoreProgress(true,
                    QStringLiteral("已还原 %1 个文件 / %2 个文件夹 · %3（用时 %4 秒）")
                    .arg(files).arg(dirs).arg(formatSize(bytes)).arg(secs));
            } else if (st == QLatin1String("SUCCESS") || st == QLatin1String("FAILED")) {
                if (toMs(t.value("endTime")) >= m_restStartMs - 2000) { finished = t; hasFinished = true; }
            }
        }

        if (!hasFinished) {
            if (!running) setRestoreProgress(true, QStringLiteral("正在准备还原…"));
            return;
        }

        if (m_restTimer) m_restTimer->stop();

        const bool ok = finished.value("status").toString() == QLatin1String("SUCCESS");
        const QJsonObject c = finished.value("counters").toObject();
        const qint64 files = val(c, "Restored Files");
        const qint64 bytes = val(c, "Restored Bytes");
        const qint64 secs  = (QDateTime::currentMSecsSinceEpoch() - m_restStartMs) / 1000;

        if (ok) {
            setRestoreProgress(false, QString());
            m_lastRestoreText = QStringLiteral("成功 · %1 个文件，%2，用时 %3 秒 → %4")
                    .arg(files).arg(formatSize(bytes)).arg(secs).arg(m_restTarget);
            emit restoreChanged();
            emit message(QStringLiteral("恢复完成：%1 个文件，%2，已放到 %3")
                         .arg(files).arg(formatSize(bytes)).arg(m_restTarget));
        } else {
            setRestoreProgress(false, QString());
            m_lastRestoreText = QStringLiteral("失败 · %1").arg(m_restTarget);
            emit restoreChanged();
            QString e = finished.value("errorMessage").toString();
            if (e.contains(QLatin1String("non-empty directory"), Qt::CaseInsensitive))
                e = QStringLiteral("目标文件夹不为空，Kopia 不覆盖已有内容，请换一个空文件夹");
            setError(QStringLiteral("恢复失败：") + errZh(e));
        }
    });
}

void KopiaApi::restoreSnapshot(const QString &rootId, const QString &target)
{
    if (rootId.isEmpty() || target.isEmpty()) {
        setError(QStringLiteral("请选择快照并填写恢复目标"));
        return;
    }
    setBusy(true);

    // 目标目录已有内容时，自动换成一个「还原-时间」子目录，
    // 否则 Kopia 会拒绝写入（它不覆盖非空目录）
    QString out = QDir::fromNativeSeparators(target);
    QDir d(out);
    bool sub = false;
    if (d.exists() && !QDir(out).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).isEmpty()) {
        out = out + QStringLiteral("/还原-")
                + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
        QDir().mkpath(out);
        sub = true;
    } else if (!d.exists()) {
        QDir().mkpath(out);
    }
    m_restTarget = out;

    QJsonObject fsOut;
    fsOut.insert("targetPath", out);

    QJsonObject options;
    // 关键：不设这个值（默认 0）时，Kopia 会把下一层的每个条目都写成
    // xxx.kopia-entry 占位文件，而不是真正还原内容
    options.insert("restoreDirEntryAtDepth", 2147483647);

    QJsonObject body;
    body.insert("root", rootId);
    body.insert("fsOutput", fsOut);
    body.insert("options", options);

    sendJson("POST", QStringLiteral("/api/v1/restore"), body,
             [this, sub](const QJsonDocument &, const QString &err) {
        setBusy(false);
        if (!err.isEmpty()) { setError(QStringLiteral("恢复失败：") + errZh(err)); return; }
        if (sub)
            emit message(QStringLiteral("目标文件夹不为空，已自动还原到子目录 %1").arg(m_restTarget));
        else
            emit message(QStringLiteral("开始还原到 %1").arg(m_restTarget));
        m_lastRestoreText.clear();
        watchRestore();
    });
}

// ---------------------------------------------------------------- 浏览快照 / 部分恢复

void KopiaApi::browseSnapshot(const QString &snapshotId, const QString &rootObj)
{
    if (snapshotId.isEmpty() || rootObj.isEmpty()) {
        setError(QStringLiteral("请先选择一条快照"));
        return;
    }
    m_brSnapId = snapshotId;
    m_brRootName = QFileInfo(m_selPath).fileName();
    if (m_brRootName.isEmpty()) m_brRootName = QStringLiteral("备份");
    m_brNames.clear();
    m_brObjs.clear();
    m_brEntries.clear();
    m_brObjs.append(rootObj);
    loadBrowseDir();
}

void KopiaApi::loadBrowseDir()
{
    if (m_brObjs.isEmpty()) return;
    m_brLoading = true;
    m_brPathText = QStringLiteral("根目录");
    for (const QString &n : m_brNames) m_brPathText += QStringLiteral(" / ") + n;
    emit browseChanged();

    const QString obj = m_brObjs.last();
    getJson(QStringLiteral("/api/v1/objects/") + obj,
            [this, obj](const QJsonDocument &doc, const QString &err) {
        m_brLoading = false;
        if (!err.isEmpty()) {
            emit browseChanged();
            setError(QStringLiteral("读取备份内容失败：") + errZh(err));
            return;
        }

        QVariantList dirs, files;
        qint64 total = 0;
        for (const QJsonValue &v : doc.object().value("entries").toArray()) {
            const QJsonObject e = v.toObject();
            QVariantMap m;
            m["name"] = e.value("name").toString();
            m["isDir"] = e.value("type").toString() == QLatin1String("d");
            m["obj"] = e.value("obj").toString();
            const qint64 sz = (qint64)e.value("size").toDouble();
            m["sizeText"] = m["isDir"].toBool() ? QString() : formatSize(sz);
            total += sz;
            if (m["isDir"].toBool()) dirs.append(m); else files.append(m);
        }

        const auto byName = [](const QVariant &a, const QVariant &b) {
            return a.toMap().value("name").toString().toLower()
                 < b.toMap().value("name").toString().toLower();
        };
        std::sort(dirs.begin(), dirs.end(), byName);
        std::sort(files.begin(), files.end(), byName);

        m_brEntries = dirs + files;
        m_brSummary = QStringLiteral("%1 个文件夹，%2 个文件，合计 %3")
                .arg(dirs.size()).arg(files.size()).arg(formatSize(total));
        emit browseChanged();
    });
}

void KopiaApi::browseEnter(const QString &name, const QString &obj)
{
    if (obj.isEmpty()) return;
    m_brNames.append(name);
    m_brObjs.append(obj);
    loadBrowseDir();
}

void KopiaApi::browseBack()
{
    if (m_brNames.isEmpty()) return;
    m_brNames.removeLast();
    if (!m_brObjs.isEmpty()) m_brObjs.removeLast();
    if (m_brObjs.isEmpty()) { emit browseChanged(); return; }
    loadBrowseDir();
}

void KopiaApi::browseClose()
{
    m_brSnapId.clear();
    m_brRootName.clear();
    m_brNames.clear();
    m_brObjs.clear();
    m_brEntries.clear();
    m_brPathText.clear();
    m_brSummary.clear();
    emit browseChanged();
}

// 只恢复快照里的一部分。
//   isFile=true ：把 itemName 这个文件放到 targetFolder 里
//   isFile=false：itemName 是要恢复的子文件夹名（空表示当前所在文件夹），
//                 落地为 targetFolder\文件夹名，保留文件夹名
void KopiaApi::restorePartial(const QString &targetFolder, bool isFile, const QString &itemName)
{
    if (m_brSnapId.isEmpty() || m_brObjs.isEmpty()) {
        setError(QStringLiteral("请先打开一条快照"));
        return;
    }
    if (targetFolder.trimmed().isEmpty()) {
        setError(QStringLiteral("请先选择恢复到哪个文件夹"));
        return;
    }

    QString root = m_brSnapId;
    for (const QString &n : m_brNames) root += QStringLiteral("/") + n;

    QString folderName;
    if (isFile) {
        root += QStringLiteral("/") + itemName;
    } else if (!itemName.isEmpty()) {
        root += QStringLiteral("/") + itemName;
        folderName = itemName;
    } else {
        folderName = m_brNames.isEmpty() ? m_brRootName : m_brNames.last();
        if (folderName.isEmpty()) folderName = QStringLiteral("恢复的文件");
    }

    QString out = QDir::fromNativeSeparators(targetFolder.trimmed());
    QDir().mkpath(out);
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    bool renamed = false;

    if (isFile) {
        out = out + QStringLiteral("/") + itemName;
        if (QFile::exists(out)) {
            const int dot = out.lastIndexOf(QLatin1Char('.'));
            const int slash = out.lastIndexOf(QLatin1Char('/'));
            const QString suffix = (dot > slash) ? (QStringLiteral("-还原-") + ts + out.mid(dot))
                                                 : (QStringLiteral("-还原-") + ts);
            out = (dot > slash) ? (out.left(dot) + suffix) : (out + suffix);
            renamed = true;
        }
    } else {
        out = out + QStringLiteral("/") + folderName;
        if (QFile::exists(out)) {
            out = out + QStringLiteral("-还原-") + ts;
            renamed = true;
        }
        QDir().mkpath(out);
    }
    m_restTarget = out;

    QJsonObject fsOut;
    fsOut.insert("targetPath", out);

    QJsonObject options;
    options.insert("restoreDirEntryAtDepth", 2147483647);

    QJsonObject body;
    body.insert("root", root);
    body.insert("fsOutput", fsOut);
    body.insert("options", options);

    setBusy(true);
    sendJson("POST", QStringLiteral("/api/v1/restore"), body,
             [this, renamed](const QJsonDocument &, const QString &err) {
        setBusy(false);
        if (!err.isEmpty()) { setError(QStringLiteral("恢复失败：") + errZh(err)); return; }
        emit message(renamed ? QStringLiteral("目标已有同名内容，为避免覆盖，改用 %1").arg(m_restTarget)
                             : QStringLiteral("开始还原到 %1").arg(m_restTarget));
        m_lastRestoreText.clear();
        watchRestore();
    });
}

// ---------------------------------------------------------------- 排除规则 / 预估大小

void KopiaApi::loadIgnoreRules(const QString &host, const QString &user, const QString &path)
{
    QUrlQuery q;
    q.addQueryItem("userName", user.isEmpty() ? m_selUser : user);
    q.addQueryItem("host", host.isEmpty() ? m_selHost : host);
    q.addQueryItem("path", path);
    const QString target = q.query(QUrl::FullyEncoded);

    sendJson("POST", QStringLiteral("/api/v1/policy/resolve?") + target, QJsonObject(),
             [this](const QJsonDocument &doc, const QString &err) {
        if (!err.isEmpty()) { setError(QStringLiteral("读取排除规则失败：") + errZh(err)); return; }

        const QJsonObject files = doc.object().value("defined").toObject()
                                     .value("files").toObject();
        QVariantList rules;
        for (const QJsonValue &v : files.value("ignore").toArray())
            rules.append(v.toString());
        m_ignoreRules = rules;
        m_ignoreMaxFileMB = files.value("maxFileSize").toDouble(0) / (1024.0 * 1024.0);
        emit policyFilesChanged();
    });
}

void KopiaApi::addIgnoreRule(const QString &rule)
{
    const QString r = rule.trimmed();
    if (r.isEmpty()) return;
    for (const QVariant &v : m_ignoreRules)
        if (v.toString() == r) return;
    m_ignoreRules.append(r);
    emit policyFilesChanged();
}

void KopiaApi::removeIgnoreRule(const QString &rule)
{
    QVariantList out;
    for (const QVariant &v : m_ignoreRules)
        if (v.toString() != rule) out.append(v);
    m_ignoreRules = out;
    emit policyFilesChanged();
}

QString KopiaApi::rulesDir() const
{
    QSettings st(QSettings::IniFormat, QSettings::UserScope,
                 QStringLiteral("KopiaQml"), QStringLiteral("settings"));
    QString d = st.value(QStringLiteral("rulesDir")).toString();
    if (d.isEmpty() || !QFileInfo(d).exists())
        d = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QDir::toNativeSeparators(d);
}

static void rememberRulesDir(const QString &filePath)
{
    const QString d = QFileInfo(filePath).absolutePath();
    if (d.isEmpty()) return;
    QSettings st(QSettings::IniFormat, QSettings::UserScope,
                 QStringLiteral("KopiaQml"), QStringLiteral("settings"));
    st.setValue(QStringLiteral("rulesDir"), d);
}

void KopiaApi::exportRules(const QString &filePath, const QVariantList &rules, double maxFileMB)
{
    QString path = filePath;
    if (path.startsWith(QLatin1String("file://"))) path = QUrl(path).toLocalFile();
    if (path.isEmpty()) { emit policySaved(QStringLiteral("导出失败：没有选择保存位置"), false); return; }
    if (!path.endsWith(QLatin1String(".json"), Qt::CaseInsensitive)) path += QStringLiteral(".json");

    QJsonArray arr;
    for (const QVariant &v : rules) {
        const QString s = v.toString().trimmed();
        if (!s.isEmpty()) arr.append(s);
    }

    QJsonObject o;
    o.insert(QStringLiteral("format"), QStringLiteral("kopia-qml-rules"));
    o.insert(QStringLiteral("version"), 1);
    o.insert(QStringLiteral("exportedAt"), QDateTime::currentDateTime().toString(Qt::ISODate));
    o.insert(QStringLiteral("maxFileSizeMB"), maxFileMB);
    o.insert(QStringLiteral("ignore"), arr);

    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        const QString m = QStringLiteral("导出失败：写不了 ") + path + QStringLiteral("（") + f.errorString() + QStringLiteral("）");
        logx(m);
        emit policySaved(m, false);
        return;
    }
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    f.close();

    const QString msg = QStringLiteral("已导出 %1 条规则到 %2").arg(arr.size()).arg(QDir::toNativeSeparators(path));
    rememberRulesDir(path);
    logx(msg);
    emit policySaved(msg, true);
}

void KopiaApi::importRules(const QString &filePath)
{
    QString path = filePath;
    if (path.startsWith(QLatin1String("file://"))) path = QUrl(path).toLocalFile();

    QFile f(path);
    if (path.isEmpty() || !f.open(QIODevice::ReadOnly)) {
        const QString m = QStringLiteral("导入失败：打不开这个文件（") + path + QStringLiteral("）");
        logx(m);
        emit policySaved(m, false);
        return;
    }
    const QByteArray raw = f.readAll();
    f.close();

    QVariantList rules;
    double mb = 0;

    QJsonParseError perr;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &perr);
    if (perr.error == QJsonParseError::NoError && doc.isObject()) {
        const QJsonObject o = doc.object();
        QJsonArray arr = o.value(QStringLiteral("ignore")).toArray();
        if (arr.isEmpty())
            arr = o.value(QStringLiteral("files")).toObject().value(QStringLiteral("ignore")).toArray();  // kopia policy export 格式
        for (const QJsonValue &v : arr) {
            const QString s = v.toString().trimmed();
            if (!s.isEmpty() && !rules.contains(s)) rules.append(s);
        }
        mb = o.value(QStringLiteral("maxFileSizeMB")).toDouble(0);
        if (mb <= 0) {
            const double bytes = o.value(QStringLiteral("files")).toObject()
                                  .value(QStringLiteral("maxFileSize")).toDouble(0);
            if (bytes > 0) mb = bytes / 1048576.0;
        }
    } else {
        // 当成 .kopiaignore 纯文本处理：一行一条，# 开头是注释
        const QStringList lines = QString::fromUtf8(raw).split(QLatin1Char('\n'));
        for (const QString &line : lines) {
            const QString s = line.trimmed();
            if (s.isEmpty() || s.startsWith(QLatin1Char('#'))) continue;
            if (!rules.contains(s)) rules.append(s);
        }
    }

    if (rules.isEmpty()) {
        const QString m = QStringLiteral("导入失败：这个文件里没有可用的规则");
        logx(m);
        emit policySaved(m, false);
        return;
    }

    m_ignoreRules = rules;
    m_ignoreMaxFileMB = mb;
    rememberRulesDir(path);
    emit policyFilesChanged();
    emit rulesImported(rules.size(), mb);

    // 导入本身就代表用户要用这套规则，直接写进仓库，不用再点一次保存
    logx(QStringLiteral("导入 %1 条规则，开始写入仓库").arg(rules.size()));
    saveIgnoreRules(QString(), QString(), m_selPath, rules, mb);
}

void KopiaApi::clearEstimate()
{
    m_estText.clear();
    emit estimateChanged();
}

// ---------------------------------------------------------------- 勾选式选择备份内容

static bool hasWildcardChars(const QString &s)
{
    return s.contains(QLatin1Char('*')) || s.contains(QLatin1Char('?'))
        || s.contains(QLatin1Char('[')) || s.contains(QLatin1Char(']'));
}

// 只处理能精确对应到某个条目的规则（字面路径），通配符规则交给 Kopia 自己算，
// 这里返回 false 表示"不因为这条规则打勾/去勾"
bool KopiaApi::excludedByRules(const QString &relPath, bool isDir, bool *byParent) const
{
    if (byParent) *byParent = false;

    for (const QVariant &v : m_ignoreRules) {
        QString r = v.toString().trimmed();
        if (r.isEmpty() || r.startsWith(QLatin1Char('!')) || hasWildcardChars(r)) continue;

        const bool rooted = r.startsWith(QLatin1Char('/'));
        if (rooted) r.remove(0, 1);

        bool dirOnly = r.endsWith(QLatin1Char('/'));
        if (dirOnly) r.chop(1);
        if (r.isEmpty()) continue;

        bool self = false;
        bool parent = false;

        if (rooted) {
            if (relPath == r) self = (!dirOnly || isDir);
            else if (relPath.startsWith(r + QLatin1Char('/'))) parent = true;
        } else {
            if (relPath == r || relPath.endsWith(QLatin1Char('/') + r)) self = (!dirOnly || isDir);
            else if (relPath.startsWith(r + QLatin1Char('/'))
                     || relPath.contains(QLatin1Char('/') + r + QLatin1Char('/'))) parent = true;
        }

        if (parent) { if (byParent) *byParent = true; return true; }
        if (self) return true;
    }

    return false;
}

void KopiaApi::openLocalPicker(const QString &rootPath)
{
    m_lcRoot = QDir::fromNativeSeparators(rootPath);
    m_lcNames.clear();
    m_lcEntries.clear();
    loadLocalDir();
}

void KopiaApi::localEnter(const QString &name)
{
    if (name.isEmpty()) return;
    m_lcNames.append(name);
    loadLocalDir();
}

void KopiaApi::localBack()
{
    if (m_lcNames.isEmpty()) return;
    m_lcNames.removeLast();
    loadLocalDir();
}

void KopiaApi::loadLocalDir()
{
    if (m_lcRoot.isEmpty()) return;

    QString cur = m_lcRoot;
    QString prefix;
    for (const QString &n : m_lcNames) {
        cur += QLatin1Char('/') + n;
        prefix += (prefix.isEmpty() ? QString() : QStringLiteral("/")) + n;
    }

    m_lcPathText = prefix.isEmpty() ? QStringLiteral("根目录")
                                    : QStringLiteral("根目录 / ") + prefix;

    QVariantList dirs, files;
    const QFileInfoList infos = QDir(cur).entryInfoList(
                QDir::AllEntries | QDir::NoDotAndDotDot,
                QDir::Name | QDir::IgnoreCase);

    for (const QFileInfo &fi : infos) {
        const bool isDir = fi.isDir();
        const QString rel = prefix.isEmpty() ? fi.fileName() : prefix + QLatin1Char('/') + fi.fileName();

        bool byParent = false;
        const bool excl = excludedByRules(rel, isDir, &byParent);

        QVariantMap m;
        m["name"] = fi.fileName();
        m["isDir"] = isDir;
        m["rel"] = rel;
        m["checked"] = !excl;
        m["blocked"] = byParent;
        m["sizeText"] = isDir ? QStringLiteral("文件夹") : formatSize(fi.size());

        if (isDir) dirs.append(m); else files.append(m);
    }

    m_lcEntries = dirs + files;
    emit localChanged();
}

void KopiaApi::toggleLocalEntry(const QString &relPath, bool isDir, bool checked)
{
    const QString rooted = QLatin1Char('/') + relPath + (isDir ? QStringLiteral("/") : QString());
    const QString plain = relPath + (isDir ? QStringLiteral("/") : QString());

    if (checked) {
        QVariantList out;
        for (const QVariant &v : m_ignoreRules) {
            const QString s = v.toString();
            if (s == rooted || s == plain || s == QLatin1Char('/') + relPath || s == relPath) continue;
            out.append(s);
        }
        m_ignoreRules = out;
    } else {
        bool exists = false;
        for (const QVariant &v : m_ignoreRules)
            if (v.toString() == rooted) exists = true;
        if (!exists) m_ignoreRules.append(rooted);
    }

    emit policyFilesChanged();
    loadLocalDir();
}

void KopiaApi::setLocalAll(bool checked)
{
    const QVariantList snapshot = m_lcEntries;
    for (const QVariant &v : snapshot) {
        const QVariantMap m = v.toMap();
        if (m.value("checked").toBool() == checked) continue;
        if (m.value("blocked").toBool()) continue;
        toggleLocalEntry(m.value("rel").toString(), m.value("isDir").toBool(), checked);
    }
}

void KopiaApi::saveIgnoreRules(const QString &host, const QString &user, const QString &path,
                               const QVariantList &rules, double maxFileMB)
{
    QUrlQuery q;
    q.addQueryItem("userName", user.isEmpty() ? m_selUser : user);
    q.addQueryItem("host", host.isEmpty() ? m_selHost : host);
    q.addQueryItem("path", path);
    const QString target = q.query(QUrl::FullyEncoded);
    logx(QStringLiteral("保存排除规则 path=") + path + QStringLiteral(" 条数=") + QString::number(rules.size()));

    QJsonArray arr;
    for (const QVariant &v : rules) {
        const QString s = v.toString().trimmed();
        if (!s.isEmpty()) arr.append(s);
    }

    sendJson("POST", QStringLiteral("/api/v1/policy/resolve?") + target, QJsonObject(),
             [this, target, arr, maxFileMB](const QJsonDocument &doc, const QString &err) {
        if (!err.isEmpty()) {
            logx(QStringLiteral("保存排除规则失败: ") + err);
            const QString m = QStringLiteral("保存排除规则失败：") + errZh(err);
            setError(m);
            emit policySaved(m, false);
            return;
        }

        QJsonObject defined = doc.object().value("defined").toObject();
        QJsonObject files = defined.value("files").toObject();

        if (arr.isEmpty()) files.remove(QStringLiteral("ignore"));
        else files.insert(QStringLiteral("ignore"), arr);

        const qint64 maxBytes = (qint64)(maxFileMB * 1024.0 * 1024.0);
        if (maxBytes > 0) files.insert(QStringLiteral("maxFileSize"), (double)maxBytes);
        else files.remove(QStringLiteral("maxFileSize"));

        if (files.isEmpty()) defined.remove(QStringLiteral("files"));
        else defined.insert(QStringLiteral("files"), files);

        sendJson("PUT", QStringLiteral("/api/v1/policy?") + target, defined,
                 [this, arr, maxFileMB](const QJsonDocument &, const QString &e2) {
            if (!e2.isEmpty()) {
                logx(QStringLiteral("写策略失败: ") + e2);
                const QString m = QStringLiteral("保存排除规则失败：") + errZh(e2);
                setError(m);
                emit policySaved(m, false);
                return;
            }
            m_ignoreRules.clear();
            for (const QJsonValue &v : arr) m_ignoreRules.append(v.toString());
            m_ignoreMaxFileMB = maxFileMB;
            emit policyFilesChanged();
            const QString ok = QStringLiteral("已保存 %1 条排除规则到仓库，下次备份即按此执行%2")
                                   .arg(arr.size())
                                   .arg(maxFileMB > 0 ? QStringLiteral("，单个文件上限 %1 MB").arg(maxFileMB) : QString());
            logx(ok);
            emit message(ok);
            emit policySaved(ok, true);
        });
    });
}

void KopiaApi::estimateSource(const QString &path, const QVariantList &rules, double maxFileMB)
{
    if (path.isEmpty()) { setError(QStringLiteral("请先选择备份目录")); return; }

    // Kopia 服务端在预估时会把路径规范化成反斜杠，跟仓库里按正斜杠存的策略对不上，
    // 所以这里直接把界面上当前的规则作为 policyOverride 传进去，预估结果才准确
    QJsonArray arr;
    for (const QVariant &v : rules) {
        const QString s = v.toString().trimmed();
        if (!s.isEmpty()) arr.append(s);
    }

    QJsonObject files;
    if (!arr.isEmpty()) files.insert(QStringLiteral("ignore"), arr);
    const qint64 maxBytes = (qint64)(maxFileMB * 1024.0 * 1024.0);
    if (maxBytes > 0) files.insert(QStringLiteral("maxFileSize"), (double)maxBytes);

    QJsonObject policyOverride;
    if (!files.isEmpty()) policyOverride.insert(QStringLiteral("files"), files);

    QJsonObject body;
    body.insert("root", path);
    body.insert("maxExamplesPerBucket", 3);
    if (!policyOverride.isEmpty()) body.insert("policyOverride", policyOverride);

    m_estRunning = true;
    m_estText = QStringLiteral("正在扫描目录，统计要备份多少…");
    m_estStartMs = QDateTime::currentMSecsSinceEpoch();
    m_estTicks = 0;
    emit estimateChanged();

    if (!m_estTimer) {
        m_estTimer = new QTimer(this);
        m_estTimer->setInterval(1000);
        connect(m_estTimer, &QTimer::timeout, this, &KopiaApi::pollEstimate);
    }
    m_estTimer->start();

    sendJson("POST", QStringLiteral("/api/v1/estimate"), body,
             [this](const QJsonDocument &, const QString &err) {
        if (!err.isEmpty()) {
            m_estTimer->stop();
            m_estRunning = false;
            m_estText = QStringLiteral("预估失败：") + errZh(err);
            emit estimateChanged();
        }
    });
}

void KopiaApi::pollEstimate()
{
    ++m_estTicks;
    if (m_estTicks > 3600) {          // 1 小时兜底
        m_estTimer->stop();
        m_estRunning = false;
        m_estText = QStringLiteral("预估超时，已停止等待");
        emit estimateChanged();
        return;
    }

    getJson(QStringLiteral("/api/v1/tasks"), [this](const QJsonDocument &doc, const QString &err) {
        if (!err.isEmpty()) return;

        static const auto num = [](const QJsonObject &c, const char *k) -> double {
            return c.value(QLatin1String(k)).toObject().value("value").toDouble();
        };

        for (const QJsonValue &v : doc.object().value("tasks").toArray()) {
            const QJsonObject t = v.toObject();
            if (t.value("kind").toString() != QLatin1String("Estimate")) continue;

            const QString st = t.value("status").toString();
            const QJsonObject c = t.value("counters").toObject();

            if (st == QLatin1String("RUNNING") || st == QLatin1String("WAITING")) {
                const QString dir = t.value("progressInfo").toString();
                const double inc = num(c, "Bytes");
                m_estText = QStringLiteral("正在扫描…已统计 %1").arg(formatSize((qint64)inc));
                if (!dir.isEmpty()) m_estText += QStringLiteral("（%1）").arg(dir);
                emit estimateChanged();
                return;
            }

            if (st == QLatin1String("SUCCESS") || st == QLatin1String("FAILED")) {
                if (toMs(t.value("endTime")) < m_estStartMs - 2000) continue;

                m_estTimer->stop();
                m_estRunning = false;
                if (st == QLatin1String("FAILED")) {
                    m_estText = QStringLiteral("预估失败：") + t.value("errorMessage").toString();
                } else {
                    const qint64 inc = (qint64)num(c, "Bytes");
                    const qint64 exc = (qint64)num(c, "Excluded Bytes");
                    const double files = num(c, "Files");
                    const double efiles = num(c, "Excluded Files");
                    const double edirs = num(c, "Excluded Directories");
                    // 被整目录排除的内容不会被扫描，所以排除体积通常为 0，这里以数量为准
                    m_estText = QStringLiteral("会备份 %1（%2 个文件）；排除 %3 个文件夹、%4 个文件")
                            .arg(formatSize(inc)).arg((qint64)files)
                            .arg((qint64)edirs).arg((qint64)efiles);
                    if (exc > 0) m_estText += QStringLiteral("，约 %1").arg(formatSize(exc));
                }
                emit estimateChanged();
                return;
            }
        }
    });
}

// ---------------------------------------------------------------- 变化检测
// 在本机按备份规则扫一遍，算出：会备份多少文件、多大、最新的修改时间，
// 再跟这个目录上一次快照的数量/体积/时间对比，回答“有没有新东西要备份”。
// 不走服务端估算 —— 有个没权限的目录就会让估算整个失败，本地扫更稳。
static bool chkWildcardMatch(const QString &pattern, const QString &text)
{
    const QRegularExpression re(QRegularExpression::wildcardToRegularExpression(pattern),
                                QRegularExpression::CaseInsensitiveOption);
    return re.match(text).hasMatch();
}

// 目录规则（以 / 结尾的那种）用来直接剪掉整棵子树
static bool chkDirExcluded(const QStringList &rules, const QString &relPath, const QString &name)
{
    for (const QString &raw : rules) {
        QString r = raw.trimmed();
        if (r.isEmpty() || r.startsWith(QLatin1Char('!'))) continue;
        if (!r.endsWith(QLatin1Char('/'))) continue;
        r.chop(1);
        if (r.isEmpty()) continue;

        if (r.startsWith(QLatin1Char('/'))) {                 // /xxx/ 只看备份根下
            const QString pth = r.mid(1);
            if (relPath.compare(pth, Qt::CaseInsensitive) == 0) return true;
            if (relPath.startsWith(pth + QLatin1Char('/'), Qt::CaseInsensitive)) return true;
        } else if (r.contains(QLatin1Char('/'))) {            // a/b/ 任意层级
            if (relPath.compare(r, Qt::CaseInsensitive) == 0) return true;
            if (relPath.endsWith(QLatin1Char('/') + r, Qt::CaseInsensitive)) return true;
        } else {                                              // build/ 只比目录名
            if (name.compare(r, Qt::CaseInsensitive) == 0) return true;
            if (r.contains(QLatin1Char('*')) && chkWildcardMatch(r, name)) return true;
        }
    }
    return false;
}

// 文件级规则：*.o、*.log、Thumbs.db 这类
static bool chkFileExcluded(const QStringList &rules, const QString &name)
{
    for (const QString &raw : rules) {
        const QString r = raw.trimmed();
        if (r.isEmpty() || r.startsWith(QLatin1Char('!'))) continue;
        if (r.endsWith(QLatin1Char('/')) || r.contains(QLatin1Char('/'))) continue;
        if (r.compare(name, Qt::CaseInsensitive) == 0) return true;
        if (r.contains(QLatin1Char('*')) || r.contains(QLatin1Char('?')) || r.contains(QLatin1Char('[')))
            if (chkWildcardMatch(r, name)) return true;
    }
    return false;
}

void KopiaApi::checkChanges(const QString &path)
{
    if (path.isEmpty()) { setError(QStringLiteral("请先选择一个备份目录")); return; }

    m_chkPath = path;
    m_chkRoot = QDir::fromNativeSeparators(QDir(path).absolutePath());
    // "D:/" 这种盘根要保留斜杠，砍掉就变成 "D:"（表示当前目录），会扫错地方
    while (m_chkRoot.length() > 3 && m_chkRoot.endsWith(QLatin1Char('/'))) m_chkRoot.chop(1);
    m_chkStack.clear();
    m_chkFiles = 0;
    m_chkBytes = 0;
    m_chkNewest = 0;
    m_chkExcFiles = 0;
    m_chkExcDirs = 0;
    m_chkDenied = 0;
    m_chkMaxBytes = 0;
    m_chkRules.clear();
    m_chkRunning = true;
    m_chkHasChange = false;
    m_chkVerdict = QStringLiteral("正在检测…");
    m_chkDetail = QStringLiteral("正在读取这个目录的排除规则…");
    emit changeChanged();
    logx(QStringLiteral("变化检测 path=%1").arg(path));

    if (!m_chkTimer) {
        m_chkTimer = new QTimer(this);
        m_chkTimer->setInterval(0);
        connect(m_chkTimer, &QTimer::timeout, this, &KopiaApi::scanStep);
    }

    QUrlQuery q;
    q.addQueryItem("path", path);
    if (!m_localHost.isEmpty()) q.addQueryItem("host", m_localHost);
    if (!m_localUser.isEmpty()) q.addQueryItem("userName", m_localUser);

    sendJson("POST", QStringLiteral("/api/v1/policy/resolve?") + q.query(QUrl::FullyEncoded),
             QJsonObject(), [this](const QJsonDocument &doc, const QString &err) {
        if (err.isEmpty()) {
            const QJsonObject f = doc.object().value("defined").toObject()
                                     .value("files").toObject();
            const QJsonArray ig = f.value("ignore").toArray();
            for (const QJsonValue &v : ig) {
                const QString s = v.toString().trimmed();
                if (!s.isEmpty()) m_chkRules.append(s);
            }
            m_chkMaxBytes = (qint64)f.value("maxFileSize").toDouble();
        } else {
            logx(QStringLiteral("变化检测取规则失败（按无规则扫描）：") + err);
        }

        m_chkStack.clear();
        m_chkStack.append(m_chkRoot);
        m_chkDetail = QStringLiteral("正在扫描本地文件…（排除规则 %1 条）").arg(m_chkRules.size());
        emit changeChanged();
        m_chkTimer->start(0);
    });
}

void KopiaApi::scanStep()
{
    QElapsedTimer budget;
    budget.start();
    // 每轮最多占 40 毫秒，界面不至于卡住
    while (!m_chkStack.isEmpty() && budget.elapsed() < 40) {
        const QString d = m_chkStack.takeFirst();
        const QFileInfoList list = QDir(d).entryInfoList(QDir::Dirs | QDir::Files | QDir::Hidden
                                                        | QDir::System | QDir::NoSymLinks
                                                        | QDir::NoDotAndDotDot);
        if (list.isEmpty() && !QDir(d).exists()) {
            ++m_chkDenied;
            continue;
        }

        for (const QFileInfo &fi : list) {
            const QString abs = fi.absoluteFilePath();
            QString rel = QDir::fromNativeSeparators(abs);
            if (rel.startsWith(m_chkRoot)) rel = rel.mid(m_chkRoot.length());
            while (rel.startsWith(QLatin1Char('/'))) rel = rel.mid(1);

            if (fi.isDir()) {
                if (chkDirExcluded(m_chkRules, rel, fi.fileName())) { ++m_chkExcDirs; continue; }
                m_chkStack.append(abs);
            } else {
                if (chkFileExcluded(m_chkRules, fi.fileName())) { ++m_chkExcFiles; continue; }
                const qint64 sz = fi.size();
                if (m_chkMaxBytes > 0 && sz > m_chkMaxBytes) { ++m_chkExcFiles; continue; }
                ++m_chkFiles;
                m_chkBytes += sz;
                const qint64 t = fi.lastModified().toMSecsSinceEpoch();
                if (t > m_chkNewest) m_chkNewest = t;
            }
        }
    }

    m_chkDetail = QStringLiteral("正在扫描本地文件：已统计 %1 个文件，共 %2")
            .arg(m_chkFiles).arg(formatSize(m_chkBytes));
    emit changeChanged();

    if (!m_chkStack.isEmpty()) return;

    m_chkTimer->stop();
    buildCheckVerdict();
}

void KopiaApi::buildCheckVerdict()
{
    m_chkRunning = false;

    qint64 lastFiles = 0, lastSize = 0, lastMs = 0;
    for (const QVariant &v : m_sources) {
        const QVariantMap m = v.toMap();
        if (m.value("path").toString() != m_chkPath) continue;
        lastFiles = m.value("files").toLongLong();
        lastSize = m.value("size").toLongLong();
        lastMs = m.value("lastTime").toLongLong();
        break;
    }

    QStringList lines;
    lines << QStringLiteral("按当前规则会备份：%1 个文件，共 %2").arg(m_chkFiles).arg(formatSize(m_chkBytes));
    if (m_chkExcDirs > 0 || m_chkExcFiles > 0)
        lines << QStringLiteral("被规则跳过：%1 个文件夹、%2 个文件").arg(m_chkExcDirs).arg(m_chkExcFiles);
    if (m_chkDenied > 0)
        lines << QStringLiteral("有 %1 个目录打不开（权限不足），已跳过").arg(m_chkDenied);
    if (lastMs > 0)
        lines << QStringLiteral("上次快照：%1（%2 个文件，%3）")
                 .arg(formatTime(lastMs)).arg(lastFiles).arg(formatSize(lastSize));

    if (lastMs <= 0) {
        m_chkHasChange = true;
        m_chkVerdict = QStringLiteral("这个目录还没有备份过，建议现在做第一次快照。");
    } else if (m_chkNewest > lastMs + 5000) {
        m_chkHasChange = true;
        m_chkVerdict = QStringLiteral("有改动：最新的文件修改时间是 %1，晚于上次备份。")
                .arg(formatTime(m_chkNewest));
        lines << QStringLiteral("这些文件这次会被重新读取，没改动的部分不会重复上传。");
    } else if (qAbs(m_chkFiles - lastFiles) * 100 > lastFiles * 20
               || qAbs(m_chkBytes - lastSize) * 100 > lastSize * 30) {
        // 没有文件比上次新，但总量差得比较多 —— 多半是删了东西
        m_chkHasChange = true;
        m_chkVerdict = QStringLiteral("数量/体积跟上次差得比较多（上次 %1 个文件 %2，现在 %3 个文件 %4），可能有删除或新增。")
                .arg(lastFiles).arg(formatSize(lastSize))
                .arg(m_chkFiles).arg(formatSize(m_chkBytes));
        lines << QStringLiteral("建议做一次快照收口，快照里会记下当前状态。");
    } else {
        m_chkHasChange = false;
        m_chkVerdict = QStringLiteral("没有检测到新的改动：没有文件比上次备份更新，总量也基本一致，可以不备份。");
        lines << QStringLiteral("提示：只改了内容但保留原修改时间的文件这里查不出来，想彻底确认就直接点「立即快照」，没变的文件不会重复上传。");
        if (m_chkFiles != lastFiles || qAbs(m_chkBytes - lastSize) > 1024 * 1024)
            lines << QStringLiteral("注：本地统计和快照统计的口径略有差别（超长路径、规则匹配细节），差出一小部分是正常的。");
    }

    m_chkDetail = lines.join(QLatin1Char('\n'));
    emit changeChanged();
    logx(QStringLiteral("变化检测完成：%1").arg(m_chkVerdict));
    logx(QStringLiteral("变化检测明细：%1").arg(lines.join(QStringLiteral(" / "))));
}

// ---------------------------------------------------------------- 任务

static QString taskKindZh(const QString &k)
{
    if (k.compare("Repository", Qt::CaseInsensitive) == 0) return QStringLiteral("仓库操作");
    if (k.compare("Snapshot", Qt::CaseInsensitive) == 0)   return QStringLiteral("创建快照");
    if (k.compare("Restore", Qt::CaseInsensitive) == 0)    return QStringLiteral("恢复文件");
    if (k.compare("Verify", Qt::CaseInsensitive) == 0)     return QStringLiteral("校验数据");
    if (k.compare("Maintenance", Qt::CaseInsensitive) == 0) return QStringLiteral("仓库维护");
    return k;
}

static QString taskDescZh(const QString &d)
{
    const QString low = d.trimmed().toLower();
    if (low == QLatin1String("open"))       return QStringLiteral("打开仓库");
    if (low == QLatin1String("create"))     return QStringLiteral("创建仓库");
    if (low == QLatin1String("connect"))    return QStringLiteral("连接仓库");
    if (low == QLatin1String("disconnect")) return QStringLiteral("断开仓库");
    if (low == QLatin1String("upload"))     return QStringLiteral("上传文件");
    if (low == QLatin1String("snapshot"))   return QStringLiteral("生成快照");
    if (low == QLatin1String("delete"))     return QStringLiteral("删除快照");
    if (low == QLatin1String("restore"))    return QStringLiteral("恢复文件");
    return d;
}

static QString taskStatusZh(const QString &s)
{
    if (s == QLatin1String("RUNNING"))  return QStringLiteral("进行中");
    if (s == QLatin1String("SUCCESS"))  return QStringLiteral("已完成");
    if (s == QLatin1String("FAILED"))   return QStringLiteral("失败");
    if (s == QLatin1String("CANCELED")) return QStringLiteral("已取消");
    if (s == QLatin1String("WAITING"))  return QStringLiteral("等待中");
    return s;
}

void KopiaApi::refreshTasks()
{
    getJson(QStringLiteral("/api/v1/tasks"), [this](const QJsonDocument &doc, const QString &err) {
        if (!err.isEmpty()) return;

        QVariantList list;
        const QJsonArray arr = doc.object().value("tasks").toArray();
        for (int i = 0; i < arr.size(); ++i) {
            const QJsonObject t = arr.at(i).toObject();
            QVariantMap m;
            m["id"] = t.value("id").toString();
            m["kind"] = taskKindZh(t.value("kind").toString());
            m["desc"] = taskDescZh(t.value("description").toString());
            m["status"] = taskStatusZh(t.value("status").toString());
            m["progress"] = t.value("progressInfo").toString();
            m["error"] = t.value("errorMessage").toString();
            const qint64 st = toMs(t.value("startTime"));
            m["startText"] = formatTime(st);
            list.prepend(m);
        }
        m_tasks = list;
        emit tasksChanged();
    });
}

void KopiaApi::cancelTask(const QString &id)
{
    sendJson("POST", QStringLiteral("/api/v1/tasks/") + id + QStringLiteral("/cancel"),
             QJsonObject(), [this](const QJsonDocument &, const QString &err) {
        if (!err.isEmpty()) { setError(err); return; }
        refreshTasks();
    });
}

// ---------------------------------------------------------------- 格式化

QString KopiaApi::formatSize(qint64 bytes) const
{
    if (bytes <= 0) return QStringLiteral("0 B");
    const char *u[] = {"B", "KB", "MB", "GB", "TB"};
    double v = bytes;
    int i = 0;
    while (v >= 1000.0 && i < 4) { v /= 1000.0; ++i; }
    return QString::number(v, 'f', v < 10 ? 1 : 0) + QLatin1Char(' ') + u[i];
}

static qint64 normalizeEpoch(qint64 v)
{
    if (v <= 0) return 0;
    if (v > 100000000000000000LL) return v / 1000000;   // 纳秒
    if (v > 100000000000000LL)    return v / 1000;      // 微秒
    if (v > 100000000000LL)       return v;             // 毫秒
    return v * 1000;                                    // 秒
}

// Kopia 的时间字段是 ISO8601 字符串（如 2026-12-07T15:13:23.3371866Z）
static qint64 toMs(const QJsonValue &v)
{
    if (v.isString()) {
        QDateTime dt = QDateTime::fromString(v.toString(), Qt::ISODateWithMs);
        if (!dt.isValid()) dt = QDateTime::fromString(v.toString(), Qt::ISODate);
        return dt.isValid() ? dt.toMSecsSinceEpoch() : 0;
    }
    return normalizeEpoch((qint64)v.toDouble());
}

QString KopiaApi::formatTime(qint64 ms) const
{
    if (ms <= 0) return QStringLiteral("—");
    return QDateTime::fromMSecsSinceEpoch(ms).toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

QString KopiaApi::relativeTime(qint64 ms) const
{
    if (ms <= 0) return QStringLiteral("—");
    const qint64 secs = (QDateTime::currentMSecsSinceEpoch() - ms) / 1000;
    if (secs < 60) return QStringLiteral("刚刚");
    if (secs < 3600) return QStringLiteral("%1 分钟前").arg(secs / 60);
    if (secs < 86400) return QStringLiteral("%1 小时前").arg(secs / 3600);
    if (secs < 86400 * 30) return QStringLiteral("%1 天前").arg(secs / 86400);
    return QStringLiteral("%1 个月前").arg(secs / (86400 * 30));
}
