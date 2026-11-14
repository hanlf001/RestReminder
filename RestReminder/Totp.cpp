#include "Totp.h"

#include <QMessageAuthenticationCode>
#include <QCryptographicHash>
#include <QDateTime>
#include <QByteArray>
#include <cstring>

static const char kBase32Alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

// 把 base32 字符串解码为原始字节；失败返回空
static QByteArray base32Decode(const QString& in) {
    QByteArray out;
    int buffer = 0, bitsLeft = 0;
    const QByteArray compact = in.toUpper().toLatin1();
    for (char c : compact) {
        if (c == ' ' || c == '\t' || c == '-' || c == '=') continue;
        const char* p = std::strchr(kBase32Alphabet, c);
        if (!p) return QByteArray();  // 非法字符
        int v = static_cast<int>(p - kBase32Alphabet);
        buffer = (buffer << 5) | v;
        bitsLeft += 5;
        if (bitsLeft >= 8) {
            bitsLeft -= 8;
            out.append(static_cast<char>((buffer >> bitsLeft) & 0xFF));
        }
    }
    return out;
}

namespace Totp {

bool isValidSecret(const QString& secret) {
    return !base32Decode(secret).isEmpty();
}

QString generate(const QString& secret, qint64 timeSec) {
    QByteArray key = base32Decode(secret);
    if (key.isEmpty()) return QString();

    if (timeSec <= 0) timeSec = QDateTime::currentSecsSinceEpoch();
    qint64 counter = timeSec / 30;

    // 计数器转 8 字节大端
    QByteArray msg(8, '\0');
    for (int i = 7; i >= 0; --i) {
        msg[i] = static_cast<char>(counter & 0xFF);
        counter >>= 8;
    }

    QMessageAuthenticationCode hmac(QCryptographicHash::Sha1);
    hmac.setKey(key);
    hmac.addData(msg);
    QByteArray h = hmac.result();

    // 动态截断 (RFC 4226 5.3)
    int offset = static_cast<unsigned char>(h[h.size() - 1]) & 0x0F;
    int bin = ((static_cast<unsigned char>(h[offset])     & 0x7F) << 24)
            | ((static_cast<unsigned char>(h[offset + 1]) & 0xFF) << 16)
            | ((static_cast<unsigned char>(h[offset + 2]) & 0xFF) << 8)
            |  (static_cast<unsigned char>(h[offset + 3]) & 0xFF);
    int code = bin % 1000000;
    return QStringLiteral("%1").arg(code, 6, 10, QLatin1Char('0'));
}

int remainingSeconds(qint64 timeSec) {
    if (timeSec <= 0) timeSec = QDateTime::currentSecsSinceEpoch();
    return static_cast<int>(30 - (timeSec % 30));
}

} // namespace Totp
