#ifndef UIKIT_H
#define UIKIT_H

#include <QColor>
#include <QFont>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QString>

class QFrame;
class QPixmap;
class QSize;
class QVBoxLayout;
class QWidget;

// 全程序共用的视觉套件。设计变量取自 Kopia/qml-ui 客户端（备份窗口就是按它做的）：
// 浅色窗口 = 灰底 #f4f6fa + 白色圆角卡片 + 蓝色强调 #2b6ef2，深色窗口 = 藏青底 + 同一个蓝。
//
// 样式表分两层：lightQss() / darkQss() 是通用控件样式，启动时套在整个程序上；
// 各窗口自己的样式表只写带 objectName 的专属规则，深色窗口再拼上 darkQss() 换肤。
namespace Ui {

QString lightQss();
QString darkQss();

// 程序启动时调一次：全局字体 + 托盘菜单、消息框、文件对话框等基础样式
void applyAppTheme();

// 给窗口套主题：专属规则在前，通用控件样式在后
void applyLight(QWidget* w, const QString& specific = QString());
void applyDark(QWidget* w, const QString& specific = QString());

// 界面跟随 Windows 显示缩放要一起做的四件事。先是 applyDisplayScaling()：
// 必须在创建 QApplication 之前调用，按每块屏的 DPI 设好缩放比例（125% / 150% / 200%…）。
// 这里不用 Qt::AA_EnableHighDpiScaling：Qt 5 的这个开关会把比例取整，150% 会变成 200%。
void applyDisplayScaling();
// QApplication 建好之后调一次：运行中在 Windows 里改了显示缩放，按新比例重启自己（比例只能启动时定）
void followDisplayScaleChanges();
// 当前开着的窗口（restart 时带上，重启后照样打开）：music / video / vault / backup / power
QStringList visibleWindowTokens();
// 旧版不缩放时记下的窗口尺寸会偏大，清掉一次让各窗口按默认大小重新出现
void migrateWindowGeometry();
// 把图片缩到指定的逻辑尺寸，并带上显示缩放比例（150% 时实际像素是 1.5 倍），贴到界面上才不糊
QPixmap fitPixmap(const QPixmap& src, const QSize& logicalSize,
                  Qt::AspectRatioMode mode = Qt::KeepAspectRatio);
// 窗口第一次显示时收进所在屏幕的范围：默认大小可能比屏幕还大（小屏幕开了高缩放）
void keepOnScreen(QWidget* w);

// 长文本（路径、进度）放不下时用省略号，不撑大布局
class ElideLabel : public QLabel {
public:
    explicit ElideLabel(Qt::TextElideMode mode, QWidget* parent = nullptr);
    void setFullText(const QString& text);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    Qt::TextElideMode m_mode;
    QString m_full;
};

// 侧栏导航按钮：选中时左侧补一根 3×16 的蓝色圆角竖条（QSS 画不了）
class NavButton : public QPushButton {
public:
    explicit NavButton(const QString& text, QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent* e) override;
};

// 给 ElideLabel 设全文；普通 QLabel 退化为直接 setText
void setFullText(QLabel* label, const QString& text);

// 造一张白卡片（圆角 12、描边 #e4eaf3），body 是卡片内部布局
QFrame* newCard(QWidget* parent, QVBoxLayout** body, const char* name = "card",
                int margin = 16, int spacing = 12);

// 统一造按钮。variant："" 普通 / "primary" 蓝底 / "danger" 红字 / "ghost" 透明底；
// size："" 34px / "sm" 30px / "xs" 28px / "tiny" 26px / "xxs" 22px
QPushButton* makeBtn(const QString& text, QWidget* parent,
                     const char* variant = "", const char* size = "");

// 单色线条图标：按名字现画一枚，颜色跟按钮文字一致；按显示缩放出图，不发虚
QIcon icon(const QString& name, const QColor& color, int px = 16);
// 给已有按钮换图标和说明（用于播放/暂停、静音、显示/隐藏密码等会切换状态的按钮）
void setBtnIcon(QPushButton* btn, const QString& name, const QColor& color,
                int px = 16, const QString& tooltip = QString());

// 图标按钮：不写文字，说明放 tooltip；高宽和同档按钮一致，iconColor 缺省按 variant 取
QPushButton* makeIconBtn(const QString& name, const QString& tooltip, QWidget* parent,
                         const char* variant = "", const char* size = "",
                         const QColor& iconColor = QColor());

// 页头：大标题 + 一句副标题
QWidget* newPageHeader(QWidget* parent, const QString& title, const QString& sub);

// 状态胶囊（对齐 QML 的 Badge）：objectName 固定 pill，颜色由 tone 属性决定
QLabel* makePill(QWidget* parent, const QString& tone, const QString& text);
void setPill(QLabel* pill, const QString& tone, const QString& text);

// 统一的确认框：标题 + 说明 + 取消/确定，跟其他对话框同一套版式（不用系统的是/否）。
// danger = 删除/移除这类危险动作，确定键变红底白字，回车默认落在「取消」上更安全。
bool confirm(QWidget* parent, const QString& title, const QString& text,
             const QString& okText = QStringLiteral("确定"), bool danger = false);

QFont pixelFont(QWidget* w, int px, bool bold = false);

} // namespace Ui

// ---------------------------------------------------------------- 设置键
// 从源码目录跑出来的那份（VS 的 x64\Release / x64\Debug，或设了
// RESTREMINDER_DEV=1）算开发版，用独立的一套注册表键，
// 调试时不会把装好的那份的偏好、最近播放、自启项改掉。
namespace AppSettings {
bool isDev();
QString org();   // "MyCompany"
QString app();   // "RestReminderApp"，开发版是 "RestReminderAppDev"
} // namespace AppSettings

#endif // UIKIT_H
