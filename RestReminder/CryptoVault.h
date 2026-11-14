#ifndef CRYPTOVAULT_H
#define CRYPTOVAULT_H

#include <QObject>
#include <QByteArray>
#include <QString>
#include <QVector>
#include <QPair>
#include <mutex>

// 单条密码记录
struct VaultEntry {
    QString title;
    QString url;
    QString username;
    QString password;
    QString category;
    QString notes;
    QString totpSecret;                                  // base32 编码的 TOTP 共享密钥（可空）
    QVector<QPair<qint64, QString>> passwordHistory;    // (时间ms, 旧密码) 最近若干条
};

// 加密密码库（单例）
// 落盘格式: magic(4 "RRLV") + version(1) + salt(16) + nonce(12) + tag(16) + ciphertext
//   version=1: PBKDF2-HMAC-SHA256, 200000 次迭代（旧版，兼容读取）
//   version=2: Argon2id (t=3, m=64MB, p=1)，新版默认
// 加密算法: AES-256-GCM (Windows CNG / bcrypt.dll)
// 锁仓时立即清零内存中的密钥和所有明文条目
class CryptoVault : public QObject {
    Q_OBJECT
public:
    static CryptoVault& instance();

    bool vaultExists() const;
    bool isUnlocked() const;
    bool unlock(const QString& masterPassword);
    bool create(const QString& masterPassword);
    void lock();

    QVector<VaultEntry> entries() const;
    void setEntries(const QVector<VaultEntry>& entries);
    bool save();

    QString vaultFilePath() const;
    QString backupFilePath() const;
    QString defaultPath() const;

    // 切换 vault 文件位置；migrateExisting=true 时把旧文件复制到新位置
    // 若当前已解锁，会把内存中的数据立即保存到新位置
    bool setCustomPath(const QString& newPath, bool migrateExisting);

signals:
    void locked();

private:
    explicit CryptoVault(QObject* parent = nullptr);
    ~CryptoVault();
    CryptoVault(const CryptoVault&) = delete;
    CryptoVault& operator=(const CryptoVault&) = delete;

    bool deriveKeyPbkdf2(const QByteArray& pw, const QByteArray& salt, QByteArray& outKey);
    bool deriveKeyArgon2(const QByteArray& pw, const QByteArray& salt, QByteArray& outKey);
    bool encryptBuffer(const QByteArray& plaintext, QByteArray& outBlob);
    bool decryptBuffer(const QByteArray& blob, QByteArray& outPlaintext);
    void clearSensitive();
    bool writeBlobToDisk(const QByteArray& blob);

    static constexpr int kSaltLen = 16;
    static constexpr int kNonceLen = 12;
    static constexpr int kTagLen = 16;
    static constexpr int kKeyLen = 32;   // AES-256
    static constexpr int kPbkdf2Iterations = 200000;
    static constexpr quint8 kVersionPbkdf2 = 1;
    static constexpr quint8 kVersionArgon2 = 2;

    mutable std::mutex mtx_;
    QByteArray key_;
    QByteArray salt_;
    quint8 version_ = kVersionArgon2;
    QVector<VaultEntry> entries_;
    QString filePath_;
    QString backupPath_;
};

#endif // CRYPTOVAULT_H
