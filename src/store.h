#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>

class Store {
public:
    explicit Store(QString path = {});
    ~Store();
    Store(const Store &) = delete;
    Store &operator=(const Store &) = delete;
    bool open(QString *error = nullptr);
    QString path() const { return path_; }
    QString lastError() const { return error_; }
    static QString defaultPath();
    static QString now();
    static QString id();
    QList<QJsonObject> assets(const QString &search = {}) const;
    QList<QJsonObject> activities(const QString &kind, const QString &search = {}) const;
    QJsonObject asset(const QString &id) const;
    QJsonObject activity(const QString &id) const;
    bool saveAsset(QJsonObject data);
    bool saveActivity(QJsonObject data);
    bool archiveAsset(const QString &id);
    bool archiveActivity(const QString &id);
    bool setIsolation(const QString &assetId, bool isolate, const QString &operatorName, const QString &reason);
    bool importCsv(const QString &file, int *imported, int *skipped);
    bool exportCsv(const QString &file) const;
    bool importLegacy(const QString &file, int *imported, QString *message);
    QJsonArray outbox() const;
    int pendingCount() const;
    bool uploadsHeld() const;
    bool canDiscard(const QJsonObject &entry, QString *reason) const;
    bool discardOutbox(const QJsonObject &entry, QString *backupPath);
    bool backupDatabase(const QString &label, QString *backupPath);
    bool releaseUploadHold(QString *backupPath);
    QString cursor() const;
    QString clientId() const;
    bool applyRemote(const QJsonObject &response, QString *summary, const QJsonObject &remainingEdit={});
    QStringList allAssetLabels() const;
    QStringList categoryOptions() const;
    QString nextAssetTag() const;
private:
    QString path_, connection_, error_;
    QSqlDatabase db_;
    bool execute(const QString &sql);
    bool enqueue(const QString &kind, const QString &recordId, const QString &operation, const QJsonObject &data);
    bool writeAsset(QJsonObject data, bool enqueueChange);
    bool writeActivity(QJsonObject data, bool enqueueChange);
    bool transaction();
    bool commit();
    QJsonObject fetchOne(const QString &table, const QString &id) const;
    QList<QJsonObject> fetchMany(const QString &sql, const QVariantList &params) const;
};
