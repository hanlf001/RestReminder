#ifndef KOPIAAPI_H
#define KOPIAAPI_H

#include <QObject>
#include <QProcess>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVariantList>
#include <QStringList>
#include <QString>
#include <QTimer>
#include <functional>

class KopiaApi : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool serverReady READ serverReady NOTIFY serverReadyChanged)
    Q_PROPERTY(bool serverFailed READ serverFailed NOTIFY serverFailedChanged)
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool snapshotRunning READ snapshotRunning NOTIFY snapshotProgressChanged)
    Q_PROPERTY(QString snapshotProgress READ snapshotProgress NOTIFY snapshotProgressChanged)
    Q_PROPERTY(QString lastBackupText READ lastBackupText NOTIFY snapshotProgressChanged)
    Q_PROPERTY(QString lastBackupPath READ lastBackupPath NOTIFY snapshotProgressChanged)
    Q_PROPERTY(bool maintenanceRunning READ maintenanceRunning NOTIFY maintenanceChanged)
    Q_PROPERTY(bool restoreRunning READ restoreRunning NOTIFY restoreChanged)
    Q_PROPERTY(QString restoreProgress READ restoreProgress NOTIFY restoreChanged)
    Q_PROPERTY(QString lastRestoreText READ lastRestoreText NOTIFY restoreChanged)
    Q_PROPERTY(QString repoLocation READ repoLocation NOTIFY connectedChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    Q_PROPERTY(QVariantList sources READ sources NOTIFY sourcesChanged)
    Q_PROPERTY(QVariantList snapshots READ snapshots NOTIFY snapshotsChanged)
    Q_PROPERTY(QVariantList tasks READ tasks NOTIFY tasksChanged)
    Q_PROPERTY(QString browsePathText READ browsePathText NOTIFY browseChanged)
    Q_PROPERTY(QVariantList browseEntries READ browseEntries NOTIFY browseChanged)
    Q_PROPERTY(bool browseLoading READ browseLoading NOTIFY browseChanged)
    Q_PROPERTY(bool browseAtRoot READ browseAtRoot NOTIFY browseChanged)
    Q_PROPERTY(QString browseSummary READ browseSummary NOTIFY browseChanged)
    Q_PROPERTY(QVariantList ignoreRules READ ignoreRules NOTIFY policyFilesChanged)
    Q_PROPERTY(double ignoreMaxFileMB READ ignoreMaxFileMB NOTIFY policyFilesChanged)
    Q_PROPERTY(bool estimateRunning READ estimateRunning NOTIFY estimateChanged)
    Q_PROPERTY(QString estimateText READ estimateText NOTIFY estimateChanged)
    Q_PROPERTY(QVariantList localEntries READ localEntries NOTIFY localChanged)
    Q_PROPERTY(QString localPathText READ localPathText NOTIFY localChanged)
    Q_PROPERTY(bool localAtRoot READ localAtRoot NOTIFY localChanged)
    Q_PROPERTY(QString localHost READ localHost NOTIFY sourcesChanged)
    Q_PROPERTY(QString localUser READ localUser NOTIFY sourcesChanged)
    Q_PROPERTY(QString selectedPath READ selectedPath NOTIFY selectionChanged)
    Q_PROPERTY(int keepLatest READ keepLatest NOTIFY selectionChanged)
    // 变化检测：扫描本地有没有新增/修改，以及按规则会被排除多少
    Q_PROPERTY(bool changeRunning READ changeRunning NOTIFY changeChanged)
    Q_PROPERTY(bool changeHasChange READ changeHasChange NOTIFY changeChanged)
    Q_PROPERTY(QString changeVerdict READ changeVerdict NOTIFY changeChanged)
    Q_PROPERTY(QString changeDetail READ changeDetail NOTIFY changeChanged)

private:
    void clearConnectedState();

public:
    explicit KopiaApi(QObject *parent = nullptr);
    ~KopiaApi() override;

    // 停止后台 kopia 服务进程（备份窗口闲置一段时间后调用，省掉常驻的 ~57MB 内存）
    void stopServer();

    bool serverReady() const { return m_serverReady; }
    // 备份服务起不来（kopia.exe 缺失、进程拉不起、启动超时）时为真，原因见 serverError()
    bool serverFailed() const { return !m_serverError.isEmpty(); }
    QString serverError() const { return m_serverError; }
    bool connected() const { return m_connected; }
    bool busy() const { return m_busy; }
    bool snapshotRunning() const { return m_snapRunning; }
    QString snapshotProgress() const { return m_snapProgress; }
    QString lastBackupText() const { return m_lastBackupText; }
    QString lastBackupPath() const { return m_lastBackupPath; }
    bool maintenanceRunning() const { return m_maintRunning; }
    bool restoreRunning() const { return m_restRunning; }
    QString restoreProgress() const { return m_restProgress; }
    QString lastRestoreText() const { return m_lastRestoreText; }
    QString repoLocation() const { return m_repoLocation; }
    QString lastError() const { return m_lastError; }
    QVariantList sources() const { return m_sources; }
    bool changeRunning() const { return m_chkRunning; }
    bool changeHasChange() const { return m_chkHasChange; }
    QString changeVerdict() const { return m_chkVerdict; }
    QString changeDetail() const { return m_chkDetail; }
    QVariantList snapshots() const { return m_snapshots; }
    QVariantList tasks() const { return m_tasks; }
    QString browsePathText() const { return m_brPathText; }
    QVariantList browseEntries() const { return m_brEntries; }
    bool browseLoading() const { return m_brLoading; }
    bool browseAtRoot() const { return m_brNames.isEmpty(); }
    QString browseSummary() const { return m_brSummary; }
    QVariantList ignoreRules() const { return m_ignoreRules; }
    double ignoreMaxFileMB() const { return m_ignoreMaxFileMB; }
    bool estimateRunning() const { return m_estRunning; }
    QString estimateText() const { return m_estText; }
    QVariantList localEntries() const { return m_lcEntries; }
    QString localPathText() const { return m_lcPathText; }
    bool localAtRoot() const { return m_lcNames.isEmpty(); }
    QString localHost() const { return m_localHost; }
    QString localUser() const { return m_localUser; }
    QString selectedPath() const { return m_selPath; }
    int keepLatest() const { return m_keepLatest; }

    Q_INVOKABLE void boot();
    Q_INVOKABLE void reportError(const QString &text);
    Q_INVOKABLE void createRepository(const QString &path, const QString &password);
    Q_INVOKABLE void connectRepository(const QString &path, const QString &password);
    Q_INVOKABLE void disconnectRepository();
    Q_INVOKABLE void refreshSources();
    Q_INVOKABLE void refreshAll();
    Q_INVOKABLE void runMaintenance(const QString &password);
    Q_INVOKABLE void addSource(const QString &path);
    // 备份目录排序：0=上移 1=下移 2=置顶 3=置底，顺序记在本机设置里，重启后保持
    Q_INVOKABLE void moveSource(const QString &path, int action);
    // 变化检测：先扫本地（有没有比上次备份更新的文件），再按规则算会被排除多少
    Q_INVOKABLE void checkChanges(const QString &path);
    Q_INVOKABLE void removeSource(const QString &host, const QString &user, const QString &path);
    Q_INVOKABLE void changeSourcePath(const QString &host, const QString &user,
                                      const QString &oldPath, const QString &newPath);
    Q_INVOKABLE void snapshotNow(const QString &host, const QString &user, const QString &path);
    Q_INVOKABLE void selectSource(const QString &host, const QString &user, const QString &path);
    Q_INVOKABLE void loadSnapshots(const QString &host, const QString &user, const QString &path);
    Q_INVOKABLE void saveRetention(int keepLatest);
    Q_INVOKABLE void deleteSnapshot(const QString &snapshotId);
    Q_INVOKABLE void restoreSnapshot(const QString &rootId, const QString &target);
    Q_INVOKABLE void browseSnapshot(const QString &snapshotId, const QString &rootObj);
    Q_INVOKABLE void browseEnter(const QString &name, const QString &obj);
    Q_INVOKABLE void browseBack();
    Q_INVOKABLE void browseClose();
    Q_INVOKABLE void restorePartial(const QString &targetFolder, bool isFile, const QString &fileName);
    Q_INVOKABLE void loadIgnoreRules(const QString &host, const QString &user, const QString &path);
    Q_INVOKABLE void saveIgnoreRules(const QString &host, const QString &user, const QString &path,
                                     const QVariantList &rules, double maxFileMB);
    Q_INVOKABLE void estimateSource(const QString &path, const QVariantList &rules, double maxFileMB);
    Q_INVOKABLE void addIgnoreRule(const QString &rule);
    // 规则导出/导入：导出成 JSON 文本，导入支持本程序导出的 JSON、kopia policy export 的 JSON、以及 .kopiaignore 纯文本
    Q_INVOKABLE void exportRules(const QString &filePath, const QVariantList &rules, double maxFileMB);
    Q_INVOKABLE void importRules(const QString &filePath);
    // 上次导出/导入规则所在的文件夹，下次打开对话框直接从这儿开始
    Q_INVOKABLE QString rulesDir() const;
    Q_INVOKABLE void removeIgnoreRule(const QString &rule);
    Q_INVOKABLE void clearEstimate();
    Q_INVOKABLE void openLocalPicker(const QString &rootPath);
    Q_INVOKABLE void localEnter(const QString &name);
    Q_INVOKABLE void localBack();
    Q_INVOKABLE void toggleLocalEntry(const QString &relPath, bool isDir, bool checked);
    Q_INVOKABLE void setLocalAll(bool checked);
    Q_INVOKABLE void refreshTasks();
    Q_INVOKABLE void cancelTask(const QString &id);

    Q_INVOKABLE QString formatSize(qint64 bytes) const;
    Q_INVOKABLE QString formatTime(qint64 unixNanos) const;
    Q_INVOKABLE QString relativeTime(qint64 unixNanos) const;

signals:
    void serverReadyChanged();
    void serverFailedChanged();
    void connectedChanged();
    void busyChanged();
    void snapshotProgressChanged();
    void maintenanceChanged();
    void restoreChanged();
    void sourcesChanged();
    void changeChanged();
    void snapshotsChanged();
    void tasksChanged();
    void selectionChanged();
    void browseChanged();
    void policyFilesChanged();
    void estimateChanged();
    void localChanged();
    void lastErrorChanged();
    void message(const QString &text);
    // 保存排除规则的结果，专门给规则对话框就地显示（模态框上面看不到右下角的提示）
    void policySaved(const QString &text, bool ok);
    // 导入规则后把条数和单文件上限回报给界面
    void rulesImported(int count, double maxFileMB);
    void errorOccurred(const QString &text);

private:
    typedef std::function<void(const QJsonDocument &, const QString &)> Callback;

    void setServerReady(bool v);
    void setServerError(const QString &e);
    QString notReadyError() const;
    void setBusy(bool v);
    void setError(const QString &e);
    void ensureServer();
    void checkStaleConfig();
    void pollServer(int attempt);
    void watchSnapshot();
    void pollSnapshotTask();
    void setSnapProgress(bool running, const QString &text);
    void watchRestore();
    void loadBrowseDir();
    void pollEstimate();
    void loadLocalDir();
    bool excludedByRules(const QString &relPath, bool isDir, bool *byParent) const;
    void pollRestoreTask();
    void setRestoreProgress(bool running, const QString &text);
    void waitConnected(int attempt);
    void finishConnect(const QJsonDocument &doc);
    void fetchStatus();
    void handleStatus(const QJsonDocument &doc);

    void getJson(const QString &path, Callback cb);
    void applyHeaders(QNetworkRequest &req) const;
    void bootstrapSession();
    void sendJson(const QByteArray &method, const QString &path, const QJsonObject &body, Callback cb);

    static QString sourceQuery(const QString &host, const QString &user, const QString &path);

    QProcess *m_proc = nullptr;
    void *m_job = nullptr;              // Windows 作业对象：主进程一退出，系统把 kopia 一起结束（不留孤儿）
    QTimer *m_statusTimer = nullptr;
    QTimer *m_snapTimer = nullptr;
    bool m_snapRunning = false;
    QString m_snapProgress;
    QString m_lastBackupText;
    QString m_lastBackupPath;
    QString m_snapTargetPath;
    bool m_maintRunning = false;
    qint64 m_repoBytesBefore = 0;
    QTimer *m_restTimer = nullptr;
    bool m_restRunning = false;
    QString m_restProgress;
    QString m_lastRestoreText;
    QString m_restTarget;
    qint64 m_restStartMs = 0;
    int m_restTicks = 0;

    static qint64 dirSize(const QString &path);
    // 备份目录的显示顺序（用户自定义，存 QSettings）
    QStringList sourceOrder() const;
    void saveSourceOrder(const QStringList &order);
    void applySourceOrder(QVariantList &list);
    // 变化检测内部流程
    void scanStep();
    void buildCheckVerdict();
    qint64 m_snapStartMs = 0;
    int m_snapTicks = 0;
    QNetworkAccessManager m_nam;
    QString m_base;
    QString m_csrf;
    QString m_serverUser;
    QString m_serverPass;

    bool m_serverReady = false;
    QString m_serverError;              // 非空 = 服务起不来，内容是原因
    bool m_connected = false;
    bool m_busy = false;
    QString m_repoLocation;
    QString m_lastError;
    QVariantList m_sources;
    QVariantList m_snapshots;
    QVariantList m_tasks;
    QString m_brSnapId;
    QString m_brRootName;
    QStringList m_brNames;
    QStringList m_brObjs;
    QVariantList m_brEntries;
    bool m_brLoading = false;
    QString m_brPathText;
    QString m_brSummary;
    QVariantList m_ignoreRules;
    double m_ignoreMaxFileMB = 0;
    bool m_estRunning = false;
    QString m_estText;
    QString m_lcRoot;
    QStringList m_lcNames;
    QVariantList m_lcEntries;
    QString m_lcPathText;
    QTimer *m_estTimer = nullptr;
    qint64 m_estStartMs = 0;
    int m_estTicks = 0;
    QString m_localHost;
    QString m_localUser;

    QString m_selHost;
    QString m_selUser;
    QString m_selPath;
    int m_keepLatest = 3;

    // 变化检测状态
    bool m_chkRunning = false;
    bool m_chkHasChange = false;
    int m_chkPhase = 0;                 // 0 空闲 1 扫本地
    QString m_chkPath;
    QString m_chkRoot;
    QString m_chkVerdict;
    QString m_chkDetail;
    QStringList m_chkStack;
    QStringList m_chkRules;
    qint64 m_chkFiles = 0;
    qint64 m_chkBytes = 0;
    qint64 m_chkNewest = 0;             // 本地最新修改时间（毫秒）
    qint64 m_chkMaxBytes = 0;
    qint64 m_chkExcFiles = 0;
    qint64 m_chkExcDirs = 0;
    qint64 m_chkDenied = 0;
    QTimer *m_chkTimer = nullptr;

    QString m_kopiaExe;
};

#endif // KOPIAAPI_H