#pragma once
#include <QString>
// Secret-tool is a client for the freedesktop Secret Service API, implemented by
// KDE Wallet/other desktop vaults. No token is persisted to AssetForge config/SQLite.
namespace CredentialStore {
    bool available();
    bool load(const QString &server, QString *secret, QString *error);
    bool save(const QString &server, const QString &secret, QString *error);
    bool remove(const QString &server, QString *error);
}
