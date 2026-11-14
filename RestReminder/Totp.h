#ifndef TOTP_H
#define TOTP_H

#include <QString>
#include <QByteArray>

// 按 RFC 6238 计算 TOTP 6 位动态码
// secret 为 base32 编码字符串（A-Z2-7，可带空格，会自动忽略）
// 返回 6 位数字字符串；secret 无效返回空
namespace Totp {
    // 验证 secret 字符串是否合法（只做格式校验，不尝试验证）
    bool isValidSecret(const QString& secret);

    // 计算当前时间的 6 位码
    // timeSec 为 unix 时间戳，默认用当前时间
    QString generate(const QString& secret, qint64 timeSec = 0);

    // 当前时间窗口剩余秒数（0-30），用于 UI 倒计时显示
    int remainingSeconds(qint64 timeSec = 0);
}

#endif // TOTP_H
