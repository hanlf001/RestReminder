#include "UiKit.h"

#include <QApplication>
#include <QAbstractNativeEventFilter>
#include <QDateTime>
#include <QDialog>
#include <QEvent>
#include <QGuiApplication>
#include <QHash>
#include <QHBoxLayout>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QStyle>
#include <QTimer>
#include <QTranslator>
#include <QFrame>
#include <QPainter>
#include <QVBoxLayout>

#include <windows.h>

// ---------------------------------------------------------------- 浅色主题
// 尺寸/颜色对齐 Kopia/qml-ui：13px 正文、11–12px 辅助、20px 页标题、
// 按钮 34px（小 30 / 28 / 26 / 22）、输入框 36px、卡片圆角 12 描边 #e4eaf3
QString Ui::lightQss() {
    return QStringLiteral(R"QSS(
QDialog { background:#ffffff; }
QWidget#content { background:#f4f6fa; }
QWidget#overlay { background:transparent; }
QScrollArea { background:transparent; border:none; }
QScrollArea > QWidget > QWidget { background:transparent; }

QLabel { color:#1c2430; font-family:"Microsoft YaHei"; font-size:13px; }
QLabel#pageTitle { font-size:20px; font-weight:bold; color:#1c2430; }
QLabel#pageSub { font-size:12px; color:#8494a8; }
QLabel#cardTitle { font-size:13px; font-weight:bold; color:#1c2430; }
QLabel#cardSub { font-size:11px; color:#8494a8; }
QLabel#formLabel { font-size:12px; color:#41506a; }
QLabel#hint { font-size:11px; color:#8494a8; }
QLabel#dim { font-size:11px; color:#a8b4c4; }
QLabel#bodyText, QLabel#tipText { font-size:12px; color:#41506a; }
QLabel#introText { font-size:12px; color:#6b7a8d; }
QLabel#mono { font-family:Consolas; font-size:12px; color:#41506a; }
QLabel#accentText { font-size:13px; font-weight:bold; color:#2b6ef2; }
QLabel#errorText { font-size:12px; color:#c94a37; }
QLabel#dialogTitle { font-size:16px; font-weight:bold; color:#1c2430; }
QLabel#pill { border-radius:11px; padding:2px 9px; font-size:11px; font-weight:bold; }
QLabel#pill[tone="gray"]  { background:#f0f3f7; color:#6b7a8d; }
QLabel#pill[tone="green"] { background:#e7f8f1; color:#0e9c6e; }
QLabel#pill[tone="blue"]  { background:#eaf1fe; color:#2b6ef2; }
QLabel#pill[tone="red"]   { background:#fdecea; color:#c94a37; }
QLabel#pill[tone="amber"] { background:#fdf3e3; color:#b8781c; }

QFrame#side { background:#101a2b; border:none; }
QLabel#sideTitle { color:#ffffff; font-size:15px; font-weight:bold; }
QLabel#sideSub { color:#66799a; font-size:11px; }
QLabel#sideVer { color:#3f4f68; font-size:10px; }
QFrame#card { background:#ffffff; border:1px solid #e4eaf3; border-radius:12px; }
QFrame#tipBox { background:#f4f9ff; border:1px solid #dbe9fd; border-radius:10px; }
QFrame#listBox { background:#fafbfd; border:1px solid #eef2f8; border-radius:9px; }
QFrame#softRow { background:#f7f9fc; border:1px solid #e6ecf6; border-radius:9px; }
QFrame#sep { background:#eef2f8; border:none; }
QFrame#vsep { background:#eef2f8; border:none; }

QPushButton { background:#ffffff; border:1px solid #dbe3ee; border-radius:7px;
              padding:0 15px; min-height:32px; color:#2b3a4d;
              font-family:"Microsoft YaHei"; font-size:13px; }
QPushButton:hover { background:#f2f6fd; }
QPushButton:pressed { background:#e8f0fd; }
QPushButton:disabled { background:#eef1f6; color:#a4b0c0; border-color:#e9edf3; }
QPushButton[size="sm"] { padding:0 12px; min-height:28px; }
QPushButton[size="xs"] { padding:0 10px; min-height:26px; }
QPushButton[size="tiny"] { padding:0 10px; min-height:24px; font-size:12px; }
QPushButton[size="xxs"] { padding:0 8px; min-height:20px; font-size:11px; }
QPushButton[iconOnly="true"] { padding:0; }
QPushButton[variant="primary"] { background:#2b6ef2; border-color:#2b6ef2; color:#ffffff; }
QPushButton[variant="primary"]:hover { background:#1f5fdb; border-color:#1f5fdb; }
QPushButton[variant="primary"]:pressed { background:#1a55c8; border-color:#1a55c8; }
QPushButton[variant="primary"]:disabled { background:#c4d6f8; border-color:#c4d6f8; color:#ffffff; }
QPushButton[variant="danger"] { color:#d24b47; border-color:#f0c9c7; }
QPushButton[variant="danger"]:hover { background:#fdf0f0; }
QPushButton[variant="danger"]:disabled { color:#cdb8b6; border-color:#f2e7e6; background:#fbf9f9; }
QPushButton[variant="dangerFill"] { background:#d24b47; border-color:#d24b47; color:#ffffff; }
QPushButton[variant="dangerFill"]:hover { background:#c33c38; border-color:#c33c38; }
QPushButton[variant="dangerFill"]:pressed { background:#ad3226; border-color:#ad3226; }
QPushButton[variant="dangerFill"]:disabled { background:#e6b7b4; border-color:#e6b7b4; color:#ffffff; }
QPushButton[variant="ghost"] { background:transparent; color:#2b3a4d; }
QPushButton[variant="ghost"]:hover { background:#eef3fd; }
QPushButton[variant="ghost"]:disabled { background:transparent; color:#a4b0c0; border-color:#e9edf3; }
QPushButton#nav { background:transparent; border:none; border-radius:8px; text-align:left;
                  padding-left:20px; min-height:0; color:#9fb0c8; font-size:13px; }
QPushButton#nav:hover { background:#16233a; }
QPushButton#nav:checked { background:#1b2b45; color:#ffffff; font-weight:bold; }
QPushButton#nav:disabled { background:transparent; color:#3f4f68; }

QLineEdit, QPlainTextEdit, QSpinBox, QDoubleSpinBox {
    background:#ffffff; border:1px solid #dbe3ee; border-radius:7px;
    min-height:34px; padding:0 12px; color:#1c2430;
    font-family:"Microsoft YaHei"; font-size:13px;
    selection-background-color:#cfe0fd; selection-color:#1c2430; }
QTextEdit {
    background:#ffffff; border:1px solid #dbe3ee; border-radius:7px;
    padding:8px 12px; color:#1c2430;
    font-family:"Microsoft YaHei"; font-size:13px;
    selection-background-color:#cfe0fd; selection-color:#1c2430; }
QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus,
QSpinBox:focus, QDoubleSpinBox:focus { border-color:#2b6ef2; }
QLineEdit:disabled, QPlainTextEdit:disabled, QTextEdit:disabled,
QSpinBox:disabled, QDoubleSpinBox:disabled { background:#eef1f6; color:#a4b0c0; }
QLineEdit:read-only { background:#f7f9fc; color:#41506a; }
QSpinBox { padding-right:32px; }
QSpinBox::up-button { subcontrol-origin:border; subcontrol-position:top right;
                      width:26px; border-left:1px solid #dbe3ee; border-top-right-radius:6px; background:transparent; }
QSpinBox::down-button { subcontrol-origin:border; subcontrol-position:bottom right;
                        width:26px; border-left:1px solid #dbe3ee; border-bottom-right-radius:6px; background:transparent; }
QSpinBox::up-button:hover, QSpinBox::down-button:hover { background:#f2f6fd; }
QSpinBox::up-button:pressed, QSpinBox::down-button:pressed { background:#e8f0fd; }
QSpinBox::up-button:disabled, QSpinBox::down-button:disabled { border-left-color:#e9edf3; background:transparent; }
QSpinBox::up-arrow { image:url(:/RestReminder/Resources/arrow-up.png); width:12px; height:12px; }
QSpinBox::down-arrow { image:url(:/RestReminder/Resources/arrow-down.png); width:12px; height:12px; }
QComboBox { background:#ffffff; border:1px solid #dbe3ee; border-radius:7px;
            min-height:34px; padding:0 10px; color:#1c2430;
            font-family:"Microsoft YaHei"; font-size:13px; }
QComboBox:hover { border-color:#c3d2e8; }
QComboBox:focus { border-color:#2b6ef2; }
QComboBox:disabled { background:#eef1f6; color:#a4b0c0; }
QComboBox::drop-down { border:none; width:30px; }
QComboBox::down-arrow { image:url(:/RestReminder/Resources/arrow-down.png); width:12px; height:12px; }
QComboBox QAbstractItemView { background:#ffffff; border:1px solid #e4eaf3;
                              selection-background-color:#eef4ff; selection-color:#1c2430;
                              outline:none; padding:4px; font-family:"Microsoft YaHei"; font-size:13px; }
QKeySequenceEdit { background:transparent; }

QCheckBox { spacing:8px; color:#2b3a4d; font-family:"Microsoft YaHei"; font-size:13px; }
QCheckBox::indicator { width:18px; height:18px; border:1px solid #c9d4e3; border-radius:4px; background:#ffffff; }
QCheckBox::indicator:hover { border-color:#2b6ef2; }
QCheckBox::indicator:disabled { background:#eef1f6; border-color:#e3e8ef; }
QCheckBox::indicator:checked { border:none; image:url(:/RestReminder/Resources/check.png); }

QSlider::groove:horizontal { height:6px; background:#e4eaf3; border-radius:3px; }
QSlider::sub-page:horizontal { background:#2b6ef2; border-radius:3px; }
QSlider::add-page:horizontal { background:transparent; }
QSlider::handle:horizontal { width:16px; height:16px; margin:-5px 0; border-radius:8px;
                             background:#ffffff; border:2px solid #2b6ef2; }
QSlider::handle:horizontal:hover { background:#eaf1fe; }
QSlider::handle:horizontal:disabled { background:#eef1f6; border-color:#c9d4e3; }

QListWidget { background:transparent; border:none; outline:none;
              font-family:"Microsoft YaHei"; font-size:13px;
              selection-background-color:transparent; selection-color:#1c2430; }
QListWidget::item { padding:0; border-bottom:none; margin:0; }
QListWidget::item:selected { background:transparent; }
QListWidget::item:hover { background:transparent; }
QTableView { background:transparent; border:none; gridline-color:transparent; outline:none;
             selection-background-color:#eaf1fe; selection-color:#1c2430;
             alternate-background-color:#fafbfd;
             font-family:"Microsoft YaHei"; font-size:13px; color:#1c2430; }
QTableView::item { padding:7px 10px; border:none; }
QTableView::item:hover { background:#f6f9fe; }
QTableView::item:selected { background:#eaf1fe; color:#1c2430; }
QHeaderView { background:transparent; border:none; }
QHeaderView::section { background:transparent; color:#6b7a8d; font-family:"Microsoft YaHei";
                       font-size:11px; font-weight:bold; padding:8px 10px;
                       border:none; border-bottom:1px solid #eef2f8; }
QTableCornerButton::section { background:transparent; border:none; }

QProgressBar { background:#eef2f8; border:none; border-radius:2px; color:#2b3a4d; }
QProgressBar::chunk { background:#2b6ef2; border-radius:2px; }

QScrollBar:vertical { background:transparent; width:8px; margin:0; }
QScrollBar::handle:vertical { background:#cfd8e6; border-radius:4px; min-height:26px; }
QScrollBar::handle:vertical:hover { background:#b3c0d4; }
QScrollBar:horizontal { background:transparent; height:8px; margin:0; }
QScrollBar::handle:horizontal { background:#cfd8e6; border-radius:4px; min-width:26px; }
QScrollBar::handle:horizontal:hover { background:#b3c0d4; }
QScrollBar::add-line, QScrollBar::sub-line { height:0; width:0; }
QScrollBar::add-page, QScrollBar::sub-page { background:transparent; }

QMenu { background:#ffffff; border:1px solid #e4eaf3; padding:6px; }
QMenu::item { padding:6px 20px; color:#1c2430; font-family:"Microsoft YaHei"; font-size:13px; }
QMenu::item:selected { background:#eef4ff; }
QMenu::item:disabled { color:#a4b0c0; }
QMenu::separator { height:1px; background:#eef2f8; margin:5px 8px; }
QToolTip { background:#1b2b45; color:#ffffff; border:none; padding:4px 8px; font-size:12px; }
)QSS");
}

// ---------------------------------------------------------------- 深色主题
// 两个播放器共用：藏青底（与浅色窗口的侧栏同族）+ 同一个蓝
QString Ui::darkQss() {
    return QStringLiteral(R"QSS(
QDialog, QMessageBox, QInputDialog, QProgressDialog { background:#16233a; color:#e6e9f0; }
QLabel { color:#e6e9f0; font-family:"Microsoft YaHei"; font-size:13px; }
QLabel#dialogTitle { font-size:16px; font-weight:bold; color:#ffffff; }

QPushButton { background:#243553; border:1px solid #2f4468; border-radius:8px;
              padding:5px 14px; min-height:20px; color:#dbe4f0;
              font-family:"Microsoft YaHei"; font-size:13px; }
QPushButton:hover { background:#2d4266; border-color:#3d5a8f; color:#ffffff; }
QPushButton:pressed { background:#1b2b45; }
QPushButton:checked { background:#2b6ef2; border-color:#2b6ef2; color:#ffffff; }
QPushButton:checked:hover { background:#1f5fdb; border-color:#1f5fdb; }
QPushButton:disabled { background:#1b2b45; border-color:#243553; color:#66799a; }
QPushButton[iconOnly="true"] { padding:0; }

QLineEdit, QPlainTextEdit, QTextEdit, QSpinBox, QDoubleSpinBox, QComboBox {
    background:#101a2b; border:1px solid #2f4468; border-radius:8px;
    min-height:34px; padding:0 12px; color:#e6e9f0;
    font-family:"Microsoft YaHei"; font-size:13px;
    selection-background-color:#2b6ef2; selection-color:#ffffff; }
QPlainTextEdit, QTextEdit { padding:8px 12px; }
QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus,
QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus { border-color:#2b6ef2; }
QLineEdit:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled, QComboBox:disabled {
    background:#1b2b45; color:#66799a; }
QLineEdit:read-only { background:#1b2b45; color:#9fb0c8; }
QSpinBox { padding-right:32px; }
QSpinBox::up-button { subcontrol-origin:border; subcontrol-position:top right;
                      width:26px; border-left:1px solid #2f4468; border-top-right-radius:7px; background:transparent; }
QSpinBox::down-button { subcontrol-origin:border; subcontrol-position:bottom right;
                        width:26px; border-left:1px solid #2f4468; border-bottom-right-radius:7px; background:transparent; }
QSpinBox::up-button:hover, QSpinBox::down-button:hover { background:#243553; }
QSpinBox::up-arrow { image:url(:/RestReminder/Resources/arrow-up-dark.png); width:12px; height:12px; }
QSpinBox::down-arrow { image:url(:/RestReminder/Resources/arrow-down-dark.png); width:12px; height:12px; }
QComboBox::drop-down { border:none; width:30px; }
QComboBox::down-arrow { image:url(:/RestReminder/Resources/arrow-down-dark.png); width:12px; height:12px; }
QComboBox QAbstractItemView { background:#16233a; border:1px solid #2f4468;
                              selection-background-color:#2b6ef2; selection-color:#ffffff;
                              outline:none; padding:4px; font-family:"Microsoft YaHei"; font-size:13px; }
QKeySequenceEdit { background:transparent; }

QCheckBox { spacing:8px; color:#dbe4f0; font-family:"Microsoft YaHei"; font-size:13px; }
QCheckBox::indicator { width:18px; height:18px; border:1px solid #3d5a8f; border-radius:4px; background:#101a2b; }
QCheckBox::indicator:hover { border-color:#2b6ef2; }
QCheckBox::indicator:checked { border:none; image:url(:/RestReminder/Resources/check.png); }
QCheckBox::indicator:disabled { background:#1b2b45; border-color:#243553; }

QFrame#vsep { background:#2f4468; border:none; }

QSlider::groove:horizontal { height:6px; background:#243553; border-radius:3px; }
QSlider::sub-page:horizontal { background:#2b6ef2; border-radius:3px; }
QSlider::add-page:horizontal { background:transparent; }
QSlider::handle:horizontal { width:14px; height:14px; margin:-4px 0; border-radius:7px;
                             background:#ffffff; border:2px solid #2b6ef2; }
QSlider::handle:horizontal:hover { background:#eaf1fe; border-color:#4d8bff; }
QSlider::handle:horizontal:disabled { background:#243553; border-color:#3d5a8f; }

QListWidget { background:#101a2b; border:1px solid #243553; border-radius:8px;
              color:#dbe4f0; outline:none; padding:4px;
              font-family:"Microsoft YaHei"; font-size:13px;
              selection-background-color:#2b6ef2; selection-color:#ffffff; }
QListWidget::item { border-radius:6px; padding:5px 8px; margin:1px 2px; }
QListWidget::item:hover { background:#1b2b45; color:#ffffff; }
QListWidget::item:selected { background:#2b6ef2; color:#ffffff; }

QProgressBar { background:#243553; border:none; border-radius:3px; color:#dbe4f0; }
QProgressBar::chunk { background:#2b6ef2; border-radius:3px; }

QScrollBar:vertical { background:transparent; width:8px; margin:2px; }
QScrollBar::handle:vertical { background:#3d5a8f; border-radius:4px; min-height:24px; }
QScrollBar::handle:vertical:hover { background:#5b7fb8; }
QScrollBar:horizontal { background:transparent; height:8px; margin:2px; }
QScrollBar::handle:horizontal { background:#3d5a8f; border-radius:4px; min-width:24px; }
QScrollBar::handle:horizontal:hover { background:#5b7fb8; }
QScrollBar::add-line, QScrollBar::sub-line { height:0; width:0; }
QScrollBar::add-page, QScrollBar::sub-page { background:transparent; }

QMenu { background:#16233a; color:#dbe4f0; border:1px solid #2f4468; border-radius:8px; padding:4px; }
QMenu::item { padding:6px 18px; border-radius:5px; font-family:"Microsoft YaHei"; font-size:13px; }
QMenu::item:selected { background:#2b6ef2; color:#ffffff; }
QMenu::item:disabled { color:#66799a; }
QMenu::separator { height:1px; background:#2f4468; margin:4px 8px; }
QToolTip { background:#0b1322; color:#ffffff; border:1px solid #2f4468; padding:4px 8px; font-size:12px; }
)QSS");
}

// Qt 自带的文案（消息框的 Yes / No / OK、文件对话框的按钮等）默认是英文，程序又没有带翻译文件；
// 这里直接把标准按钮换成中文，不用为此往安装包里加 .qm
class StandardButtonTranslator : public QTranslator {
public:
    explicit StandardButtonTranslator(QObject* parent = nullptr) : QTranslator(parent) {}

    bool isEmpty() const override { return false; }

    QString translate(const char* context, const char* sourceText, const char*, int) const override {
        if (!sourceText || !context) return QString();
        if (qstrcmp(context, "QDialogButtonBox") && qstrcmp(context, "QPlatformTheme")
            && qstrcmp(context, "QMessageBox")) {
            return QString();
        }
        // 中文必须用 QStringLiteral（宽字符字面量）；普通 "…" 字面量会被编译器按系统代码页编码
        struct Row { const char* en; QString zh; };
        static const Row kTable[] = {
            { "OK", QStringLiteral("确定") }, { "&OK", QStringLiteral("确定") },
            { "Yes", QStringLiteral("是") }, { "&Yes", QStringLiteral("是(&Y)") },
            { "No", QStringLiteral("否") }, { "&No", QStringLiteral("否(&N)") },
            { "Cancel", QStringLiteral("取消") }, { "&Cancel", QStringLiteral("取消") },
            { "Close", QStringLiteral("关闭") }, { "&Close", QStringLiteral("关闭") },
            { "Apply", QStringLiteral("应用") }, { "Help", QStringLiteral("帮助") },
            { "Save", QStringLiteral("保存") }, { "&Save", QStringLiteral("保存") },
            { "Save All", QStringLiteral("全部保存") },
            { "Open", QStringLiteral("打开") }, { "Choose", QStringLiteral("选择") },
            { "Retry", QStringLiteral("重试") }, { "Ignore", QStringLiteral("忽略") },
            { "Abort", QStringLiteral("中止") }, { "Reset", QStringLiteral("重置") },
            { "Discard", QStringLiteral("放弃") },
            { "Restore Defaults", QStringLiteral("恢复默认") },
            { "Yes to &All", QStringLiteral("全部是(&A)") },
            { "N&o to All", QStringLiteral("全部否(&O)") },
            { "Show Details...", QStringLiteral("显示详情…") },
            { "Hide Details...", QStringLiteral("隐藏详情…") },
        };
        for (const Row& row : kTable) {
            if (qstrcmp(sourceText, row.en) == 0)
                return row.zh;
        }
        return QString();
    }
};

void Ui::applyAppTheme() {
    QFont f(QStringLiteral("Microsoft YaHei"));
    f.setPixelSize(13);
    qApp->setFont(f);
    qApp->setStyleSheet(lightQss());
    qApp->installTranslator(new StandardButtonTranslator(qApp));
}

void Ui::applyLight(QWidget* w, const QString& specific) {
    w->setStyleSheet(specific + lightQss());
}

void Ui::applyDark(QWidget* w, const QString& specific) {
    w->setStyleSheet(specific + darkQss());
}

// ---------------------------------------------------------------- 显示缩放

namespace {

// 启动时每块屏的 DPI，用来判断运行时系统是不是真的把缩放改掉了
QHash<QString, UINT>& startupDpiMap() {
    static QHash<QString, UINT> map;
    return map;
}

constexpr UINT kWmDpiChanged = 0x02E0;   // WM_DPICHANGED

using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
GetDpiForMonitorFn g_getDpiForMonitor = nullptr;    // applyDisplayScaling 里取到后留着，运行时要拿它复查

// 缩放比例是这份程序自己写进环境变量的（不是用户设的），重启子进程前要清掉，
// 否则子进程会以为“用户指定过比例”，照旧用改之前的值。
bool g_scaleEnvSetByApp = false;

} // namespace

void Ui::applyDisplayScaling() {
    // 用户自己设过这两个变量就按用户的来
    if (qEnvironmentVariableIsSet("QT_SCREEN_SCALE_FACTORS") || qEnvironmentVariableIsSet("QT_SCALE_FACTOR"))
        return;

    // 先说清楚为什么不用 Qt::AA_EnableHighDpiScaling：Qt 5 会把这个比例取整，
    // 150% 直接变成 200%（窗口从 1.5 倍涨到 2 倍），实测 1125 逻辑宽的窗口变成 2250 物理宽。
    // 所以这里自己按每块屏的实际 DPI 算出比例交给 Qt。

    // 先按显示器声明 DPI 感知，否则系统一律按 96 DPI 回答。Qt 接管窗口系统时也会做同样的声明，
    // 那时系统会拒绝第二次设置，Qt 自己会处理，这里不用管
    if (HMODULE shcore = LoadLibraryW(L"shcore.dll")) {     // Windows 8.1 起才有
        using SetDpiAwarenessFn = HRESULT(WINAPI*)(int);
        const auto setDpiAwareness = reinterpret_cast<SetDpiAwarenessFn>(
            GetProcAddress(shcore, "SetProcessDpiAwareness"));
        if (setDpiAwareness)
            setDpiAwareness(2 /* PROCESS_PER_MONITOR_DPI_AWARE */);
        g_getDpiForMonitor = reinterpret_cast<GetDpiForMonitorFn>(
            GetProcAddress(shcore, "GetDpiForMonitor"));
    }
    else {
        SetProcessDPIAware();
    }
    GetDpiForMonitorFn getDpiForMonitor = g_getDpiForMonitor;

    // Windows 8 及更早没有逐显示器的 DPI，全系统一个值
    UINT systemDpi = 96;
    if (!getDpiForMonitor) {
        HDC dc = GetDC(nullptr);
        if (dc) {
            systemDpi = static_cast<UINT>(GetDeviceCaps(dc, LOGPIXELSX));
            ReleaseDC(nullptr, dc);
        }
    }

    // 每块屏按自己的 DPI 算出比例（96 = 100%），写成 Qt 认得的“屏幕名=比例”列表
    struct EnumCtx {
        QByteArray specs;
        GetDpiForMonitorFn getDpiForMonitor;
        UINT systemDpi;
    } ctx{ QByteArray(), getDpiForMonitor, systemDpi };
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM param) -> BOOL {
        EnumCtx& c = *reinterpret_cast<EnumCtx*>(param);
        MONITORINFOEXW info;
        ZeroMemory(&info, sizeof(info));
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(monitor, &info))
            return TRUE;
        UINT dpiX = c.systemDpi;
        UINT dpiY = c.systemDpi;
        if (c.getDpiForMonitor) {
            dpiX = 96;
            dpiY = 96;
            c.getDpiForMonitor(monitor, 0 /* MDT_EFFECTIVE_DPI */, &dpiX, &dpiY);
        }
        // 全部记下来：运行中改缩放时要拿它比对，100% 的屏也得记
        startupDpiMap().insert(QString::fromWCharArray(info.szDevice), dpiX);
        if (dpiX <= 96)
            return TRUE;    // 100% 的屏不用写
        if (!c.specs.isEmpty())
            c.specs.append(';');
        c.specs += QString::fromWCharArray(info.szDevice).toLocal8Bit()
            + '=' + QByteArray::number(dpiX / 96.0);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    if (!ctx.specs.isEmpty()) {
        qputenv("QT_SCREEN_SCALE_FACTORS", ctx.specs);
        g_scaleEnvSetByApp = true;
    }
}

namespace {

// 运行中在 Windows 里改了显示缩放：Qt 5 一旦把缩放比例定下来就不许再改，只能重开进程。
// 启动时把每块屏的 DPI 记在 startupDpiMap() 里；运行中拿当前 DPI 和它比，真变了才重启，
// 窗口只是挪到另一块屏不算。触发有两条路：系统发来的 WM_DPICHANGED，以及每秒自己对一遍
// 显示器 DPI。之所以不能只靠消息：实测改缩放时系统不一定把消息送到每个窗口，漏了就会
// 一直停在旧比例上（窗口被系统放大、里面的字还是旧大小）。
// 早先版本还用 QSettings 里的时间戳做过“15 秒内最多重启一次”，结果把紧接着的第二次
// 改缩放拦掉了（150→100 刚重启完，马上改回 150 就不动了），已去掉；防死循环靠的是
// “新进程启动时重新读 DPI，比例一致就不会再重启”。
class DpiChangeWatcher final : public QAbstractNativeEventFilter {
public:
    static const char* selfTestEnv() { return "RESTREMINDER_TEST_DPI_CHANGE"; }

    DpiChangeWatcher() {
        // 每秒核对一遍显示器 DPI，兜住没收到 WM_DPICHANGED 的情况
        QTimer* timer = new QTimer(qApp);
        QObject::connect(timer, &QTimer::timeout, qApp, []() { DpiChangeWatcher::checkNow(); });
        timer->start(1000);
    }

    // 当前各块屏的 DPI 有没有和启动时记下的不一样的
    static bool dpiChangedSinceStartup() {
        if (!g_getDpiForMonitor || startupDpiMap().isEmpty())
            return false;
        struct Ctx { bool changed; } ctx{ false };
        EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM param) -> BOOL {
            Ctx& c = *reinterpret_cast<Ctx*>(param);
            MONITORINFOEXW info;
            ZeroMemory(&info, sizeof(info));
            info.cbSize = sizeof(info);
            if (!GetMonitorInfoW(monitor, &info))
                return TRUE;
            UINT dpiX = 0;
            UINT dpiY = 0;
            if (FAILED(g_getDpiForMonitor(monitor, 0 /* MDT_EFFECTIVE_DPI */, &dpiX, &dpiY)))
                return TRUE;
            const QString dev = QString::fromWCharArray(info.szDevice);
            const auto it = startupDpiMap().constFind(dev);
            if (it == startupDpiMap().constEnd()) {
                // 启动后新接上的屏：从它当前的值记起，以后变了才算
                startupDpiMap().insert(dev, dpiX);
                return TRUE;
            }
            if (it.value() != dpiX)
                c.changed = true;
            return TRUE;
        }, reinterpret_cast<LPARAM>(&ctx));
        return ctx.changed;
    }

    // 发现比例变了：等系统把这一轮缩放切完（1.5 秒）再重启
    static void checkNow() {
        if (s_scheduled || s_restarted)
            return;
        if (!dpiChangedSinceStartup())
            return;
        s_scheduled = true;
        QTimer::singleShot(1500, qApp, []() { DpiChangeWatcher::restart(); });
    }

    // 重启自身，参数照旧；顺手去掉自测用的那个环境变量和本程序自己写进去的比例，免得子进程沿用旧值
    static void restart() {
        if (s_restarted)
            return;

        const QString exe = QCoreApplication::applicationFilePath();
        QStringList args = QCoreApplication::arguments();
        if (!args.isEmpty())
            args.removeFirst();     // 第一个是 exe 自身路径
        // 把刚才开着的窗口告诉新进程，重启后照样打开，不至于“一缩放窗口就没了”
        const QStringList tokens = Ui::visibleWindowTokens();
        if (!tokens.isEmpty()) {
            args << QStringLiteral("--reopen") << tokens.join(QLatin1Char(','));
        }
        args << QStringLiteral("--restart");   // 新进程多等一会儿旧的退出，别再弹“已经在运行”

        qunsetenv(selfTestEnv());   // 子进程别继承自测开关
        if (g_scaleEnvSetByApp) {
            // 比例是自己算的，别带进子进程，否则它会当成人手设的、继续用旧比例
            qunsetenv("QT_SCREEN_SCALE_FACTORS");
            g_scaleEnvSetByApp = false;
        }
        s_restarted = true;
        if (!QProcess::startDetached(exe, args)) {
            // 没拉起来就继续用旧进程跑，下一秒再核对应还会触发
            s_restarted = false;
            s_scheduled = false;
            return;
        }
        QCoreApplication::quit();
    }

    bool nativeEventFilter(const QByteArray& type, void* message, long*) override {
        if (type != QByteArrayLiteral("windows_generic_MSG"))
            return false;
        MSG* msg = static_cast<MSG*>(message);
        if (msg && msg->message == kWmDpiChanged)
            checkNow();
        return false;
    }

private:
    static bool s_scheduled;   // 已经排上重启了，别再排
    static bool s_restarted;   // 本进程已经重启过（正在退出）
};

bool DpiChangeWatcher::s_scheduled = false;
bool DpiChangeWatcher::s_restarted = false;

} // namespace

void Ui::followDisplayScaleChanges() {
    qApp->installNativeEventFilter(new DpiChangeWatcher);

    // 自测开关：设了 RESTREMINDER_TEST_DPI_CHANGE=<毫秒> 就到点走一遍“缩放变了”的重启流程，
    // 否则只有真去改系统缩放才能验证这条路。重启出来的子进程不会再带这个变量，不会循环重启。
    const QByteArray delay = qgetenv(DpiChangeWatcher::selfTestEnv());
    if (!delay.isEmpty()) {
        QTimer::singleShot(delay.toInt(), qApp, []() { DpiChangeWatcher::restart(); });
    }
}

QStringList Ui::visibleWindowTokens() {
    QStringList tokens;
    const QWidgetList widgets = qApp->topLevelWidgets();
    for (QWidget* w : widgets) {
        if (!w || !w->isVisible())
            continue;
        const QByteArray cls = w->metaObject()->className();
        QString token;
        if (cls == QByteArrayLiteral("MusicPlayerWidget"))
            token = QStringLiteral("music");
        else if (cls == QByteArrayLiteral("VideoPlayerWidget"))
            token = QStringLiteral("video");
        else if (cls == QByteArrayLiteral("PasswordVaultDialog"))
            token = QStringLiteral("vault");
        else if (cls == QByteArrayLiteral("BackupDialog"))
            token = QStringLiteral("backup");
        else if (cls == QByteArrayLiteral("RemotePowerDialog"))
            token = QStringLiteral("power");
        if (!token.isEmpty() && !tokens.contains(token))
            tokens << token;
    }
    return tokens;
}

void Ui::migrateWindowGeometry() {
    QSettings st(AppSettings::org(), AppSettings::app());
    if (st.value(QStringLiteral("windowGeometryScaled")).toBool())
        return;
    // 只有开了显示缩放的机器上旧尺寸才偏大；100% 时逻辑像素就是物理像素，原样保留
    QScreen* screen = QGuiApplication::primaryScreen();
    if (screen && screen->devicePixelRatio() > 1.0) {
        for (const QString& key : st.allKeys()) {
            if (key.endsWith(QLatin1String("Geo")))
                st.remove(key);
        }
    }
    st.setValue(QStringLiteral("windowGeometryScaled"), true);
}

QPixmap Ui::fitPixmap(const QPixmap& src, const QSize& logicalSize, Qt::AspectRatioMode mode) {
    QScreen* screen = QGuiApplication::primaryScreen();
    const qreal dpr = screen ? screen->devicePixelRatio() : 1.0;
    QPixmap pm = src.scaled(logicalSize * dpr, mode, Qt::SmoothTransformation);
    pm.setDevicePixelRatio(dpr);
    return pm;
}

namespace {

// 挂在窗口上，第一次显示时把它收进所在屏幕的范围，然后自己退场
class ScreenClamp final : public QObject {
public:
    explicit ScreenClamp(QWidget* w) : QObject(w) { w->installEventFilter(this); }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Show) {
            clamp(static_cast<QWidget*>(watched));
            deleteLater();
        }
        return QObject::eventFilter(watched, event);
    }

    static void clamp(QWidget* w) {
        if (w->isMaximized() || w->isFullScreen())
            return;
        QRect fr = w->frameGeometry();
        QScreen* screen = QGuiApplication::screenAt(fr.center());
        if (!screen) {
            for (QScreen* s : QGuiApplication::screens()) {
                if (s->availableGeometry().intersects(fr)) { screen = s; break; }
            }
        }
        if (!screen)
            screen = QGuiApplication::primaryScreen();
        if (!screen)
            return;
        const QRect avail = screen->availableGeometry();
        // 这时候窗口还没创建，frameGeometry 里没有系统标题栏：给带边框的窗口留出标题栏的高度
        const int caption = (w->windowFlags() & Qt::FramelessWindowHint) ? 0 : 40;
        const QSize maxSize(avail.width(), avail.height() - caption);
        if (w->width() > maxSize.width() || w->height() > maxSize.height())
            w->resize(w->size().boundedTo(maxSize));
        // 标题栏别跑到屏幕外
        fr = w->frameGeometry();
        const int x = qMax(avail.left(), qMin(fr.left(), avail.right() - fr.width() + 1));
        const int y = qMax(avail.top(), qMin(fr.top(), avail.bottom() - fr.height() + 1));
        if (x != fr.left() || y != fr.top())
            w->move(w->pos() + QPoint(x, y) - fr.topLeft());
    }
};

} // namespace

void Ui::keepOnScreen(QWidget* w) {
    if (w)
        new ScreenClamp(w);
}

// ---------------------------------------------------------------- 控件

Ui::ElideLabel::ElideLabel(Qt::TextElideMode mode, QWidget* parent)
    : QLabel(parent), m_mode(mode) {
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    setMinimumWidth(0);
    setTextFormat(Qt::PlainText);
}

void Ui::ElideLabel::setFullText(const QString& text) {
    m_full = text;
    QLabel::setText(text);
    setToolTip(text);
}

void Ui::ElideLabel::paintEvent(QPaintEvent*) {
    QPainter p(this);
    const QString shown = fontMetrics().elidedText(m_full, m_mode, width());
    style()->drawItemText(&p, rect(), alignment() | Qt::AlignVCenter, palette(),
                          isEnabled(), shown, foregroundRole());
}

Ui::NavButton::NavButton(const QString& text, QWidget* parent)
    : QPushButton(text, parent) {
    setObjectName(QStringLiteral("nav"));
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
}

void Ui::NavButton::paintEvent(QPaintEvent* e) {
    QPushButton::paintEvent(e);
    if (!isChecked()) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(QStringLiteral("#2b6ef2")));
    p.drawRoundedRect(QRectF(4, (height() - 16) / 2.0, 3, 16), 1.5, 1.5);
}

void Ui::setFullText(QLabel* label, const QString& text) {
    if (ElideLabel* e = dynamic_cast<ElideLabel*>(label))
        e->setFullText(text);
    else
        label->setText(text);
}

QFrame* Ui::newCard(QWidget* parent, QVBoxLayout** body, const char* name,
                    int margin, int spacing) {
    QFrame* card = new QFrame(parent);
    card->setObjectName(QString::fromLatin1(name));
    QVBoxLayout* v = new QVBoxLayout(card);
    v->setContentsMargins(margin, margin, margin, margin);
    v->setSpacing(spacing);
    if (body) *body = v;
    return card;
}

QPushButton* Ui::makeBtn(const QString& text, QWidget* parent,
                         const char* variant, const char* size) {
    QPushButton* b = new QPushButton(text, parent);
    if (variant && *variant) b->setProperty("variant", QString::fromLatin1(variant));
    if (size && *size) {
        b->setProperty("size", QString::fromLatin1(size));
    } else {
        b->setMinimumWidth(80);
    }
    b->setCursor(Qt::PointingHandCursor);
    return b;
}

QWidget* Ui::newPageHeader(QWidget* parent, const QString& title, const QString& sub) {
    QWidget* head = new QWidget(parent);
    QVBoxLayout* v = new QVBoxLayout(head);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(3);
    QLabel* t = new QLabel(title, head);
    t->setObjectName(QStringLiteral("pageTitle"));
    QLabel* s = new QLabel(sub, head);
    s->setObjectName(QStringLiteral("pageSub"));
    v->addWidget(t);
    v->addWidget(s);
    return head;
}

QLabel* Ui::makePill(QWidget* parent, const QString& tone, const QString& text) {
    QLabel* pill = new QLabel(parent);
    pill->setObjectName(QStringLiteral("pill"));
    pill->setProperty("tone", tone);
    pill->setText(text);
    return pill;
}

void Ui::setPill(QLabel* pill, const QString& tone, const QString& text) {
    pill->setProperty("tone", tone);
    pill->setText(text);
    pill->style()->unpolish(pill);
    pill->style()->polish(pill);
}

QFont Ui::pixelFont(QWidget* w, int px, bool bold) {
    QFont f = w->font();
    f.setFamily(QStringLiteral("Microsoft YaHei"));
    f.setPixelSize(px);
    f.setBold(bold);
    return f;
}

// ---------------------------------------------------------------- 图标
// 单色线条图标，直接用 QPainter 画（不往安装包里塞一整套图）：一套统一粗细的笔画，
// 颜色跟按钮文字走，尺寸按显示缩放出图，高缩放屏上不发虚。
namespace {

// 在 16×16 的坐标系里画图标本体；调用方已设好画笔颜色并按缩放比例缩放画布
void drawIconBody(const QString& n, QPainter& p) {
    QPen pen = p.pen();
    pen.setWidthF(1.6);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    const QColor c = pen.color();
    auto line = [&p](qreal x1, qreal y1, qreal x2, qreal y2) { p.drawLine(QLineF(x1, y1, x2, y2)); };
    auto poly = [&p](std::initializer_list<QPointF> pts) {
        p.drawPolygon(pts.begin(), int(pts.size()));
    };
    auto fill = [&p, c, pen](std::initializer_list<QPointF> pts) {
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawPolygon(pts.begin(), int(pts.size()));
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
    };
    auto arc = [&p](qreal x, qreal y, qreal w, qreal h, int startDeg, int spanDeg) {
        p.drawArc(QRectF(x, y, w, h), startDeg * 16, spanDeg * 16);
    };
    auto lines = [&p](std::initializer_list<QPointF> pts) {
        p.drawPolyline(pts.begin(), int(pts.size()));
    };

    if (n == QStringLiteral("folder")) {                 // 打开 / 浏览 / 选择目录
        QPainterPath path;
        path.moveTo(2, 13); path.lineTo(2, 4.2); path.lineTo(6.1, 4.2); path.lineTo(7.6, 6.2);
        path.lineTo(14, 6.2); path.lineTo(14, 13); path.closeSubpath();
        p.drawPath(path);
    }
    else if (n == QStringLiteral("folder-plus")) {       // 添加文件夹
        QPainterPath path;
        path.moveTo(2, 13); path.lineTo(2, 3.6); path.lineTo(5.9, 3.6); path.lineTo(7.4, 5.6);
        path.lineTo(13.2, 5.6); path.lineTo(13.2, 8);
        p.drawPath(path);
        line(8.9, 10.9, 13.1, 10.9);
        line(11, 8.8, 11, 13);
    }
    else if (n == QStringLiteral("refresh")) {           // 刷新 / 检查更新
        arc(3.4, 3.4, 9.2, 9.2, 30, 300);
        line(10.6, 3.7, 12.8, 5.2);
        line(10.6, 3.7, 10.8, 6.4);
    }
    else if (n == QStringLiteral("sync")) {              // 检查变化
        arc(4, 4, 8, 8, 0, 180);
        arc(4, 4, 8, 8, 180, 180);
        line(13.1, 8, 12, 5.4);
        line(10.9, 8, 12, 5.4);
        line(2.9, 8, 4, 10.6);
        line(5.1, 8, 4, 10.6);
    }
    else if (n == QStringLiteral("funnel")) {            // 排除规则
        QPainterPath path;
        path.moveTo(2.6, 3); path.lineTo(13.4, 3); path.lineTo(9.2, 8.2); path.lineTo(9.2, 12.6);
        path.lineTo(6.8, 11.2); path.lineTo(6.8, 8.2); path.closeSubpath();
        p.drawPath(path);
    }
    else if (n == QStringLiteral("pencil")) {            // 编辑 / 改路径
        QPainterPath path;
        path.moveTo(3, 13); path.lineTo(3.9, 10.3); path.lineTo(11.2, 3); path.lineTo(13, 4.8);
        path.lineTo(5.7, 12.1); path.lineTo(3, 13);
        p.drawPath(path);
        line(10.4, 3.8, 12.2, 5.6);
    }
    else if (n == QStringLiteral("x")) {                 // 移除
        line(4.2, 4.2, 11.8, 11.8);
        line(11.8, 4.2, 4.2, 11.8);
    }
    else if (n == QStringLiteral("x-circle")) {          // 取消任务
        p.drawEllipse(QRectF(3.4, 3.4, 9.2, 9.2));
        line(6.3, 6.3, 9.7, 9.7);
        line(9.7, 6.3, 6.3, 9.7);
    }
    else if (n == QStringLiteral("trash")) {             // 删除
        line(3.5, 4.6, 12.5, 4.6);
        line(6.3, 4.6, 6.3, 3.1);
        line(6.3, 3.1, 9.7, 3.1);
        line(9.7, 3.1, 9.7, 4.6);
        QPainterPath path;
        path.moveTo(4.6, 4.6); path.lineTo(5.3, 13.2); path.lineTo(10.7, 13.2); path.lineTo(11.4, 4.6);
        p.drawPath(path);
        line(6.7, 6.8, 6.9, 11);
        line(9.3, 6.8, 9.1, 11);
    }
    else if (n == QStringLiteral("eye")) {               // 浏览快照内容 / 显示密码
        QPainterPath path;
        path.moveTo(2.6, 8);
        path.cubicTo(5, 4.6, 11, 4.6, 13.4, 8);
        path.cubicTo(11, 11.4, 5, 11.4, 2.6, 8);
        p.drawPath(path);
        p.drawEllipse(QRectF(5.9, 5.9, 4.2, 4.2));
    }
    else if (n == QStringLiteral("eye-off")) {           // 隐藏密码
        QPainterPath path;
        path.moveTo(2.6, 8);
        path.cubicTo(5, 4.6, 11, 4.6, 13.4, 8);
        path.cubicTo(11, 11.4, 5, 11.4, 2.6, 8);
        p.drawPath(path);
        line(3.2, 12.8, 12.8, 3.2);
    }
    else if (n == QStringLiteral("undo")) {              // 恢复 / 恢复默认
        QPainterPath path;
        path.moveTo(2.8, 5.8); path.lineTo(8, 5.8);
        path.cubicTo(10.9, 5.8, 13.1, 7.4, 13.1, 9.9);
        path.lineTo(13.1, 11);
        p.drawPath(path);
        line(2.8, 5.8, 5.4, 3.6);
        line(2.8, 5.8, 5.4, 7.9);
    }
    else if (n == QStringLiteral("alert")) {             // 确认框：需要留意
        arc(2.6, 2.6, 10.8, 10.8, 0, 360);
        line(8, 4.6, 8, 9.2);
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawEllipse(QRectF(7.1, 10.6, 1.8, 1.8));
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
    }
    else if (n == QStringLiteral("broom")) {             // 清理无用数据
        line(12.7, 3.3, 7.6, 8.4);
        fill({ QPointF(7.2, 8.2), QPointF(2.8, 11.7), QPointF(4.4, 13.4), QPointF(9, 10.4) });
    }
    else if (n == QStringLiteral("plus")) {              // 新增
        line(8, 3.8, 8, 12.2);
        line(3.8, 8, 12.2, 8);
    }
    else if (n == QStringLiteral("user")) {              // 复制用户名
        p.drawEllipse(QRectF(5.7, 3.1, 4.6, 4.6));
        QPainterPath path;
        path.moveTo(3.2, 13.4);
        path.cubicTo(3.2, 9.6, 12.8, 9.6, 12.8, 13.4);
        p.drawPath(path);
    }
    else if (n == QStringLiteral("key")) {               // 复制密码
        p.drawEllipse(QRectF(2.8, 2.8, 5.6, 5.6));
        line(7.4, 7.4, 13.2, 13.2);
        line(10.3, 10.3, 12.3, 8.3);
    }
    else if (n == QStringLiteral("clock")) {             // 复制动态码
        p.drawEllipse(QRectF(3.3, 3.3, 9.4, 9.4));
        p.drawLine(QPointF(8, 5), QPointF(8, 8.2));
        p.drawLine(QPointF(8, 8.2), QPointF(10.4, 9.4));
    }
    else if (n == QStringLiteral("download")) {          // 导出 CSV
        line(3.2, 10.9, 3.2, 13);
        line(3.2, 13, 12.8, 13);
        line(12.8, 13, 12.8, 10.9);
        line(8, 3, 8, 9.4);
        line(5.7, 7.1, 8, 9.4);
        line(10.3, 7.1, 8, 9.4);
    }
    else if (n == QStringLiteral("chev-up")) {           // 上移
        lines({ QPointF(4.6, 9.8), QPointF(8, 6.4), QPointF(11.4, 9.8) });
    }
    else if (n == QStringLiteral("chev-down")) {         // 下移
        lines({ QPointF(4.6, 6.2), QPointF(8, 9.6), QPointF(11.4, 6.2) });
    }
    else if (n == QStringLiteral("top")) {               // 置顶
        lines({ QPointF(4.6, 7.2), QPointF(8, 4.2), QPointF(11.4, 7.2) });
        lines({ QPointF(4.6, 11), QPointF(8, 8), QPointF(11.4, 11) });
    }
    else if (n == QStringLiteral("bottom")) {            // 置底
        lines({ QPointF(4.6, 9), QPointF(8, 12), QPointF(11.4, 9) });
        lines({ QPointF(4.6, 5.2), QPointF(8, 8.2), QPointF(11.4, 5.2) });
    }
    else if (n == QStringLiteral("chev-right")) {        // 进入
        lines({ QPointF(6.2, 4.6), QPointF(9.8, 8), QPointF(6.2, 11.4) });
    }
    else if (n == QStringLiteral("prev")) {              // 上一部 / 上一曲（|<）
        fill({ QPointF(11.2, 3.8), QPointF(11.2, 12.2), QPointF(5.0, 8) });
        line(3.4, 3.8, 3.4, 12.2);
    }
    else if (n == QStringLiteral("next")) {              // 下一部 / 下一曲（>|）
        fill({ QPointF(4.8, 3.8), QPointF(4.8, 12.2), QPointF(11.0, 8) });
        line(12.6, 3.8, 12.6, 12.2);
    }
    else if (n == QStringLiteral("play")) {
        fill({ QPointF(5.4, 3.6), QPointF(5.4, 12.4), QPointF(12.6, 8) });
    }
    else if (n == QStringLiteral("pause")) {
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawRoundedRect(QRectF(4.4, 3.7, 2.7, 8.6), 1, 1);
        p.drawRoundedRect(QRectF(8.9, 3.7, 2.7, 8.6), 1, 1);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
    }
    else if (n == QStringLiteral("stop")) {
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawRoundedRect(QRectF(4.3, 4.3, 7.4, 7.4), 1.2, 1.2);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
    }
    else if (n == QStringLiteral("volume")) {            // 有声（点它静音）
        fill({ QPointF(2.6, 6.1), QPointF(5.1, 6.1), QPointF(8.2, 3.4), QPointF(8.2, 12.6),
               QPointF(5.1, 9.9), QPointF(2.6, 9.9) });
        arc(6.6, 5.3, 4.2, 5.4, -45, 90);
        arc(6.0, 3.3, 7.4, 9.4, -45, 90);
    }
    else if (n == QStringLiteral("volume-x")) {          // 静音（点它取消静音）
        fill({ QPointF(2.6, 6.1), QPointF(5.1, 6.1), QPointF(8.2, 3.4), QPointF(8.2, 12.6),
               QPointF(5.1, 9.9), QPointF(2.6, 9.9) });
        line(9.9, 6, 13.5, 10);
        line(13.5, 6, 9.9, 10);
    }
    else if (n == QStringLiteral("order")) {             // 顺序播放
        line(2.8, 4.6, 9.6, 4.6);
        line(2.8, 8, 7.6, 8);
        line(2.8, 11.4, 9.6, 11.4);
        line(12.4, 3.6, 12.4, 12.2);
        line(10.8, 10.6, 12.4, 12.2);
        line(14.0, 10.6, 12.4, 12.2);
    }
    else if (n == QStringLiteral("repeat")) {            // 循环播放
        line(3.2, 5.4, 12.8, 5.4);
        line(12.8, 5.4, 11.0, 3.9);
        line(12.8, 5.4, 11.0, 6.9);
        line(12.8, 10.6, 3.2, 10.6);
        line(3.2, 10.6, 5.0, 9.1);
        line(3.2, 10.6, 5.0, 12.1);
    }
    else if (n == QStringLiteral("repeat1")) {           // 单曲循环
        line(3.2, 5.0, 12.8, 5.0);
        line(12.8, 5.0, 11.0, 3.6);
        line(12.8, 5.0, 11.0, 6.4);
        line(12.8, 11.2, 3.2, 11.2);
        line(3.2, 11.2, 5.0, 9.8);
        line(3.2, 11.2, 5.0, 12.6);
        line(7.3, 7.8, 8.3, 6.8);
        line(8.3, 6.8, 8.3, 9.4);
        line(7.3, 9.4, 9.3, 9.4);
    }
    else if (n == QStringLiteral("shuffle")) {           // 随机播放
        line(2.8, 5, 5.6, 5);
        line(5.6, 5, 10.4, 11);
        line(10.4, 11, 13.2, 11);
        line(11.6, 9.5, 13.2, 11);
        line(11.6, 12.5, 13.2, 11);
        line(2.8, 11, 5.6, 11);
        line(5.6, 11, 10.4, 5);
        line(10.4, 5, 13.2, 5);
        line(11.6, 3.5, 13.2, 5);
        line(11.6, 6.5, 13.2, 5);
    }
    else if (n == QStringLiteral("expand")) {            // 全屏
        lines({ QPointF(3, 6.2), QPointF(3, 3), QPointF(6.2, 3) });
        lines({ QPointF(9.8, 3), QPointF(13, 3), QPointF(13, 6.2) });
        lines({ QPointF(13, 9.8), QPointF(13, 13), QPointF(9.8, 13) });
        lines({ QPointF(6.2, 13), QPointF(3, 13), QPointF(3, 9.8) });
    }
    else if (n == QStringLiteral("lock")) {              // 立即锁定
        p.drawRoundedRect(QRectF(3.8, 7.2, 8.4, 5.8), 1.4, 1.4);
        arc(5.5, 3.0, 5.0, 7.6, 0, 180);
        line(5.5, 6.8, 5.5, 7.2);
        line(10.5, 6.8, 10.5, 7.2);
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawEllipse(QRectF(7.1, 9.3, 1.8, 1.8));
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
    }
    else if (n == QStringLiteral("wand")) {              // 生成强密码
        line(3.2, 12.8, 9.6, 6.4);
        line(12.2, 2.4, 12.2, 5.6);
        line(10.6, 4.0, 13.8, 4.0);
        line(11.4, 9.1, 13.4, 9.1);
        line(12.4, 8.1, 12.4, 10.1);
    }
    else if (n == QStringLiteral("history")) {           // 查看密码历史
        arc(3.3, 3.3, 9.4, 9.4, 30, 315);
        p.drawLine(QPointF(8, 5.2), QPointF(8, 8.2));
        p.drawLine(QPointF(8, 8.2), QPointF(10.2, 9.4));
        line(10.9, 3.6, 13.1, 5.05);
        line(10.9, 3.6, 11, 6.25);
    }
    else if (n == QStringLiteral("copy")) {              // 复制（两张纸叠在一起）
        p.drawRoundedRect(QRectF(5.6, 5.4, 7.8, 7.8), 1.6, 1.6);
        QPainterPath path;
        path.moveTo(10.4, 5.4); path.lineTo(10.4, 3.2); path.lineTo(2.8, 3.2); path.lineTo(2.8, 10.4);
        path.lineTo(5.6, 10.4);
        p.drawPath(path);
    }
    else if (n == QStringLiteral("check")) {             // 校验 / 通过
        lines({ QPointF(3.2, 8.4), QPointF(6.5, 11.6), QPointF(12.8, 4.7) });
    }
    else if (n == QStringLiteral("power")) {             // 开机 / 电源
        arc(3.2, 3.6, 9.6, 9.6, 120, 300);
        line(8, 2.6, 8, 8.2);
    }
    else if (n == QStringLiteral("signal")) {            // 检测状态（Wi-Fi 信号）
        arc(2.2, 5.6, 11.6, 11.6, 38, 104);
        arc(4.4, 7.8, 7.2, 7.2, 38, 104);
        arc(6.4, 9.8, 3.2, 3.2, 38, 104);
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawEllipse(QRectF(7.2, 10.5, 1.6, 1.6));
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
    }
    else if (n == QStringLiteral("camera")) {            // 立即快照
        p.drawRoundedRect(QRectF(2.4, 5.2, 11.2, 7.8), 1.6, 1.6);
        line(5.2, 5.2, 6.3, 3.3);
        line(6.3, 3.3, 9.7, 3.3);
        line(9.7, 3.3, 10.8, 5.2);
        p.drawEllipse(QRectF(6.2, 7.2, 3.6, 3.6));
    }
    else if (n == QStringLiteral("music")) {             // 整理音乐
        line(6.6, 11.5, 6.6, 4.4);
        line(6.6, 4.4, 11.8, 3.4);
        line(11.8, 3.4, 11.8, 10.3);
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawEllipse(QRectF(4.7, 10.7, 3.8, 2.9));
        p.drawEllipse(QRectF(9.9, 9.5, 3.8, 2.9));
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
    }
    else if (n == QStringLiteral("list-plus")) {         // 新建播放列表
        line(2.8, 4.4, 8.2, 4.4);
        line(2.8, 8, 8.2, 8);
        line(2.8, 11.6, 6.2, 11.6);
        line(11.4, 7.6, 11.4, 13.4);
        line(8.5, 10.5, 14.3, 10.5);
    }
}

} // namespace

QIcon Ui::icon(const QString& name, const QColor& color, int px) {
    QScreen* screen = QGuiApplication::primaryScreen();
    const qreal dpr = screen ? screen->devicePixelRatio() : 1.0;
    QPixmap pm(qRound(px * dpr), qRound(px * dpr));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    // pm 已经带了 devicePixelRatio，画布逻辑坐标就是 px×px；把 16×16 的图标坐标映射进去
    p.scale(px / 16.0, px / 16.0);
    QPen pen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    drawIconBody(name, p);
    p.end();
    QIcon ic;
    ic.addPixmap(pm);
    return ic;
}

void Ui::setBtnIcon(QPushButton* btn, const QString& name, const QColor& color,
                    int px, const QString& tooltip) {
    if (!btn) return;
    btn->setIconSize(QSize(px, px));
    btn->setIcon(icon(name, color, px));
    if (!tooltip.isEmpty())
        btn->setToolTip(tooltip);
}

QPushButton* Ui::makeIconBtn(const QString& name, const QString& tooltip, QWidget* parent,
                             const char* variant, const char* size, const QColor& iconColor) {
    QPushButton* b = makeBtn(QString(), parent, variant, size);
    int side = 34;
    int px = 16;
    if (qstrcmp(size, "sm") == 0)        { side = 30; px = 16; }
    else if (qstrcmp(size, "xs") == 0)   { side = 28; px = 15; }
    else if (qstrcmp(size, "tiny") == 0) { side = 26; px = 14; }
    else if (qstrcmp(size, "xxs") == 0)  { side = 22; px = 12; }
    QColor color = iconColor;
    if (!color.isValid()) {
        if (qstrcmp(variant, "primary") == 0)      color = QColor(255, 255, 255);
        else if (qstrcmp(variant, "danger") == 0)  color = QColor(0xd2, 0x4b, 0x47);
        else                                       color = QColor(0x41, 0x50, 0x6a);
    }
    b->setProperty("iconOnly", true);
    b->setMinimumWidth(0);
    b->setFixedWidth(side);
    setBtnIcon(b, name, color, px, tooltip);
    return b;
}

// ---------------------------------------------------------------- 设置键
// 判断依据只认“这份 exe 是不是编译输出目录里的”，不猜别的：
// VS 的产物固定落在 ...\x64\Release\ 或 ...\x64\Debug\ 下。
bool AppSettings::isDev() {
    static const bool dev = []() {
        if (qgetenv("RESTREMINDER_DEV") == QByteArray("1"))
            return true;
        const QString p = QCoreApplication::applicationDirPath().replace('\\', '/').toUpper();
        return p.endsWith(QLatin1String("/X64/RELEASE")) || p.endsWith(QLatin1String("/X64/DEBUG"));
    }();
    return dev;
}

QString AppSettings::org() {
    return QStringLiteral("MyCompany");
}

QString AppSettings::app() {
    return isDev() ? QStringLiteral("RestReminderAppDev") : QStringLiteral("RestReminderApp");
}

// ---------------------------------------------------------------- 确认框
// 项目里所有「要不要删 / 要不要做」的确认都走这里：白底、圆角按钮、取消在左确定在右，
// 和其余对话框一个模子；不再弹系统那种「是(Y) / 否(N)」。
bool Ui::confirm(QWidget* parent, const QString& title, const QString& text,
                 const QString& okText, bool danger) {
    QDialog dlg(parent);
    dlg.setWindowTitle(title);
    dlg.setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    dlg.setWindowFlag(Qt::WindowMaximizeButtonHint, false);
    dlg.setWindowFlag(Qt::WindowMinimizeButtonHint, false);
    applyLight(&dlg);

    QVBoxLayout* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(24, 20, 24, 16);
    lay->setSpacing(14);

    QLabel* head = new QLabel(title, &dlg);
    head->setObjectName(QStringLiteral("dialogTitle"));
    lay->addWidget(head);

    QLabel* badge = new QLabel(&dlg);
    badge->setPixmap(icon(QStringLiteral("alert"),
                          danger ? QColor(0xd2, 0x4b, 0x47) : QColor(0x2b, 0x6e, 0xf2), 22)
                 .pixmap(QSize(22, 22)));
    badge->setFixedSize(22, 22);

    QLabel* body = new QLabel(text, &dlg);
    body->setObjectName(QStringLiteral("bodyText"));
    body->setWordWrap(true);
    body->setTextInteractionFlags(Qt::TextSelectableByMouse);

    QHBoxLayout* bodyRow = new QHBoxLayout;
    bodyRow->setSpacing(12);
    bodyRow->addWidget(badge, 0, Qt::AlignTop);
    bodyRow->addWidget(body, 1);
    lay->addLayout(bodyRow);

    QPushButton* okBtn = makeBtn(okText, &dlg, danger ? "dangerFill" : "primary");
    QPushButton* cancelBtn = makeBtn(QStringLiteral("取消"), &dlg);
    QHBoxLayout* btnRow = new QHBoxLayout;
    btnRow->setSpacing(8);
    btnRow->addStretch(1);
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(okBtn);
    lay->addLayout(btnRow);

    // 危险动作回车默认落在「取消」，误按不会把东西删掉
    if (danger) {
        cancelBtn->setDefault(true);
        okBtn->setAutoDefault(false);
    }
    else {
        okBtn->setDefault(true);
    }

    QObject::connect(okBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    QObject::connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);

    dlg.setFixedWidth(440);
    dlg.adjustSize();
    keepOnScreen(&dlg);
    return dlg.exec() == QDialog::Accepted;
}
