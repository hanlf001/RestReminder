#ifndef REMOTEPOWERDIALOG_H
#define REMOTEPOWERDIALOG_H

#include <QDialog>
#include <QHash>
#include <QVector>

#include "RemoteComputers.h"
#include "RemotePower.h"

class WakeOnLan;
class RemotePower;
class QListWidget;
class QLineEdit;
class QSpinBox;
class QCheckBox;
class QTextEdit;
class QPushButton;
class QLabel;
class QTimer;

/**
 * 远程开关机窗口：左边管理可控电脑，右边对选中的电脑做网络唤醒 / 状态检测 /
 * 关机 / 重启 / 取消关机，底部是运行日志。和密码库、备份窗口同一套浅色卡片版式。
 */
class RemotePowerDialog : public QDialog {
    Q_OBJECT
public:
    explicit RemotePowerDialog(QWidget* parent = nullptr);
    ~RemotePowerDialog() override;

protected:
    void done(int r) override;
    void closeEvent(QCloseEvent* e) override;
    void showEvent(QShowEvent* e) override;
    void hideEvent(QHideEvent* e) override;

private slots:
    void onPing();
    void onPingFinished(bool online, int latencyMs);
    void onPowerOn();
    void onShutdown();
    void onReboot();
    void onAbort();
    void onAdd();
    void onEdit();
    void onDelete();
    void onSelectionChanged();
    void onClearLog();

private:
    void buildUi();
    void loadComputers();
    bool saveComputers();
    void refreshList(int selectRow = -1);
    void refreshSelectionStyle();
    void updateRowStatus();
    void applyCurrentToForm();
    QWidget* makeComputerCard(const RemoteComputerInfo& c, bool selected);
    void log(const QString& text);
    // 后台线程里建立会话并执行关机 / 重启 / 取消（SSH 连接、RPC 登录都可能阻塞数秒，不能卡界面）
    void startRemoteAction(RemotePower::Action action, int delaySec, bool force);
    void finishRemoteAction(const RemoteComputerInfo& c, RemotePower::Action action,
                            bool connected, bool ok, const QString& err, int delaySec);

    int currentIndex() const;
    const RemoteComputerInfo* currentComputer() const;

    struct HostStatus {
        bool known = false;
        bool online = false;
        int latency = -1;
    };

    WakeOnLan* wol_ = nullptr;
    RemotePower* power_ = nullptr;
    QTimer* statusTimer_ = nullptr;
    QString pingHost_;                  // 正在 ping 的 IP，用于忽略切换电脑后的过期结果
    bool actionBusy_ = false;           // 正在后台执行关机 / 重启 / 取消，期间按钮置灰防重复点
    QHash<QString, HostStatus> status_;  // 每台电脑最近一次检测结果（按 IP 记）

    QVector<RemoteComputerInfo> computers_;

    QListWidget* list_ = nullptr;
    QLabel* countLabel_ = nullptr;
    QLabel* emptyTip_ = nullptr;
    QPushButton* addBtn_ = nullptr;
    QPushButton* editBtn_ = nullptr;
    QPushButton* delBtn_ = nullptr;

    QWidget* detailCard_ = nullptr;
    QLabel* statusPill_ = nullptr;
    QLabel* statusSub_ = nullptr;
    QLineEdit* nameValue_ = nullptr;
    QLineEdit* hostValue_ = nullptr;
    QLineEdit* macValue_ = nullptr;
    QLineEdit* channelValue_ = nullptr;
    QLineEdit* userValue_ = nullptr;
    QLineEdit* pwdValue_ = nullptr;
    QLabel* pwdLabel_ = nullptr;

    QSpinBox* delaySpin_ = nullptr;
    QCheckBox* forceCheck_ = nullptr;
    QPushButton* btnOn_ = nullptr;
    QPushButton* btnPing_ = nullptr;
    QPushButton* btnShutdown_ = nullptr;
    QPushButton* btnReboot_ = nullptr;
    QPushButton* btnAbort_ = nullptr;

    QTextEdit* logView_ = nullptr;
};

#endif // REMOTEPOWERDIALOG_H
