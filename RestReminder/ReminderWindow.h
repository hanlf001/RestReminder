#ifndef REMINDERWINDOW_H
#define REMINDERWINDOW_H

#include <QWidget>

class QLabel;
class QVBoxLayout;
class QTimer;

class ReminderWindow : public QWidget {
    Q_OBJECT

public:
    explicit ReminderWindow(QWidget* parent = nullptr);
    ~ReminderWindow();

protected:
    bool nativeEvent(const QByteArray& eventType, void* message, long* result) override;
    void closeEvent(QCloseEvent* event) override;

signals:
    void restFinished();

private:
    void setupUI();
    void setupBackground();
    void setupOverlay();
    void centerOverlay();
    void connectSignals();
    void startCountdown();
    void updateCountdown();
    void registerHotKey();

private:
    QLabel* background = nullptr;
    QWidget* overlay = nullptr;
    QLabel* tip = nullptr;
    QLabel* countdownLabel = nullptr;
    QTimer* countdownTimer = nullptr;
    int remainingSeconds = 0;
    bool hotKeyRegistered = false;
    int avgBrightness = 128;

private:
    QString getRandomBackgroundImagePath() const;
};

#endif // REMINDERWINDOW_H
