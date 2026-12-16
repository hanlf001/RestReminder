#ifndef WAKEONLAN_H
#define WAKEONLAN_H

#include <QByteArray>
#include <QHostAddress>
#include <QObject>
#include <QString>
#include <QUdpSocket>

/**
 * 网络唤醒（Wake-on-LAN）
 * 原理：向局域网广播 6 字节 0xFF + 目标 MAC 重复 16 次（共 102 字节）的“魔术包”，
 *       目标网卡识别到自己的 MAC 后触发开机。
 * 前提：目标电脑 BIOS 已开启 Wake on LAN，且网线 / 网卡支持（Windows 下还需在
 *       设备管理器中允许网卡唤醒计算机）。
 */
class WakeOnLan : public QObject {
public:
    explicit WakeOnLan(QObject* parent = nullptr);

    /**
     * 发送魔术包
     * @param mac        目标电脑 MAC，支持 "60-3A-7C-95-10-E7" / "60:3A:7C:95:10:E7" / "603A7C9510E7"
     * @param broadcast  广播地址，默认 255.255.255.255
     * @param port       端口，常用 9（discard），部分网卡用 7
     * @return 成功返回 true
     */
    bool sendMagicPacket(const QString& mac,
                         const QString& broadcast = QStringLiteral("255.255.255.255"),
                         quint16 port = 9);

    /** 校验并解析 MAC 字符串为 6 字节数组，格式非法返回 false */
    static bool parseMac(const QString& mac, QByteArray& out);

private:
    QUdpSocket m_socket;
};

#endif // WAKEONLAN_H
