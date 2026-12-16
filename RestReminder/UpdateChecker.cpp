#include "UpdateChecker.h"
#include "UiKit.h"
#include "version.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCryptographicHash>
#include <QPushButton>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QProcess>
#include <QProgressDialog>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>
#include <QUrl>

#include <atomic>
#include <functional>
#include <memory>
#include <string>

#include <windows.h>
#include <winhttp.h>

namespace {

// RAII：保证句柄一定释放
struct Handle {
    HINTERNET h = nullptr;
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() {
        if (h)
            WinHttpCloseHandle(h);
    }
};

QString lastErrorText(const QString& what) {
    return QStringLiteral("%1（WinHTTP 错误码 %2）").arg(what).arg(GetLastError());
}

bool prepareRequest(const QString& url, Handle* session, Handle* conn, Handle* req, QString* error) {
    const std::wstring wurl = url.toStdWString();

    URL_COMPONENTS uc;
    ZeroMemory(&uc, sizeof(uc));
    uc.dwStructSize = sizeof(uc);
    uc.dwSchemeLength = static_cast<DWORD>(-1);
    uc.dwHostNameLength = static_cast<DWORD>(-1);
    uc.dwUrlPathLength = static_cast<DWORD>(-1);
    uc.dwExtraInfoLength = static_cast<DWORD>(-1);

    if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) {
        *error = QStringLiteral("更新地址格式不正确：%1").arg(url);
        return false;
    }

    std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
    std::wstring path(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (uc.dwExtraInfoLength > 0)
        path += std::wstring(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    if (path.empty())
        path = L"/";

    // AUTOMATIC_PROXY 会读取系统代理设置（PAC / WinINET，Clash 之类开"系统代理"就能生效），
    // DEFAULT_PROXY 读的是 WinHTTP 机器级配置，通常为空、等于直连，
    // 在国内直连 github.com 基本超时，所以优先用自动代理。
    session->h = WinHttpOpen(L"RestReminder-Updater/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                             WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session->h) {
        // 老系统不支持 AUTOMATIC_PROXY 时退回默认配置
        session->h = WinHttpOpen(L"RestReminder-Updater/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                 WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!session->h) {
        *error = lastErrorText(QStringLiteral("初始化网络失败"));
        return false;
    }
    WinHttpSetTimeouts(session->h, 10000, 10000, 30000, 60000);

    conn->h = WinHttpConnect(session->h, host.c_str(), uc.nPort, 0);
    if (!conn->h) {
        *error = lastErrorText(QStringLiteral("无法连接更新服务器"));
        return false;
    }

    const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    req->h = WinHttpOpenRequest(conn->h, L"GET", path.c_str(), nullptr,
                                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!req->h) {
        *error = lastErrorText(QStringLiteral("创建请求失败"));
        return false;
    }

    // 对象存储 / CDN 常用跳转，这里允许自动跟随
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(req->h, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));
    return true;
}

bool sendRequest(HINTERNET req, QString* error) {
    if (!WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        *error = lastErrorText(QStringLiteral("发送请求失败"));
        return false;
    }
    if (!WinHttpReceiveResponse(req, nullptr)) {
        *error = lastErrorText(QStringLiteral("接收响应失败"));
        return false;
    }

    DWORD status = 0;
    DWORD size = sizeof(status);
    if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                             WINHTTP_NO_HEADER_INDEX)) {
        *error = QStringLiteral("无法读取 HTTP 状态码");
        return false;
    }
    if (status != 200) {
        *error = QStringLiteral("服务器返回 HTTP %1").arg(status);
        return false;
    }
    return true;
}

qint64 contentLength(HINTERNET req) {
    quint64 len = 0;
    DWORD size = sizeof(len);
    if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &len, &size,
                            WINHTTP_NO_HEADER_INDEX))
        return static_cast<qint64>(len);
    return -1;
}

// 取一个小文本（version.json）。exitFlag 置位（程序退出中）就尽快返回
bool httpGetText(const QString& url, QString* body, QString* error, const std::atomic_bool* exitFlag) {
    Handle session, conn, req;
    if (!prepareRequest(url, &session, &conn, &req, error))
        return false;
    if (!sendRequest(req.h, error))
        return false;

    QByteArray data;
    while (true) {
        if (exitFlag && exitFlag->load()) {
            *error = QStringLiteral("已取消");
            return false;
        }
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req.h, &avail)) {
            *error = lastErrorText(QStringLiteral("读取响应失败"));
            return false;
        }
        if (avail == 0)
            break;

        QByteArray chunk;
        chunk.resize(static_cast<int>(avail));
        DWORD read = 0;
        if (!WinHttpReadData(req.h, chunk.data(), avail, &read)) {
            *error = lastErrorText(QStringLiteral("读取响应失败"));
            return false;
        }
        if (read == 0)
            break;
        data.append(chunk.constData(), static_cast<int>(read));
        if (data.size() > 1024 * 1024) {
            *error = QStringLiteral("version.json 体积异常（超过 1MB）");
            return false;
        }
    }

    *body = QString::fromUtf8(data);
    return true;
}

// 下载安装包到本地文件
bool httpDownload(const QString& url, const QString& filePath, qint64* totalOut,
                  const std::function<bool(qint64, qint64)>& progress, QString* error) {
    Handle session, conn, req;
    if (!prepareRequest(url, &session, &conn, &req, error))
        return false;
    if (!sendRequest(req.h, error))
        return false;

    const qint64 total = contentLength(req.h);
    if (totalOut)
        *totalOut = total;

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        *error = QStringLiteral("无法写入下载文件：%1").arg(filePath);
        return false;
    }

    qint64 received = 0;
    while (true) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req.h, &avail)) {
            *error = lastErrorText(QStringLiteral("下载中断"));
            file.close();
            QFile::remove(filePath);
            return false;
        }
        if (avail == 0)
            break;

        if (progress && !progress(received, total)) {
            *error = QStringLiteral("已取消");
            file.close();
            QFile::remove(filePath);
            return false;
        }

        QByteArray chunk;
        chunk.resize(static_cast<int>(avail));
        DWORD read = 0;
        if (!WinHttpReadData(req.h, chunk.data(), avail, &read)) {
            *error = lastErrorText(QStringLiteral("下载中断"));
            file.close();
            QFile::remove(filePath);
            return false;
        }
        if (read == 0)
            break;

        const qint64 written = file.write(chunk.constData(), static_cast<int>(read));
        if (written <= 0) {
            *error = QStringLiteral("写入下载文件失败");
            file.close();
            QFile::remove(filePath);
            return false;
        }
        received += written;
    }

    file.close();

    if (received <= 0) {
        *error = QStringLiteral("下载内容为空");
        QFile::remove(filePath);
        return false;
    }
    if (progress)
        progress(received, total);
    return true;
}

QString sha256OfFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file))
        return QString();
    return QString::fromLatin1(hash.result().toHex());
}

QString manifestUrl() {
    QSettings settings(AppSettings::org(), AppSettings::app());
    QString base = settings.value(QStringLiteral("updateUrl"),
                                  QString::fromLatin1(APP_UPDATE_URL)).toString().trimmed();
    if (base.isEmpty())
        return QString();
    if (base.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
        return base;
    if (!base.endsWith(QLatin1Char('/')))
        base += QLatin1Char('/');
    return base + QStringLiteral("version.json");
}

// 更新服务器连不上时的兜底：跳到仓库的发行版页面，让用户手动下载
bool hasDownloadPage() {
    return !QString::fromLatin1(APP_REPO_URL).isEmpty();
}

void openDownloadPage() {
    QDesktopServices::openUrl(QUrl(QString::fromLatin1(APP_REPO_URL) +
                                   QStringLiteral("/releases/latest")));
}

// 连不上更新服务器时的提示：不硬报错，引导用户去下载页手动下载
void showCheckFailure(QWidget* window, const QString& title, const QString& text,
                      const QString& detail) {
    QMessageBox box(window);
    box.setWindowTitle(title);
    box.setIcon(QMessageBox::Information);
    box.setText(text);
    if (!detail.isEmpty())
        box.setInformativeText(detail);
    QAbstractButton* openBtn = nullptr;
    if (hasDownloadPage())
        openBtn = box.addButton(QStringLiteral("打开下载页面"), QMessageBox::ActionRole);
    box.addButton(QStringLiteral("关闭"), QMessageBox::RejectRole);
    box.exec();
    if (openBtn && box.clickedButton() == openBtn)
        openDownloadPage();
}

// "1.0.10" 和 "1.0.9" 必须按数字比，不能按字符串比
int compareVersions(const QString& a, const QString& b) {
    const QStringList pa = a.split(QLatin1Char('.'));
    const QStringList pb = b.split(QLatin1Char('.'));
    const int count = qMax(pa.size(), pb.size());
    for (int i = 0; i < count; ++i) {
        const int va = (i < pa.size()) ? pa.at(i).toInt() : 0;
        const int vb = (i < pb.size()) ? pb.at(i).toInt() : 0;
        if (va != vb)
            return (va > vb) ? 1 : -1;
    }
    return 0;
}

} // namespace

UpdateChecker::UpdateChecker(QWidget* window, QObject* parent)
    : QObject(parent), window_(window) {}

UpdateChecker::~UpdateChecker() {
    // 退出时若还有后台线程在跑：先让它知道要收手（不再回主线程碰 this），再等一会儿
    if (exitFlag_)
        exitFlag_->store(true);
    if (thread_ && thread_->isRunning())
        thread_->wait(5000);
}

void UpdateChecker::checkAtStartup() {
    if (manifestUrl().isEmpty())
        return;   // 没配置更新地址，静默跳过
    check(true, nullptr);
}

void UpdateChecker::checkManually(QWidget* window) {
    check(false, window);
}

QWidget* UpdateChecker::dialogParent() const {
    return flowWindow_ ? static_cast<QWidget*>(flowWindow_) : window_;
}

void UpdateChecker::check(bool silent, QWidget* window) {
    if (busy_)     // 正在检查，或正在下载安装包
        return;

    const QString url = manifestUrl();
    // 从这一刻到本轮检查结束，结果弹窗都挂在调用方给的窗口上（比如设置窗口）
    flowWindow_ = window;
    if (url.isEmpty()) {
        if (!silent) {
            showCheckFailure(dialogParent(), QStringLiteral("检查更新"),
                QStringLiteral("当前版本没有配置自动更新服务器。\n\n"
                               "可以直接到项目的下载页面获取最新安装包。"),
                QStringLiteral("源码自行编译时，可在 version.h 填 APP_UPDATE_URL，"
                               "或在注册表 HKCU\\Software\\MyCompany\\RestReminderApp "
                               "下新建字符串值 updateUrl。"));
        }
        return;
    }

    busy_ = true;
    emit busyChanged(true);

    auto exitFlag = std::make_shared<std::atomic_bool>(false);
    exitFlag_ = exitFlag;
    QThread* thread = QThread::create([this, url, silent, exitFlag]() {
        QString body;
        QString error;
        const bool ok = httpGetText(url, &body, &error, exitFlag.get());
        if (exitFlag->load())
            return;   // 程序正在退出，不要再回主线程碰 this
        QMetaObject::invokeMethod(this, [this, ok, body, error, silent]() {
            // 检查已经结束：先让「软件更新」页的按钮恢复，再弹结果（弹窗要等用户关）。
            // 结果里如果接着下载安装，那边会自己再报一次“忙碌”
            busy_ = false;
            emit busyChanged(false);
            handleManifest(ok, body, error, silent);
        }, Qt::QueuedConnection);
    });
    thread_ = thread;
    connect(thread, &QThread::finished, this, [this, thread]() {
        if (thread_ == thread)
            thread_ = nullptr;
        thread->deleteLater();
    });
    thread->start();
}

void UpdateChecker::handleManifest(bool ok, const QString& body, const QString& error, bool silent) {
    // 检查是异步的，到这里时发起检查的窗口（比如设置窗口）可能已经关了，
    // 所以每处都现取 dialogParent()，不要提前存成裸指针
    if (!ok) {
        if (!silent) {
            showCheckFailure(dialogParent(), QStringLiteral("检查更新失败"),
                QStringLiteral("无法获取更新信息，多半是网络连不上更新服务器。\n\n"
                               "可以打开项目的下载页面手动获取最新安装包。"),
                error);
        }
        return;
    }

    QJsonParseError parseError;
    QJsonDocument doc = QJsonDocument::fromJson(body.toUtf8(), &parseError);
    if (!doc.isObject()) {
        if (!silent)
            QMessageBox::warning(dialogParent(), QStringLiteral("检查更新失败"),
                QStringLiteral("version.json 格式不正确：%1").arg(parseError.errorString()));
        return;
    }

    const QJsonObject obj = doc.object();
    const QString version = obj.value(QStringLiteral("version")).toString().trimmed();
    const QString url = obj.value(QStringLiteral("url")).toString().trimmed();
    const QString sha256 = obj.value(QStringLiteral("sha256")).toString().trimmed();
    const QString notes = obj.value(QStringLiteral("notes")).toString().trimmed();

    if (version.isEmpty() || url.isEmpty()) {
        if (!silent)
            QMessageBox::warning(dialogParent(), QStringLiteral("检查更新失败"),
                QStringLiteral("version.json 缺少 version 或 url 字段。"));
        return;
    }

    const QString current = QString::fromLatin1(APP_VERSION_STR);
    if (compareVersions(version, current) <= 0) {
        if (!silent) {
            QMessageBox::information(dialogParent(), QStringLiteral("检查更新"),
                QStringLiteral("当前已是最新版本（%1）。").arg(current));
        }
        return;
    }

    // 校验值必须存在且是合法的 SHA256：缺了它就没法确认下载到的是不是真安装包，宁可不更新
    bool shaValid = (sha256.size() == 64);
    for (int i = 0; shaValid && i < sha256.size(); ++i) {
        const QChar ch = sha256.at(i);
        shaValid = (ch >= QLatin1Char('0') && ch <= QLatin1Char('9'))
                || (ch >= QLatin1Char('a') && ch <= QLatin1Char('f'))
                || (ch >= QLatin1Char('A') && ch <= QLatin1Char('F'));
    }
    if (!shaValid) {
        if (!silent)
            QMessageBox::warning(dialogParent(), QStringLiteral("检查更新失败"),
                QStringLiteral("更新清单（version.json）缺少有效的 sha256 校验值，"
                               "无法确认安装包是否完整可信，已取消本次更新。\n\n"
                               "请联系发布者重新生成 version.json，或打开下载页面手动下载。"));
        return;
    }

    QString text = QStringLiteral("发现新版本 %1（当前 %2）。").arg(version, current);
    if (!notes.isEmpty())
        text += QStringLiteral("\n\n更新说明：\n%1").arg(notes);
    text += QStringLiteral("\n\n现在下载并安装吗？安装时会自动关闭再重启程序。");

    if (!Ui::confirm(dialogParent(), QStringLiteral("发现新版本"), text,
                     QStringLiteral("下载并安装")))
        return;

    downloadAndInstall(version, url, sha256, notes);
}

void UpdateChecker::downloadAndInstall(const QString& version, const QString& url,
                                       const QString& sha256, const QString& notes) {
    Q_UNUSED(notes);
    if (busy_)
        return;
    if (sha256.trimmed().isEmpty()) {
        // 兜底：没有校验值绝不下载安装
        QMessageBox::warning(dialogParent(), QStringLiteral("检查更新失败"),
            QStringLiteral("更新清单缺少 sha256 校验值，无法确认安装包是否完整可信，已取消本次更新。"));
        return;
    }

    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
        + QStringLiteral("/updates");
    QDir().mkpath(dir);
    const QString filePath = dir + QStringLiteral("/RestReminder-") + version
        + QStringLiteral("-setup.exe");

    // 下载进度窗挂在常驻的主窗口上，而不是发起检查的窗口：
    // 设置窗口中途被关掉时，进度窗和它的「取消」按钮还得在
    QProgressDialog* progress = new QProgressDialog(QStringLiteral("正在下载新版本…"),
                                                    QStringLiteral("取消"), 0, 0, window_);
    progress->setWindowTitle(QStringLiteral("检查更新"));
    progress->setWindowModality(Qt::WindowModal);
    progress->setMinimumDuration(0);
    progress->setAutoClose(false);
    progress->setAutoReset(false);
    progress->setValue(0);
    progress->show();

    auto cancelled = std::make_shared<std::atomic_bool>(false);
    auto exitFlag = std::make_shared<std::atomic_bool>(false);
    exitFlag_ = exitFlag;
    auto lastTick = std::make_shared<qint64>(0);
    connect(progress, &QProgressDialog::canceled, this, [cancelled]() { cancelled->store(true); });

    busy_ = true;
    emit busyChanged(true);

    QThread* thread = QThread::create([this, url, filePath, sha256, progress, cancelled, exitFlag, lastTick]() {
        QString error;
        qint64 total = -1;

        const bool downloaded = httpDownload(url, filePath, &total,
            [this, progress, cancelled, exitFlag, lastTick](qint64 received, qint64 totalBytes) -> bool {
                if (cancelled->load() || exitFlag->load())
                    return false;
                const qint64 now = QDateTime::currentMSecsSinceEpoch();
                const bool forced = (received == totalBytes) || (*lastTick == 0);
                if (!forced && now - *lastTick < 150)
                    return true;
                *lastTick = now;
                QMetaObject::invokeMethod(this, [progress, received, totalBytes]() {
                    if (progress->maximum() != 1000)
                        progress->setMaximum(1000);
                    if (totalBytes > 0)
                        progress->setValue(static_cast<int>(received * 1000 / totalBytes));
                }, Qt::QueuedConnection);
                return true;
            }, &error);

        bool ok = downloaded;
        if (ok && !sha256.isEmpty()) {
            const QString actual = sha256OfFile(filePath);
            if (actual.isEmpty() || actual.compare(sha256, Qt::CaseInsensitive) != 0) {
                ok = false;
                error = QStringLiteral("安装包校验失败（SHA256 不一致），文件已删除。");
                QFile::remove(filePath);
            }
        }

        if (exitFlag->load())
            return;   // 程序正在退出，不要回主线程碰 this

        QMetaObject::invokeMethod(this, [this, ok, error, filePath, progress, cancelled]() {
            busy_ = false;
            emit busyChanged(false);
            progress->close();
            progress->deleteLater();

            if (!ok) {
                if (cancelled->load())
                    return;   // 用户自己取消的，不弹错误
                QMessageBox::warning(window_, QStringLiteral("下载失败"), error);
                return;
            }
            installAndRestart(filePath);
        }, Qt::QueuedConnection);
    });
    thread_ = thread;
    connect(thread, &QThread::finished, this, [this, thread]() {
        if (thread_ == thread)
            thread_ = nullptr;
        thread->deleteLater();
    });
    thread->start();
}

void UpdateChecker::installAndRestart(const QString& filePath) {
    if (!QFileInfo::exists(filePath)) {
        QMessageBox::warning(window_, QStringLiteral("安装失败"),
            QStringLiteral("找不到已下载的安装包：\n%1").arg(filePath));
        return;
    }

    const bool started = QProcess::startDetached(filePath, QStringList()
        << QStringLiteral("/SILENT")
        << QStringLiteral("/CLOSEAPPLICATIONS")
        << QStringLiteral("/RESTARTAPPLICATIONS"));

    if (!started) {
        QMessageBox::warning(window_, QStringLiteral("安装失败"),
            QStringLiteral("无法启动安装程序，请手动安装：\n%1").arg(filePath));
        return;
    }

    // 安装包要覆盖正在运行的 exe，所以这里必须先退出
    QApplication::quit();
}
