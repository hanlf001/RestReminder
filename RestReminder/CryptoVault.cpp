#include "CryptoVault.h"
#include "UiKit.h"

#include <windows.h>
#include <bcrypt.h>

#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonParseError>
#include <QDateTime>
#include <QSettings>

#include <cstring>

extern "C" {
#include <argon2.h>
}

#ifndef STATUS_SUCCESS
#define STATUS_SUCCESS ((NTSTATUS)0x00000000L)
#endif

static void SecureZero(void* p, size_t n) {
    if (p && n) ::SecureZeroMemory(p, n);
}

// QSettings 里存着自定义密码库路径，但它可能被卸载程序或系统还原清掉。
// 这里额外存一份纯文本指针做兜底：只要文件还在，就还能找回原来的库。
static QString vaultPointerPath() {
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(dir).filePath(QStringLiteral("vault_path.txt"));
}

static void writeVaultPointer(const QString& path) {
    QFile f(vaultPointerPath());
    if (f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        f.write(path.toUtf8());
        f.write("\n");
        f.close();
    }
}

CryptoVault& CryptoVault::instance() {
    static CryptoVault inst;
    return inst;
}

CryptoVault::CryptoVault(QObject* parent) : QObject(parent) {
    // 先算默认路径
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    QString def = QDir(dir).filePath(QStringLiteral("vault.dat"));

    // 读用户自定义路径
    QSettings s(AppSettings::org(), AppSettings::app());
    QString custom = s.value("vaultPath").toString();
    if (custom.isEmpty()) {
        // 设置丢了就退回指针文件，且目标必须真实存在
        QFile pf(vaultPointerPath());
        if (pf.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString p = QString::fromUtf8(pf.readAll()).trimmed();
            pf.close();
            if (!p.isEmpty() && QFile::exists(p))
                custom = p;
        }
    }
    if (!custom.isEmpty()) {
        QDir().mkpath(QFileInfo(custom).absolutePath());
        filePath_ = custom;
        // 老用户升级上来时补写指针文件
        writeVaultPointer(filePath_);
    } else {
        filePath_ = def;
    }
    backupPath_ = QFileInfo(filePath_).dir().filePath(QStringLiteral("vault.dat.bak"));
}

QString CryptoVault::defaultPath() const {
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(dir).filePath(QStringLiteral("vault.dat"));
}

bool CryptoVault::setCustomPath(const QString& newPath, bool migrateExisting) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (newPath == filePath_) return true;

    QFileInfo fi(newPath);
    QDir().mkpath(fi.absolutePath());

    // 如果要求迁移，且旧文件存在，先复制过去
    if (migrateExisting && QFile::exists(filePath_) && !QFile::exists(newPath)) {
        QFile::copy(filePath_, newPath);
    }

    // 更新成员
    QString oldPath = filePath_;
    filePath_ = newPath;
    backupPath_ = fi.dir().filePath(QStringLiteral("vault.dat.bak"));

    // 持久化到配置
    QSettings s(AppSettings::org(), AppSettings::app());
    s.setValue("vaultPath", newPath);
    writeVaultPointer(newPath);

    // 如果当前已解锁，把内存数据立即写到新位置
    if (!key_.isEmpty()) {
        // encryptBuffer 用的是当前 key_/salt_/version_，没问题
        QJsonArray arr;
        for (const auto& e : entries_) {
            QJsonObject o;
            o[QStringLiteral("title")] = e.title;
            o[QStringLiteral("url")] = e.url;
            o[QStringLiteral("username")] = e.username;
            o[QStringLiteral("password")] = e.password;
            o[QStringLiteral("category")] = e.category;
            o[QStringLiteral("notes")] = e.notes;
            o[QStringLiteral("totpSecret")] = e.totpSecret;
            QJsonArray ha;
            for (const auto& h : e.passwordHistory) {
                QJsonObject ho;
                ho[QStringLiteral("t")] = static_cast<double>(h.first);
                ho[QStringLiteral("p")] = h.second;
                ha.append(ho);
            }
            o[QStringLiteral("history")] = ha;
            arr.append(o);
        }
        QByteArray plain = QJsonDocument(arr).toJson(QJsonDocument::Compact);
        QByteArray blob;
        bool ok = encryptBuffer(plain, blob);
        SecureZero(plain.data(), static_cast<size_t>(plain.size()));
        if (ok) {
            QFile f(filePath_);
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                f.write(blob);
                f.close();
            }
        }
    }
    return true;
}

CryptoVault::~CryptoVault() {
    clearSensitive();
}

void CryptoVault::clearSensitive() {
    if (!key_.isEmpty()) {
        SecureZero(key_.data(), static_cast<size_t>(key_.size()));
        key_.clear();
    }
    if (!salt_.isEmpty()) {
        SecureZero(salt_.data(), static_cast<size_t>(salt_.size()));
        salt_.clear();
    }
    for (auto& e : entries_) {
        auto wipe = [](QString& s) {
            if (!s.isEmpty()) {
                SecureZero(s.data(), static_cast<size_t>(s.size() * sizeof(QChar)));
                s.clear();
            }
        };
        wipe(e.title);
        wipe(e.url);
        wipe(e.username);
        wipe(e.password);
        wipe(e.category);
        wipe(e.notes);
        wipe(e.totpSecret);
        for (auto& h : e.passwordHistory) {
            wipe(h.second);
        }
        e.passwordHistory.clear();
    }
    entries_.clear();
}

bool CryptoVault::vaultExists() const {
    return QFile::exists(filePath_);
}

bool CryptoVault::isUnlocked() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return !key_.isEmpty();
}

QString CryptoVault::vaultFilePath() const { return filePath_; }
QString CryptoVault::backupFilePath() const { return backupPath_; }

// ---- 密钥派生 ----

bool CryptoVault::deriveKeyPbkdf2(const QByteArray& pw, const QByteArray& salt, QByteArray& outKey) {
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    NTSTATUS st = BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    if (st != STATUS_SUCCESS) return false;

    outKey.fill('\0', kKeyLen);
    st = BCryptDeriveKeyPBKDF2(
        hAlg,
        reinterpret_cast<PUCHAR>(const_cast<char*>(pw.constData())),
        static_cast<ULONG>(pw.size()),
        reinterpret_cast<PUCHAR>(const_cast<char*>(salt.constData())),
        static_cast<ULONG>(salt.size()),
        kPbkdf2Iterations,
        reinterpret_cast<PUCHAR>(outKey.data()),
        kKeyLen,
        0);
    BCryptCloseAlgorithmProvider(hAlg, 0);
    return st == STATUS_SUCCESS;
}

bool CryptoVault::deriveKeyArgon2(const QByteArray& pw, const QByteArray& salt, QByteArray& outKey) {
    outKey.fill('\0', kKeyLen);
    // Argon2id: t=3 次迭代, 64 MB 内存, 1 线程
    int rc = argon2id_hash_raw(
        3, 65536, 1,
        pw.constData(), static_cast<size_t>(pw.size()),
        salt.constData(), static_cast<size_t>(salt.size()),
        outKey.data(), static_cast<size_t>(kKeyLen));
    return rc == ARGON2_OK;
}

// ---- AES-256-GCM 加解密 ----

bool CryptoVault::encryptBuffer(const QByteArray& plaintext, QByteArray& outBlob) {
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_KEY_HANDLE hKey = nullptr;
    bool ok = false;

    do {
        if (key_.size() != kKeyLen || salt_.size() != kSaltLen) break;

        NTSTATUS st = BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_AES_ALGORITHM, nullptr, 0);
        if (st != STATUS_SUCCESS) break;

        st = BCryptSetProperty(hAlg, BCRYPT_CHAINING_MODE,
            reinterpret_cast<PUCHAR>(const_cast<LPWSTR>(BCRYPT_CHAIN_MODE_GCM)),
            sizeof(BCRYPT_CHAIN_MODE_GCM), 0);
        if (st != STATUS_SUCCESS) break;

        QByteArray nonce(kNonceLen, '\0');
        BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(nonce.data()), kNonceLen,
            BCRYPT_USE_SYSTEM_PREFERRED_RNG);

        st = BCryptGenerateSymmetricKey(hAlg, &hKey, nullptr, 0,
            reinterpret_cast<PUCHAR>(const_cast<char*>(key_.constData())), kKeyLen, 0);
        if (st != STATUS_SUCCESS) break;

        QByteArray tag(kTagLen, '\0');
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO authInfo;
        BCRYPT_INIT_AUTH_MODE_INFO(authInfo);
        authInfo.pbNonce = reinterpret_cast<PUCHAR>(nonce.data());
        authInfo.cbNonce = kNonceLen;
        authInfo.pbTag = reinterpret_cast<PUCHAR>(tag.data());
        authInfo.cbTag = kTagLen;

        ULONG cbCipher = 0;
        st = BCryptEncrypt(hKey,
            reinterpret_cast<PUCHAR>(const_cast<char*>(plaintext.constData())),
            static_cast<ULONG>(plaintext.size()),
            &authInfo, nullptr, 0, nullptr, 0, &cbCipher, 0);
        if (st != STATUS_SUCCESS) break;

        QByteArray cipher(static_cast<int>(cbCipher), '\0');
        st = BCryptEncrypt(hKey,
            reinterpret_cast<PUCHAR>(const_cast<char*>(plaintext.constData())),
            static_cast<ULONG>(plaintext.size()),
            &authInfo, nullptr, 0,
            reinterpret_cast<PUCHAR>(cipher.data()), cbCipher, &cbCipher, 0);
        if (st != STATUS_SUCCESS) break;
        cipher.resize(static_cast<int>(cbCipher));

        outBlob.clear();
        outBlob.append("RRLV", 4);
        outBlob.append(static_cast<char>(version_));
        outBlob.append(salt_);
        outBlob.append(nonce);
        outBlob.append(tag);
        outBlob.append(cipher);
        ok = true;
    } while (0);

    if (hKey) BCryptDestroyKey(hKey);
    if (hAlg) BCryptCloseAlgorithmProvider(hAlg, 0);
    return ok;
}

bool CryptoVault::decryptBuffer(const QByteArray& blob, QByteArray& outPlaintext) {
    if (blob.size() < 5 + kSaltLen + kNonceLen + kTagLen) return false;
    if (blob.mid(0, 4) != "RRLV") return false;

    int off = 5;
    QByteArray salt = blob.mid(off, kSaltLen); off += kSaltLen;
    QByteArray nonce = blob.mid(off, kNonceLen); off += kNonceLen;
    QByteArray tag = blob.mid(off, kTagLen); off += kTagLen;
    QByteArray cipher = blob.mid(off);

    if (salt != salt_) return false;

    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_KEY_HANDLE hKey = nullptr;
    bool ok = false;

    do {
        NTSTATUS st = BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_AES_ALGORITHM, nullptr, 0);
        if (st != STATUS_SUCCESS) break;

        st = BCryptSetProperty(hAlg, BCRYPT_CHAINING_MODE,
            reinterpret_cast<PUCHAR>(const_cast<LPWSTR>(BCRYPT_CHAIN_MODE_GCM)),
            sizeof(BCRYPT_CHAIN_MODE_GCM), 0);
        if (st != STATUS_SUCCESS) break;

        if (key_.size() != kKeyLen) break;
        st = BCryptGenerateSymmetricKey(hAlg, &hKey, nullptr, 0,
            reinterpret_cast<PUCHAR>(const_cast<char*>(key_.constData())), kKeyLen, 0);
        if (st != STATUS_SUCCESS) break;

        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO authInfo;
        BCRYPT_INIT_AUTH_MODE_INFO(authInfo);
        authInfo.pbNonce = reinterpret_cast<PUCHAR>(const_cast<char*>(nonce.constData()));
        authInfo.cbNonce = kNonceLen;
        authInfo.pbTag = reinterpret_cast<PUCHAR>(const_cast<char*>(tag.constData()));
        authInfo.cbTag = kTagLen;

        ULONG cbPlain = 0;
        st = BCryptDecrypt(hKey,
            reinterpret_cast<PUCHAR>(const_cast<char*>(cipher.constData())),
            static_cast<ULONG>(cipher.size()),
            &authInfo, nullptr, 0, nullptr, 0, &cbPlain, 0);
        if (st != STATUS_SUCCESS) break;

        outPlaintext.resize(static_cast<int>(cbPlain));
        st = BCryptDecrypt(hKey,
            reinterpret_cast<PUCHAR>(const_cast<char*>(cipher.constData())),
            static_cast<ULONG>(cipher.size()),
            &authInfo, nullptr, 0,
            reinterpret_cast<PUCHAR>(outPlaintext.data()), cbPlain, &cbPlain, 0);
        if (st != STATUS_SUCCESS) break;
        outPlaintext.resize(static_cast<int>(cbPlain));
        ok = true;
    } while (0);

    if (hKey) BCryptDestroyKey(hKey);
    if (hAlg) BCryptCloseAlgorithmProvider(hAlg, 0);
    return ok;
}

// 写盘前自动把旧文件备份成 .bak
bool CryptoVault::writeBlobToDisk(const QByteArray& blob) {
    // 备份旧文件
    if (QFile::exists(filePath_)) {
        QFile::remove(backupPath_);
        QFile::copy(filePath_, backupPath_);
    }
    QFile f(filePath_);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    qint64 n = f.write(blob);
    f.close();
    return n == blob.size();
}

// ---- 对外接口 ----

bool CryptoVault::create(const QString& masterPassword) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (QFile::exists(filePath_)) return false;

    QByteArray pw = masterPassword.toUtf8();
    QByteArray newSalt(kSaltLen, '\0');
    BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(newSalt.data()), kSaltLen,
        BCRYPT_USE_SYSTEM_PREFERRED_RNG);

    QByteArray newKey;
    if (!deriveKeyArgon2(pw, newSalt, newKey)) {
        SecureZero(pw.data(), static_cast<size_t>(pw.size()));
        return false;
    }
    SecureZero(pw.data(), static_cast<size_t>(pw.size()));

    key_ = newKey;
    salt_ = newSalt;
    version_ = kVersionArgon2;
    entries_.clear();

    QJsonArray arr;
    QByteArray plain = QJsonDocument(arr).toJson(QJsonDocument::Compact);

    QByteArray blob;
    bool ok = encryptBuffer(plain, blob);
    SecureZero(plain.data(), static_cast<size_t>(plain.size()));
    SecureZero(newKey.data(), static_cast<size_t>(newKey.size()));
    SecureZero(newSalt.data(), static_cast<size_t>(newSalt.size()));

    if (!ok) { clearSensitive(); return false; }
    if (!writeBlobToDisk(blob)) { clearSensitive(); return false; }
    return true;
}

bool CryptoVault::unlock(const QString& masterPassword) {
    std::lock_guard<std::mutex> lk(mtx_);

    QFile f(filePath_);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QByteArray blob = f.readAll();
    f.close();

    if (blob.size() < 5 + kSaltLen + kNonceLen + kTagLen) return false;
    if (blob.mid(0, 4) != "RRLV") return false;

    quint8 fileVersion = static_cast<quint8>(blob[4]);
    if (fileVersion != kVersionPbkdf2 && fileVersion != kVersionArgon2) return false;

    int off = 5;
    QByteArray trySalt = blob.mid(off, kSaltLen);

    QByteArray pw = masterPassword.toUtf8();
    QByteArray tryKey;
    bool derived = (fileVersion == kVersionArgon2)
        ? deriveKeyArgon2(pw, trySalt, tryKey)
        : deriveKeyPbkdf2(pw, trySalt, tryKey);
    if (!derived) {
        SecureZero(pw.data(), static_cast<size_t>(pw.size()));
        return false;
    }

    QByteArray oldKey = key_;
    QByteArray oldSalt = salt_;
    QVector<VaultEntry> oldEntries = entries_;
    quint8 oldVer = version_;

    key_ = tryKey;
    salt_ = trySalt;
    version_ = fileVersion;
    entries_.clear();

    QByteArray plain;
    bool ok = decryptBuffer(blob, plain);
    if (!ok) goto fail;

    {
        QJsonParseError perr;
        QJsonDocument doc = QJsonDocument::fromJson(plain, &perr);
        SecureZero(plain.data(), static_cast<size_t>(plain.size()));
        if (perr.error != QJsonParseError::NoError || !doc.isArray()) goto fail;

        entries_.clear();
        const QJsonArray arr = doc.array();
        for (const auto& v : arr) {
            QJsonObject o = v.toObject();
            VaultEntry e;
            e.title = o.value(QStringLiteral("title")).toString();
            e.url = o.value(QStringLiteral("url")).toString();
            e.username = o.value(QStringLiteral("username")).toString();
            e.password = o.value(QStringLiteral("password")).toString();
            e.category = o.value(QStringLiteral("category")).toString();
            e.notes = o.value(QStringLiteral("notes")).toString();
            e.totpSecret = o.value(QStringLiteral("totpSecret")).toString();
            // 密码历史
            QJsonArray hist = o.value(QStringLiteral("history")).toArray();
            for (const auto& hv : hist) {
                QJsonObject ho = hv.toObject();
                e.passwordHistory.append({
                    static_cast<qint64>(ho.value(QStringLiteral("t")).toDouble()),
                    ho.value(QStringLiteral("p")).toString()
                });
            }
            entries_.append(e);
        }
    }

    // 成功：清旧
    if (!oldKey.isEmpty()) { SecureZero(oldKey.data(), static_cast<size_t>(oldKey.size())); oldKey.clear(); }
    if (!oldSalt.isEmpty()) { SecureZero(oldSalt.data(), static_cast<size_t>(oldSalt.size())); oldSalt.clear(); }

    // 平滑升级：旧版 v1 (PBKDF2) 自动用 Argon2 重派生密钥并保存为 v2
    if (fileVersion == kVersionPbkdf2) {
        QByteArray upgradedKey;
        if (deriveKeyArgon2(pw, trySalt, upgradedKey)) {
            SecureZero(key_.data(), static_cast<size_t>(key_.size()));
            key_ = upgradedKey;
            version_ = kVersionArgon2;
            // 重新序列化并写盘
            QJsonArray arr;
            for (const auto& e : entries_) {
                QJsonObject o;
                o[QStringLiteral("title")] = e.title;
                o[QStringLiteral("url")] = e.url;
                o[QStringLiteral("username")] = e.username;
                o[QStringLiteral("password")] = e.password;
                o[QStringLiteral("category")] = e.category;
                o[QStringLiteral("notes")] = e.notes;
                o[QStringLiteral("totpSecret")] = e.totpSecret;
                QJsonArray ha;
                for (const auto& h : e.passwordHistory) {
                    QJsonObject ho;
                    ho[QStringLiteral("t")] = static_cast<double>(h.first);
                    ho[QStringLiteral("p")] = h.second;
                    ha.append(ho);
                }
                o[QStringLiteral("history")] = ha;
                arr.append(o);
            }
            QByteArray plain2 = QJsonDocument(arr).toJson(QJsonDocument::Compact);
            QByteArray newBlob;
            if (encryptBuffer(plain2, newBlob)) {
                writeBlobToDisk(newBlob);
            }
            SecureZero(plain2.data(), static_cast<size_t>(plain2.size()));
            SecureZero(upgradedKey.data(), static_cast<size_t>(upgradedKey.size()));
        }
    }
    SecureZero(pw.data(), static_cast<size_t>(pw.size()));
    return true;

fail:
    SecureZero(tryKey.data(), static_cast<size_t>(tryKey.size()));
    SecureZero(trySalt.data(), static_cast<size_t>(trySalt.size()));
    SecureZero(pw.data(), static_cast<size_t>(pw.size()));
    key_ = oldKey;
    salt_ = oldSalt;
    entries_ = oldEntries;
    version_ = oldVer;
    return false;
}

void CryptoVault::lock() {
    {
        std::lock_guard<std::mutex> lk(mtx_);
        clearSensitive();
    }
    emit locked();
}

QVector<VaultEntry> CryptoVault::entries() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return entries_;
}

void CryptoVault::setEntries(const QVector<VaultEntry>& entries) {
    std::lock_guard<std::mutex> lk(mtx_);
    entries_ = entries;
}

bool CryptoVault::save() {
    std::lock_guard<std::mutex> lk(mtx_);
    if (key_.isEmpty() || salt_.isEmpty()) return false;

    QJsonArray arr;
    for (const auto& e : entries_) {
        QJsonObject o;
        o[QStringLiteral("title")] = e.title;
        o[QStringLiteral("url")] = e.url;
        o[QStringLiteral("username")] = e.username;
        o[QStringLiteral("password")] = e.password;
        o[QStringLiteral("category")] = e.category;
        o[QStringLiteral("notes")] = e.notes;
        o[QStringLiteral("totpSecret")] = e.totpSecret;
        QJsonArray ha;
        for (const auto& h : e.passwordHistory) {
            QJsonObject ho;
            ho[QStringLiteral("t")] = static_cast<double>(h.first);
            ho[QStringLiteral("p")] = h.second;
            ha.append(ho);
        }
        o[QStringLiteral("history")] = ha;
        arr.append(o);
    }
    QByteArray plain = QJsonDocument(arr).toJson(QJsonDocument::Compact);

    QByteArray blob;
    bool ok = encryptBuffer(plain, blob);
    SecureZero(plain.data(), static_cast<size_t>(plain.size()));
    if (!ok) return false;

    return writeBlobToDisk(blob);
}

#include "UiKit.h"