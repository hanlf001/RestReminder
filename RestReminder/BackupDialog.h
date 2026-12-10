#ifndef BACKUPDIALOG_H
#define BACKUPDIALOG_H

#include <QDialog>
#include <QString>
#include <QList>

class KopiaApi;

class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QPlainTextEdit;
class QDoubleSpinBox;
class QSpinBox;
class QProgressBar;
class QWidget;
class QListWidget;
class QStackedWidget;
class QComboBox;
class QTimer;

// 备份与恢复主窗口：把 Kopia 的源管理 / 快照 / 恢复 / 排除规则搬到 RestReminder 里
// 界面按与原 QML 客户端同一套视觉语言重做：深色侧栏 + 浅灰内容区 + 白色圆角卡片
class BackupDialog : public QDialog {
    Q_OBJECT
public:
    explicit BackupDialog(QWidget* parent = nullptr);
    ~BackupDialog() override;

private:
    void buildUi();
    void applyTheme();

    QWidget* buildSidebar();
    QWidget* buildContent();
    QWidget* buildSourcePage();
    QWidget* buildSnapshotPage();
    QWidget* buildBackupPage();
    QWidget* buildRulesPage();
    QWidget* buildTasksPage();
    QWidget* buildConnectCard();

    void wireApi();

    void refreshSourceTable();
    void refreshSnapshotTable();
    void refreshTaskTable();
    void fillRulesEditor(bool force = false);
    void updateButtons();
    void updateSidebar();
    void updateEstimateRow();
    void switchPage(int index);

    bool currentSource(QString* host, QString* user, QString* path) const;
    bool rulesSource(QString* host, QString* user, QString* path) const;
    void refreshRulesSourceCombo();
    QString currentSnapshotId() const;
    QString currentSnapshotRootId() const;

    void selectRowByPath(const QString& path);
    void setStatusText(const QString& text, bool error = false);
    void beginOp(const QString& text);
    void endOp(const QString& text);
    void openBrowseDialog();
    void openLocalPicker();
    void runEstimate();

    KopiaApi* api = nullptr;

    // ---- 外壳
    QStackedWidget* stack = nullptr;
    QList<QPushButton*> navButtons;
    QLabel* repoStateLabel = nullptr;
    QLabel* repoPathLabel = nullptr;
    QWidget* repoDot = nullptr;
    QPushButton* disconnectBtn = nullptr;

    // ---- 备份源页
    QWidget* connectCard = nullptr;
    QTableWidget* srcTable = nullptr;
    QLabel* srcEmptyHint = nullptr;     // 源列表为空时的引导文字
    QLabel* srcHint = nullptr;          // 底部状态行
    QPushButton* refreshBtn = nullptr;
    QPushButton* addBtn = nullptr;
    QPushButton* snapNowBtn = nullptr;
    QPushButton* checkBtn = nullptr;
    QPushButton* delSrcBtn = nullptr;
    QPushButton* upBtn = nullptr;
    QPushButton* downBtn = nullptr;
    QPushButton* topBtn = nullptr;
    QPushButton* bottomBtn = nullptr;
    QLabel* checkLabel = nullptr;
    QProgressBar* checkBar = nullptr;

    // ---- 快照页
    QLabel* snapTitle = nullptr;
    QTableWidget* snapTable = nullptr;
    QLabel* snapEmptyHint = nullptr;    // 没有快照时的引导文字
    QPushButton* restoreAllBtn = nullptr;
    QPushButton* restorePartBtn = nullptr;
    QPushButton* delSnapBtn = nullptr;
    QLabel* opLabel = nullptr;
    QProgressBar* opBar = nullptr;
    QSpinBox* keepSpin = nullptr;
    QPushButton* saveKeepBtn = nullptr;

    // ---- 规则页
    QComboBox* rulesSourceCombo = nullptr;
    QPlainTextEdit* rulesEdit = nullptr;
    QDoubleSpinBox* maxFileSpin = nullptr;
    QLabel* rulesHint = nullptr;
    QPushButton* saveRulesBtn = nullptr;
    QPushButton* importRulesBtn = nullptr;
    QPushButton* exportRulesBtn = nullptr;
    QPushButton* pickBtn = nullptr;
    QPushButton* estimateBtn = nullptr;
    QLabel* estimateLabel = nullptr;

    // ---- 任务页
    QTableWidget* taskTable = nullptr;
    QPushButton* cancelTaskBtn = nullptr;
    QPushButton* maintBtn = nullptr;
    QTimer* taskTimer = nullptr;

    // ---- 连接
    QLineEdit* repoEdit = nullptr;
    QLineEdit* passEdit = nullptr;

    bool m_updatingTable = false;
    bool m_rulesDirty = false;
    bool m_fillingRulesCombo = false;
    bool m_fillingRules = false;      // 程序在填规则框，别把它当成用户改动
    int m_rulesComboPrev = -1;
    bool m_taskBusy = false;
    QString m_lastRestoreDir;
    QString m_lastShownBackup;
};

// 浏览某条快照里的内容，挑一个文件/文件夹单独恢复
class SnapshotBrowseDialog : public QDialog {
    Q_OBJECT
public:
    SnapshotBrowseDialog(KopiaApi* api, const QString& snapshotId,
                         const QString& rootObj, QWidget* parent = nullptr);
    ~SnapshotBrowseDialog() override;

private:
    void reload();
    void restoreSelected(bool useSelection);
    void updateButtons();

    KopiaApi* api = nullptr;
    QListWidget* list = nullptr;
    QLabel* pathLabel = nullptr;
    QLabel* summaryLabel = nullptr;
    QLabel* opLabel = nullptr;
    QPushButton* upBtn = nullptr;
    QPushButton* enterBtn = nullptr;
    QPushButton* restoreBtn = nullptr;
    QPushButton* restoreHereBtn = nullptr;
    QString m_lastDir;
    bool m_closing = false;
};

#endif // BACKUPDIALOG_H