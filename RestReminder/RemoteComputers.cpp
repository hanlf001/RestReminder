#include "RemoteComputers.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QtDebug>

#include <windows.h>
#include <wincrypt.h>

RemoteComputerStore& RemoteComputerStore::instance() {
    static RemoteComputerStore s;
    return s;
}

QString RemoteComputerStore::filePath() const {
    // AppDataLocation = %APPDATA%\Rest Reminder（applicationName 在 main.cpp 里设好）
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
           + QStringLiteral("/remote_computers.json");
}

QByteArray RemoteComputerStore::encrypt(const QByteArray& plain) {
    if (plain.isEmpty())
        return QByteArray();
    DATA_BLOB in, out;
    in.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(plain.constData()));
    in.cbData = static_cast<DWORD>(plain.size());
    if (!CryptProtectData(&in, L"RestReminder remote computer password",
                          nullptr, nullptr, nullptr, 0, &out))
        return QByteArray();
    QByteArray result(reinterpret_cast<char*>(out.pbData), static_cast<int>(out.cbData));
    LocalFree(out.pbData);
    return result.toBase64();
}

QByteArray RemoteComputerStore::decrypt(const QByteArray& cipher) {
    if (cipher.isEmpty())
        return QByteArray();
    const QByteArray raw = QByteArray::fromBase64(cipher);
    DATA_BLOB in, out;
    in.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(raw.constData()));
    in.cbData = static_cast<DWORD>(raw.size());
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, 0, &out))
        return QByteArray();
    QByteArray result(reinterpret_cast<char*>(out.pbData), static_cast<int>(out.cbData));
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return result;
}

QVector<RemoteComputerInfo> RemoteComputerStore::load() {
    QVector<RemoteComputerInfo> list;
    QFile f(filePath());
    if (!f.open(QIODevice::ReadOnly))
        return list;

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError) {
        qWarning() << "remote_computers.json 解析失败:" << err.errorString();
        return list;
    }
    QJsonArray arr;
    if (doc.isArray()) {
        arr = doc.array();
    }
    else if (doc.isObject()) {
        arr.append(doc.object());   // 兼容单台电脑被写成对象的情况
    }
    else {
        return list;
    }

    for (const QJsonValue v : arr) {
        const QJsonObject o = v.toObject();
        RemoteComputerInfo c;
        c.name = o.value(QStringLiteral("name")).toString();
        c.host = o.value(QStringLiteral("host")).toString();
        c.mac = o.value(QStringLiteral("mac")).toString();
        c.user = o.value(QStringLiteral("user")).toString();
        c.wolPort = o.value(QStringLiteral("wolPort")).toInt(9);
        c.password = QString::fromUtf8(decrypt(o.value(QStringLiteral("pwd")).toString().toLatin1()));
        c.channel = o.value(QStringLiteral("channel")).toString(QStringLiteral("ssh"));
        c.sshPort = o.value(QStringLiteral("sshPort")).toInt(22);
        c.sshKeyPath = o.value(QStringLiteral("sshKeyPath")).toString();
        if (c.isValid())
            list.append(c);
    }
    return list;
}

bool RemoteComputerStore::save(const QVector<RemoteComputerInfo>& computers) {
    QJsonArray arr;
    for (const RemoteComputerInfo& c : computers) {
        QJsonObject o;
        o.insert(QStringLiteral("name"), c.name);
        o.insert(QStringLiteral("host"), c.host);
        o.insert(QStringLiteral("mac"), c.mac);
        o.insert(QStringLiteral("user"), c.user);
        o.insert(QStringLiteral("pwd"), QString::fromLatin1(encrypt(c.password.toUtf8())));
        o.insert(QStringLiteral("wolPort"), c.wolPort);
        o.insert(QStringLiteral("channel"), c.channel);
        o.insert(QStringLiteral("sshPort"), c.sshPort);
        o.insert(QStringLiteral("sshKeyPath"), c.sshKeyPath);
        arr.append(o);
    }

    QDir().mkpath(QFileInfo(filePath()).absolutePath());
    QFile f(filePath());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        qWarning() << "无法写入" << filePath();
        return false;
    }
    f.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    return true;
}

int RemoteComputerStore::indexOf(const QVector<RemoteComputerInfo>& list, const QString& nameOrHost) {
    for (int i = 0; i < list.size(); ++i) {
        if (list.at(i).name.compare(nameOrHost, Qt::CaseInsensitive) == 0
            || list.at(i).host.compare(nameOrHost, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    return -1;
}
