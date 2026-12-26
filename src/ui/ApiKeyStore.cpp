#include "ApiKeyStore.h"

#include "AppSettings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSaveFile>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <wincred.h>
#endif

namespace apikey {

namespace {

bool g_inMemory = false;
QHash<QString, QString> &memory()
{
    static QHash<QString, QString> keys;
    return keys;
}

#ifdef _WIN32
std::wstring targetOf(const QString &service)
{
    return (QStringLiteral("orbis-reframe/") + service).toStdWString();
}
#else
QString fileOf(const QString &service)
{
    return QFileInfo(appSettings().fileName()).absolutePath() + QLatin1Char('/') + service +
           QStringLiteral(".key");
}
#endif

} // namespace

void keepInMemory() { g_inMemory = true; }

QString read(const QString &service)
{
    if (g_inMemory)
        return memory().value(service);
#ifdef _WIN32
    PCREDENTIALW found = nullptr;
    if (!CredReadW(targetOf(service).c_str(), CRED_TYPE_GENERIC, 0, &found))
        return {};
    const QString key = QString::fromUtf8(reinterpret_cast<const char *>(found->CredentialBlob),
                                          static_cast<qsizetype>(found->CredentialBlobSize));
    CredFree(found);
    return key;
#else
    QFile f(fileOf(service));
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString();
#endif
}

bool save(const QString &service, const QString &key)
{
    if (g_inMemory) {
        memory().insert(service, key);
        return true;
    }
    QByteArray bytes = key.toUtf8();
#ifdef _WIN32
    std::wstring target = targetOf(service);
    std::wstring user = L"orbis-reframe";
    CREDENTIALW c{};
    c.Type = CRED_TYPE_GENERIC;
    c.TargetName = target.data();
    c.UserName = user.data();
    c.CredentialBlob = reinterpret_cast<LPBYTE>(bytes.data());
    c.CredentialBlobSize = DWORD(bytes.size());
    c.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteW(&c, 0) != 0;
#else
    const QString file = fileOf(service);
    QDir().mkpath(QFileInfo(file).absolutePath());
    QSaveFile f(file);
    return f.open(QIODevice::WriteOnly) &&
           f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) &&
           f.write(bytes) == bytes.size() && f.commit();
#endif
}

void remove(const QString &service)
{
    if (g_inMemory) {
        memory().remove(service);
        return;
    }
#ifdef _WIN32
    CredDeleteW(targetOf(service).c_str(), CRED_TYPE_GENERIC, 0);
#else
    QFile::remove(fileOf(service));
#endif
}

} // namespace apikey
