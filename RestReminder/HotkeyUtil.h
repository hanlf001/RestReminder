#ifndef HOTKEYUTIL_H
#define HOTKEYUTIL_H

// 全屏提醒"强制退出"快捷键的解析与校验。
// 设置对话框与提醒窗口共用这一套映射，避免两处逻辑不一致：
// 设置里能存进去的组合，提醒窗口一定按同一规则注册。

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <QString>
#include <QKeySequence>

namespace HotkeyUtil {

// 默认组合：Ctrl+Alt+Shift+Del
inline QString defaultText() {
    return QStringLiteral("Ctrl+Alt+Shift+Del");
}

// Qt 键值 -> Windows 虚拟键码。只支持快捷键常用键，其余视为不支持
inline bool qtKeyToVk(int key, UINT* vk) {
    if (key >= Qt::Key_A && key <= Qt::Key_Z) {
        *vk = static_cast<UINT>('A' + (key - Qt::Key_A));
        return true;
    }
    if (key >= Qt::Key_0 && key <= Qt::Key_9) {
        *vk = static_cast<UINT>('0' + (key - Qt::Key_0));
        return true;
    }
    if (key >= Qt::Key_F1 && key <= Qt::Key_F24) {
        *vk = static_cast<UINT>(VK_F1 + (key - Qt::Key_F1));
        return true;
    }
    switch (key) {
    case Qt::Key_Delete:    *vk = VK_DELETE;   return true;
    case Qt::Key_Insert:    *vk = VK_INSERT;   return true;
    case Qt::Key_Home:      *vk = VK_HOME;     return true;
    case Qt::Key_End:       *vk = VK_END;      return true;
    case Qt::Key_PageUp:    *vk = VK_PRIOR;    return true;
    case Qt::Key_PageDown:  *vk = VK_NEXT;     return true;
    case Qt::Key_Escape:    *vk = VK_ESCAPE;   return true;
    case Qt::Key_Space:     *vk = VK_SPACE;    return true;
    case Qt::Key_Tab:       *vk = VK_TAB;      return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:     *vk = VK_RETURN;   return true;
    case Qt::Key_Backspace: *vk = VK_BACK;     return true;
    case Qt::Key_Left:      *vk = VK_LEFT;     return true;
    case Qt::Key_Up:        *vk = VK_UP;       return true;
    case Qt::Key_Right:     *vk = VK_RIGHT;    return true;
    case Qt::Key_Down:      *vk = VK_DOWN;     return true;
    case Qt::Key_Pause:     *vk = VK_PAUSE;    return true;
    case Qt::Key_Print:     *vk = VK_SNAPSHOT; return true;
    case Qt::Key_Menu:      *vk = VK_APPS;     return true;
    default:                return false;
    }
}

// 解析 "Ctrl+Alt+Shift+Del" 这类文本。
// 必须带至少一个修饰键：无修饰键会抢占普通按键（例如单按 A），既危险又影响输入。
// 返回 false 表示设置无效，调用方应回退到 defaultText()。
inline bool parse(const QString& text, UINT* mods, UINT* vk) {
    const QKeySequence seq = QKeySequence::fromString(text, QKeySequence::PortableText);
    if (seq.isEmpty())
        return false;

    const int combined = seq[0];
    const Qt::KeyboardModifiers qmods =
        Qt::KeyboardModifiers(combined & Qt::KeyboardModifierMask);

    UINT wmods = 0;
    if (qmods & Qt::ControlModifier) wmods |= MOD_CONTROL;
    if (qmods & Qt::AltModifier)     wmods |= MOD_ALT;
    if (qmods & Qt::ShiftModifier)   wmods |= MOD_SHIFT;
    if (qmods & Qt::MetaModifier)    wmods |= MOD_WIN;
    if (wmods == 0)
        return false;

    const int key = combined & ~Qt::KeyboardModifierMask;
    if (!qtKeyToVk(key, vk))
        return false;

    *mods = wmods;
    return true;
}

// 仅校验文本是否为可用快捷键（不关心具体 VK 值）
inline bool isValid(const QString& text) {
    UINT mods = 0;
    UINT vk = 0;
    return parse(text, &mods, &vk);
}

} // namespace HotkeyUtil

#endif // HOTKEYUTIL_H
