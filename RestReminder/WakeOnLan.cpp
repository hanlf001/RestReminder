#include "WakeOnLan.h"

#include <QNetworkInterface>
#include <QtDebug>

WakeOnLan::WakeOnLan(QObject* parent) : QObject(parent) {
}

bool WakeOnLan::parseMac(const QString& mac, QByteArray& out) {
    QString clean;
    // 去掉常见分隔符，只保留十六进制字符
    for (QChar c : mac) {
        const ushort u = c.unicode();
        if ((u >= '0' && u <= '9') || (u >= 'a' && u <= 'f') || (u >= 'A' && u <= 'F'))
            clean += c;
    }
    if (clean.size() != 12)
        return false;

    out.clear();
    for (int i = 0; i < 12; i += 2) {
        bool ok = false;
        out.append(static_cast<char>(clean.mid(i, 2).toUInt(&ok, 16)));
        if (!ok)
            return false;
    }
    return true;
}

bool WakeOnLan::sendMagicPacket(const QString& mac, const QString& broadcast, quint16 port) {
    QByteArray macBytes;
    if (!parseMac(mac, macBytes)) {
        qDebug() << "MAC 格式错误:" << mac;
        return false;
    }

    // 魔术包 = 6 × 0xFF + 16 × MAC
    QByteArray packet;
    packet.append(QByteArray(6, static_cast<char>(0xFF)));
    for (int i = 0; i < 16; ++i)
        packet.append(macBytes);

    // 有些路由器不允许往 255.255.255.255 发包，这里同时做两种尝试：
    // 1) 全局广播 255.255.255.255
    // 2) 本机所在每个网段的子网定向广播（例如 192.168.31.255）
    bool ok = false;
    if (m_socket.writeDatagram(packet, QHostAddress(broadcast), port) != -1)
        ok = true;

    const QList<QNetworkInterface> ifaces = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface& iface : ifaces) {
        if (!(iface.flags() & QNetworkInterface::CanBroadcast))
            continue;
        for (const QNetworkAddressEntry& entry : iface.addressEntries()) {
            const QHostAddress bc = entry.broadcast();
            if (bc.isNull())
                continue;
            if (m_socket.writeDatagram(packet, bc, port) != -1)
                ok = true;
        }
    }

    qDebug() << (ok ? "魔术包已发送 -> " : "魔术包发送失败 -> ") << mac << "port" << port;
    return ok;
}
