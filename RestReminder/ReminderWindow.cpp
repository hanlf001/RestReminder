#include "ReminderWindow.h"
#include "UiKit.h"

#define NOMINMAX
#include <windows.h>

#include <QLabel>
#include <QVBoxLayout>
#include <QApplication>
#include <QGuiApplication>
#include <QScreen>
#include <QCursor>
#include <QPixmap>
#include <QImageReader>
#include <QDir>
#include <QFileInfoList>
#include <QRandomGenerator>
#include <QTimer>
#include <QSettings>
#include <QImage>
#include <QKeySequence>
#include <algorithm>
#include "HotkeyUtil.h"

namespace {
const UINT HOTKEY_ID = 0x5245;    // 全屏提醒强制退出热键 id
}
// 构造函数：初始化提醒窗口
/**
 * @param parent 父窗口，用于确定在窗口层级结构中的位置
 */
ReminderWindow::ReminderWindow(QWidget* parent)
    : QWidget(parent) {
    // 设置窗口为无边框并始终保持在最顶层，以确保提醒信息可见
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    // 设置窗口背景为半透明，以适应提醒窗口的视觉效果
    setAttribute(Qt::WA_TranslucentBackground);
    // 设置窗口大小为桌面大小，使提醒窗口能覆盖整个屏幕
    // 盖在鼠标所在的那块屏上（多屏时不再固定只认主屏），先挪过去 showFullScreen 才会认这块屏
    QScreen* targetScreen = QGuiApplication::screenAt(QCursor::pos());
    if (!targetScreen)
        targetScreen = QGuiApplication::primaryScreen();
    const QRect screenGeo = targetScreen ? targetScreen->geometry() : QRect(0, 0, 1280, 800);
    move(screenGeo.topLeft());
    setFixedSize(screenGeo.size());
    setAttribute(Qt::WA_DeleteOnClose); // auto-delete on close to avoid leaks

    // 设置用户界面组件，初始化界面
    setupUI();
    // 连接信号和槽，以便响应用户操作
    connectSignals();
}

// 设置提醒窗口的用户界面
void ReminderWindow::setupUI() {
    // 设置背景
    setupBackground();
    // 设置覆盖层
    setupOverlay();
    // 将覆盖层居中
    centerOverlay();
}

QString ReminderWindow::getRandomBackgroundImagePath() const
{
    // 目录优先级：设置里指定的目录 → 程序目录下的 backgroundImg → 内置图
    QStringList candidateDirs;

    QSettings settings(AppSettings::org(), AppSettings::app());
    const QString configured = QDir::fromNativeSeparators(
        settings.value(QStringLiteral("restImageDir")).toString().trimmed());
    if (!configured.isEmpty())
        candidateDirs << configured;

    candidateDirs << QCoreApplication::applicationDirPath() + QStringLiteral("/backgroundImg");

    // 设置支持的图片格式过滤器
    QStringList filters;
    filters << "*.png" << "*.jpg" << "*.jpeg" << "*.bmp" << "*.gif";

    for (const QString& bgDir : candidateDirs) {
        QDir dir(bgDir);
        if (!dir.exists())
            continue;

        // 只保留文件头能读出格式的图片（损坏的跳过），再随机挑一张。
        // 以前是每张图都完整解码一遍，图多、图大时每次弹提醒都要等一会儿
        QFileInfoList fileList = dir.entryInfoList(filters, QDir::Files);
        QStringList loadable;
        for (const QFileInfo& fi : fileList) {
            QImageReader reader(fi.absoluteFilePath());
            if (reader.canRead()) {
                loadable.append(fi.absoluteFilePath());
            }
        }

        if (!loadable.isEmpty()) {
            // 随机顺序：洗牌后取第一个能通过的，等价于在可用图片里均匀随机
            for (int i = loadable.size() - 1; i > 0; --i) {
                const int j = QRandomGenerator::global()->bounded(i + 1);
                if (i != j)
                    std::swap(loadable[i], loadable[j]);
            }
            for (const QString& path : loadable) {
                QPixmap probe(path);   // 真正再确认一次能解码（个别文件头正常、内容损坏）
                if (!probe.isNull())
                    return path;
            }
        }
    }

    // 没配置、目录不存在或里面没有可用图片，返回空字符串由调用方回退到内置图
    return QString();
}

/**
 * 设置提醒窗口的背景图片。
 * 
 * 此函数通过创建一个QLabel对象并设置其属性来实现背景的显示。
 * 它使用资源文件中的图片作为背景，并确保图片根据窗口大小进行平滑缩放。
 */
void ReminderWindow::setupBackground() {
    // 创建一个QLabel对象用于显示背景图片
    background = new QLabel(this);
    // 尝试获取随机背景图片路径；没有就回退到内置图
    QString bgPath = getRandomBackgroundImagePath();
    if (bgPath.isEmpty())
        bgPath = QStringLiteral(":/RestReminder/Resources/bjt.jpg");
    // 按实际显示像素来缩放（系统缩放 150% 时是窗口的 1.5 倍），铺满全屏才不糊
    const qreal dpr = devicePixelRatioF();
    QPixmap bg = QPixmap(bgPath).scaled(size() * dpr, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    bg.setDevicePixelRatio(dpr);
    background->setPixmap(bg);
    
    // 设置QLabel的内容缩放属性，以确保图片可以自适应窗口大小
    background->setScaledContents(true);
    
    // 固定QLabel的大小以匹配窗口大小
    background->setFixedSize(size());

    // compute average brightness of the background image so text color can adapt
    QImage bgImage = background->pixmap()->toImage().convertToFormat(QImage::Format_RGB32);
    qint64 sum = 0;
    int count = 0;
    for (int y = 0; y < bgImage.height(); y += 24) {
        for (int x = 0; x < bgImage.width(); x += 24) {
            sum += qGray(bgImage.pixel(x, y));
            ++count;
        }
    }
    avgBrightness = (count > 0) ? static_cast<int>(sum / count) : 128;
}

// 设置提醒窗口的遮罩层
void ReminderWindow::setupOverlay() {
    // 创建遮罩层 widget
    overlay = new QWidget(this);
    // 设置遮罩层的固定大小
    overlay->setFixedSize(500, 300);
    // 设置遮罩层的样式表：背景透明
    overlay->setStyleSheet(R"(
        background-color: rgba(0, 0, 0, 0);
        border-radius: 20px;
    )");

    // 创建提示标签（文案按实际设置动态生成）
    QSettings tipSettings(AppSettings::org(), AppSettings::app());
    const int workMinutes = tipSettings.value("interval", 60).toInt();
    const int restMinutes = tipSettings.value("restMinutes", 5).toInt();
    tip = new QLabel(QString::fromUtf8("\xE6\x82\xA8\xE5\xB7\xB2\xE8\xBF\x9E\xE7\xBB\xAD\xE5\xB7\xA5\xE4\xBD\x9C%1\xE5\x88\x86\xE9\x92\x9F\xEF\xBC\x8C\xE8\xAF\xB7\xE4\xBC\x91\xE6\x81\xAF%2\xE5\x88\x86\xE9\x92\x9F\xEF\xBC\x81")
                     .arg(workMinutes).arg(restMinutes), overlay);
    // 设置提示标签的样式表：文字颜色根据背景亮度自动适配
    const QString tipColor = (avgBrightness < 128) ? QStringLiteral("#FFFFFF") : QStringLiteral("#333333");
    tip->setStyleSheet(QString("color: %1; font-size: 22px; font-weight: bold;").arg(tipColor));
    // 设置提示标签的文字对齐方式为居中
    tip->setAlignment(Qt::AlignCenter);

    // 创建垂直布局管理器
    QVBoxLayout* overlayLayout = new QVBoxLayout(overlay);
    // 设置布局管理器的内容边距
    overlayLayout->setContentsMargins(30, 40, 30, 30);
    // 设置布局管理器的元素间距
    overlayLayout->setSpacing(30);
    // 将提示标签添加到布局中
    overlayLayout->addWidget(tip);

    // rest countdown label (color adapts to background brightness)
    countdownLabel = new QLabel(overlay);
    const QString countColor = (avgBrightness < 128) ? QStringLiteral("#FF6B6B") : QStringLiteral("#D32F2F");
    countdownLabel->setStyleSheet(QString("color: %1; font-size: 28px; font-weight: bold;").arg(countColor));
    countdownLabel->setAlignment(Qt::AlignCenter);
    overlayLayout->addWidget(countdownLabel);
}

/**
 * 将提醒窗口居中显示在屏幕上。
 * 
 * 该函数通过创建一个垂直布局管理器来实现窗口的居中显示。首先，创建一个QVBoxLayout对象，
 * 并设置其内容边距为0，以确保布局管理器不会在窗口边缘添加任何额外的空间。然后，通过
 * 添加伸缩因子和设置窗口部件的对齐方式，将overlay窗口部件居中显示在布局管理器中。
 * 最后，将创建的布局管理器设置为当前窗口的布局。
 */
void ReminderWindow::centerOverlay() {
    // 创建一个垂直布局管理器，用于管理窗口部件的布局
    QVBoxLayout* mainLayout = new QVBoxLayout(this);
    
    // 设置布局管理器的内容边距为0，以确保布局管理器不会在窗口边缘添加任何额外的空间
    mainLayout->setContentsMargins(0, 0, 0, 0);
    
    // 在布局管理器中添加一个伸缩因子，用于将窗口部件居中显示
    mainLayout->addStretch();
    
    // 将overlay窗口部件添加到布局管理器中，并设置其对齐方式为水平居中
    mainLayout->addWidget(overlay, 0, Qt::AlignHCenter);
    
    // 在布局管理器中再次添加一个伸缩因子，用于将窗口部件居中显示
    mainLayout->addStretch();
    
    // 将创建的布局管理器设置为当前窗口的布局
    setLayout(mainLayout);
}

void ReminderWindow::connectSignals() {

    startCountdown();
    registerHotKey();
}


// ================= new features =================
// 1) 5-minute rest countdown, auto-exit when time is up
// 2) keep window on top so clicking other apps does not dismiss it
// 3) force-quit hotkey: configurable in settings, default Ctrl+Alt+Shift+Del

void ReminderWindow::startCountdown()
{
    QSettings countdownSettings(AppSettings::org(), AppSettings::app());
    int restMinutes = countdownSettings.value("restMinutes", 5).toInt();
    if (restMinutes < 1) restMinutes = 1;
    if (restMinutes > 60) restMinutes = 60;
    remainingSeconds = restMinutes * 60;
    const int mm = remainingSeconds / 60;
    const int ss = remainingSeconds % 60;
    countdownLabel->setText(QString::fromUtf8("\xE5\x89\xA9\xE4\xBD\x99\xE6\x97\xB6\xE9\x97\xB4 %1:%2")
                            .arg(mm, 2, 10, QLatin1Char(48))
                            .arg(ss, 2, 10, QLatin1Char(48)));

    countdownTimer = new QTimer(this);
    connect(countdownTimer, &QTimer::timeout, this, &ReminderWindow::updateCountdown);
    countdownTimer->start(1000);
}

void ReminderWindow::updateCountdown()
{
    --remainingSeconds;
    if (remainingSeconds <= 0) {
        countdownTimer->stop();
        close(); // auto exit when the countdown ends
        return;
    }
    const int mm = remainingSeconds / 60;
    const int ss = remainingSeconds % 60;
    countdownLabel->setText(QString::fromUtf8("\xE5\x89\xA9\xE4\xBD\x99\xE6\x97\xB6\xE9\x97\xB4 %1:%2")
                            .arg(mm, 2, 10, QLatin1Char(48))
                            .arg(ss, 2, 10, QLatin1Char(48)));

    // 窗口本身已是置顶（WindowStaysOnTopHint），这里只在被别的置顶窗口压下去时抬一下；
    // 不再每秒 activateWindow()，否则用户休息时想切到别的程序会被一秒一次拽回来
    if (!isActiveWindow())
        raise();
}

void ReminderWindow::registerHotKey()
{
    HWND hwnd = reinterpret_cast<HWND>(winId());

    // 快捷键可配置：设置里改，未设置或无效时用默认 Ctrl+Alt+Shift+Del
    QSettings settings(AppSettings::org(), AppSettings::app());
    const QString configured = settings.value(QStringLiteral("reminderExitHotkey"),
                                              HotkeyUtil::defaultText()).toString();

    UINT mods = 0;
    UINT vk = 0;
    if (!HotkeyUtil::parse(configured, &mods, &vk)) {
        mods = MOD_CONTROL | MOD_ALT | MOD_SHIFT;
        vk = VK_DELETE;
    }

    hotKeyRegistered = (RegisterHotKey(hwnd, HOTKEY_ID, mods, vk) != 0);

    // 用户设置的组合可能被其他程序占用：退回默认组合，保证总能强制退出
    if (!hotKeyRegistered && !(mods == (MOD_CONTROL | MOD_ALT | MOD_SHIFT) && vk == VK_DELETE)) {
        hotKeyRegistered = (RegisterHotKey(hwnd, HOTKEY_ID,
                                           MOD_CONTROL | MOD_ALT | MOD_SHIFT,
                                           VK_DELETE) != 0);
    }
}

bool ReminderWindow::nativeEvent(const QByteArray& eventType, void* message, long* result)
{
    MSG* msg = static_cast<MSG*>(message);
    if (msg->message == WM_HOTKEY && msg->wParam == HOTKEY_ID) {
        close(); // force quit the reminder via Ctrl+Alt+Shift+Del
        return true;
    }
    return QWidget::nativeEvent(eventType, message, result);
}



void ReminderWindow::closeEvent(QCloseEvent* event)
{
    emit restFinished();
    QWidget::closeEvent(event);
}

ReminderWindow::~ReminderWindow()
{
    if (hotKeyRegistered) {
        UnregisterHotKey(reinterpret_cast<HWND>(winId()), HOTKEY_ID);
    }
}
