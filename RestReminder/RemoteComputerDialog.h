#ifndef REMOTECOMPUTERDIALOG_H
#define REMOTECOMPUTERDIALOG_H

#include <QDialog>
#include <QVector>

#include "RemoteComputers.h"

class QLineEdit;
class QSpinBox;
class QComboBox;
class QPushButton;
class QLabel;
class QGridLayout;

/** 添加 / 修改可控电脑的对话框 */
class RemoteComputerDialog : public QDialog {
    Q_OBJECT
public:
    /**
     * @param existing 当前已有的电脑列表，用于检查名称 / IP 重复
     * @param editIndex 修改哪一台（-1 表示新增）
     */
    explicit RemoteComputerDialog(const QVector<RemoteComputerInfo>& existing,
                                  int editIndex = -1, QWidget* parent = nullptr);

    RemoteComputerInfo result() const;

protected:
    // 关闭 / 确定时记住窗口大小，下次打开时恢复
    void done(int r) override;

private slots:
    void onChannelChanged();
    void onBrowseKey();
    void onVerifyMac();
    void onAccept();

private:
    QVector<RemoteComputerInfo> existing_;
    int editIndex_;

    QGridLayout* form_ = nullptr;
    QLineEdit* nameEdit_ = nullptr;
    QLineEdit* hostEdit_ = nullptr;
    QLineEdit* macEdit_ = nullptr;
    QSpinBox* wolPortSpin_ = nullptr;
    QComboBox* channelCombo_ = nullptr;
    QLineEdit* userEdit_ = nullptr;
    QLineEdit* pwdEdit_ = nullptr;
    QPushButton* showPwdBtn_ = nullptr;
    QSpinBox* sshPortSpin_ = nullptr;
    QLineEdit* keyEdit_ = nullptr;
    QPushButton* browseBtn_ = nullptr;
    QLabel* pwdLabel_ = nullptr;
    QLabel* sshLabel_ = nullptr;
    QLabel* hintLabel_ = nullptr;

    bool passwordVisible_ = false;
};

#endif // REMOTECOMPUTERDIALOG_H
