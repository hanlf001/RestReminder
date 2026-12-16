#ifndef BACKUPDIALOG_H
#define BACKUPDIALOG_H

#include <QDialog>
#include <QString>
#include <QList>
#include <QVariantMap>
#include <QPointer>

class KopiaApi;
class RulesDialog;

class QLabel;
class QLineEdit;
class QPushButton;
class QListWidget;
class QStackedWidget;
class QTimer;
class QProgressBar;
class QFrame;

// 备份与恢复主窗口：整体对齐 Kopia qml-ui 客户端——
// 深色侧栏（232px）+ 浅灰内容区 + 白色圆角卡片，三页导航：快照 / 策略 / 任务。
// 排除规则、变化检测收进对话框（RulesDialog / CheckDialog），保留份数放策略页。
class BackupDialog : public QDialog {
    Q_OBJECT
public:
    explicit BackupDialog(QWidget* parent = nullptr);
    ~BackupDialog() override;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void applyTheme();

    QWidget* buildSidebar();
    QWidget* buildConnectCard();
    QWidget* buildBackupPage();     // 快照页：左源列表卡 + 右快照历史卡
    QWidget* buildPolicyPage();     // 策略页：保留最近快照数
    QWidget* buildTasksPage();      // 任务页：任务卡片列表
    QWidget* makeSourceCard(const QVariantMap& m, int index);
    QWidget* makeSnapshotCard(const QVariantMap& m);
    QWidget* makeTaskCard(const QVariantMap& m);

    void wireApi();

    void refreshSourceTable();
    void refreshSnapshotTable();
    void refreshTaskTable();
    void refreshSourceSelection();
    void updateSidebar();
    void updateButtons();
    void updateProgressCards();
    void updatePolicyPage();
    void switchPage(int index);
    void positionOverlays();

    bool currentSource(QString* host, QString* user, QString* path) const;
    QString currentSnapshotId() const;
    QString currentSnapshotRootId() const;

    void selectRowByPath(const QString& path);
    void setStatusText(const QString& text, bool error = false);
    void openRulesDialog();
    void openCheckDialog();
    void openBrowseDialog();
    void openBrowseDialogFor(const QString& snapId, const QString& rootId);
    void restoreWhole(const QString& rootId);
    void deleteSnapshotById(const QString& snapId);
    void openLocalPicker(QWidget* parent = nullptr);

    KopiaApi* api = nullptr;

    // ---- 外壳
    QWidget* m_content = nullptr;
    QWidget* m_overlay = nullptr;      // 盖在内容区上的浮层：忙碌胶囊 + 提示条
    QFrame* m_busy = nullptr;
    QLabel* m_toast = nullptr;
    QTimer* m_toastTimer = nullptr;
    QTimer* m_serverIdleTimer = nullptr;   // 窗口关掉后过几分钟把 kopia 服务停掉，省内存
    QStackedWidget* stack = nullptr;
    QList<QPushButton*> navButtons;
    QLabel* repoStateLabel = nullptr;
    QLabel* repoPathLabel = nullptr;
    QWidget* repoDot = nullptr;
    QPushButton* disconnectBtn = nullptr;

    // ---- 快照页
    QWidget* connectHost = nullptr;    // 未连接时占满内容区，里面居中放连接卡
    QWidget* connectCard = nullptr;
    QWidget* colsWidget = nullptr;     // 已连接时显示：页头 + 两栏
    QLabel* connectStatusLabel = nullptr;
    QLabel* connError = nullptr;        // 连接页里的错误行（对齐 QML 的 api.lastError）
    QPushButton* repoCreateBtn = nullptr;
    QPushButton* repoConnectBtn = nullptr;
    QListWidget* srcList = nullptr;
    QLabel* srcEmptyHint = nullptr;
    QPushButton* addBtn = nullptr;
    QPushButton* refreshBtn = nullptr;

    QLabel* snapTitle = nullptr;        // 右卡卡头：当前源路径 + N 个历史快照
    QLabel* snapSub = nullptr;
    QPushButton* checkBtn = nullptr;
    QPushButton* rulesBtn = nullptr;
    QPushButton* renameBtn = nullptr;
    QPushButton* delSrcBtn = nullptr;
    QPushButton* snapNowBtn = nullptr;

    QListWidget* snapList = nullptr;
    QLabel* snapEmptyHint = nullptr;

    // 备份 / 恢复进度卡（在右卡内部，对齐 QML）
    QFrame* bakCard = nullptr;
    QLabel* bakKind = nullptr;
    QLabel* bakText = nullptr;
    QProgressBar* bakBar = nullptr;
    QFrame* rstCard = nullptr;
    QLabel* rstKind = nullptr;
    QLabel* rstText = nullptr;
    QProgressBar* rstBar = nullptr;

    // ---- 策略页
    QWidget* polBody = nullptr;
    QWidget* polEmpty = nullptr;
    QLabel* polPath = nullptr;
    QLabel* polValue = nullptr;
    QPushButton* polMinus = nullptr;
    QPushButton* polPlus = nullptr;

    // ---- 任务页
    QListWidget* taskList = nullptr;
    QWidget* taskEmpty = nullptr;
    QPushButton* maintBtn = nullptr;
    QTimer* taskTimer = nullptr;

    // ---- 连接卡
    QLineEdit* repoEdit = nullptr;
    QLineEdit* passEdit = nullptr;
    QLineEdit* pass2Edit = nullptr;
    QLabel* passWarn = nullptr;

    bool m_updatingTable = false;
    QString m_lastRestoreDir;
    QPointer<RulesDialog> m_rulesDlg;
};

// 排除规则对话框（对齐 QML 的 rulesDlg）：预设、规则列表、添加、
// 单文件上限、预估大小、勾选内容、导入导出；绑定打开时选中的那个备份源
class RulesDialog : public QDialog {
    Q_OBJECT
public:
    RulesDialog(KopiaApi* api, const QString& host, const QString& user,
                const QString& path, QWidget* parent = nullptr);

signals:
    void pickRequested();               // 「勾选内容…」转给主窗口处理

private:
    void reload();
    void addRule(const QString& rule);
    void removeRule(const QString& rule);
    void showMsg(const QString& text, bool bad);
    QVariantList currentRules() const;
    void save();
    void runEstimate();
    void exportRules();
    void importRules();
    void updateEstimateRow();
    double maxMbValue() const;

    KopiaApi* api = nullptr;
    QString m_host;
    QString m_user;
    QString m_path;
    bool m_maxLoaded = false;
    QListWidget* list = nullptr;
    QLabel* listEmpty = nullptr;
    QLineEdit* addEdit = nullptr;
    QLineEdit* maxEdit = nullptr;
    QLabel* estText = nullptr;
    QPushButton* estBtn = nullptr;
    QLabel* msg = nullptr;
};

// 变化检测对话框（对齐 QML 的 checkDlg）：结论色块 + 明细，随扫描实时刷新
class CheckDialog : public QDialog {
    Q_OBJECT
public:
    explicit CheckDialog(KopiaApi* api, QWidget* parent = nullptr);

private:
    void refresh();

    KopiaApi* api = nullptr;
    QLabel* pathLabel = nullptr;
    QFrame* verdictBox = nullptr;
    QLabel* verdict = nullptr;
    QLabel* detail = nullptr;
    QProgressBar* bar = nullptr;
    QPushButton* snapBtn = nullptr;
};

// 浏览某条快照里的内容，挑一个文件/文件夹单独恢复
class SnapshotBrowseDialog : public QDialog {
    Q_OBJECT
public:
    SnapshotBrowseDialog(KopiaApi* api, const QString& snapshotId,
                         const QString& rootObj, QWidget* parent = nullptr);
    ~SnapshotBrowseDialog() override;

private:
    QWidget* makeRow(const QVariantMap& m);
    void reload();
    void restoreItem(const QString& name, bool isDir);

    KopiaApi* api = nullptr;
    QListWidget* list = nullptr;
    QLabel* listEmpty = nullptr;
    QLabel* pathLabel = nullptr;
    QLabel* summaryLabel = nullptr;
    QPushButton* upBtn = nullptr;
    QString m_lastDir;
};

#endif // BACKUPDIALOG_H
