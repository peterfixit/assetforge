#include "store.h"
#include <QDateTime>
#include <QDate>
#include <utility>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <limits>
#include <QSaveFile>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTextStream>
#include <QUuid>

namespace {
const QStringList assetFields = {"id","asset_tag","name","category","manufacturer","model","serial","location","assigned_to","status","notes","service_due","registration","description","purchase_date","purchase_invoice","purchase_invoice_name","website_url","created_utc","updated_utc","deleted_utc","server_rev"};
const QStringList activityFields = {"id","kind","asset_id","title","status","severity","summary","when_date","details","created_utc","updated_utc","deleted_utc","server_rev"};
QString csvCell(QString v) {
    if (v.contains('"') || v.contains(',') || v.contains('\n') || v.contains('\r')) {
        v.replace('"', "\"\""); return '"' + v + '"';
    }
    return v;
}
// RFC 4180-style streaming parser: supports escaped quotes and embedded newlines.
QList<QStringList> parseCsv(const QString &content, QString *error) {
    QList<QStringList> rows; QStringList cells; QString cell;
    bool quoted = false, afterQuote = false, atCellStart = true;
    for (int i = 0; i < content.size(); ++i) {
        QChar c = content[i];
        if (quoted) {
            if (c == '"') {
                if (i + 1 < content.size() && content[i+1] == '"') { cell += '"'; ++i; }
                else { quoted = false; afterQuote = true; }
            } else cell += c;
        } else if (c == ',' || c == '\n' || c == '\r') {
            cells.append(cell); cell.clear(); afterQuote = false; atCellStart = true;
            if (c != ',') { if (c == '\r' && i+1 < content.size() && content[i+1]=='\n') ++i; rows.append(cells); cells.clear(); }
        } else if (c == '"' && atCellStart) { quoted = true; atCellStart = false; }
        else if (afterQuote && !c.isSpace()) { *error = "Invalid CSV: characters after a closing quote"; return {}; }
        else if (!afterQuote) { cell += c; atCellStart = false; }
    }
    if (quoted) { *error = "Invalid CSV: unterminated quoted field"; return {}; }
    if (!atCellStart || !cells.isEmpty() || !cell.isEmpty()) { cells.append(cell); rows.append(cells); }
    return rows;
}
QJsonObject resultObject(const QSqlQuery &q) {
    QJsonObject obj;
    QSqlRecord record = q.record();
    for (int col=0; col<record.count(); ++col)
        obj.insert(record.fieldName(col), q.value(col).toString());
    return obj;
}
}

Store::Store(QString path) : path_(path.isEmpty() ? defaultPath() : std::move(path)), connection_("assetforge-"+QUuid::createUuid().toString(QUuid::WithoutBraces)) { }
Store::~Store() {
    if (db_.isValid()) { db_.close(); db_ = QSqlDatabase(); }
    QSqlDatabase::removeDatabase(connection_);
}
QString Store::defaultPath() { return QDir::homePath() + "/.local/share/assetforge-next/assets.sqlite"; }
QString Store::now() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs); }
QString Store::id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

bool Store::execute(const QString &sql) {
    QSqlQuery q(db_); if (q.exec(sql)) return true;
    error_ = q.lastError().text(); return false;
}
bool Store::transaction() { if (db_.transaction()) return true; error_=db_.lastError().text(); return false; }
bool Store::commit() { if (db_.commit()) return true; error_=db_.lastError().text(); return false; }
bool Store::open(QString *error) {
    if (!QDir().mkpath(QFileInfo(path_).absolutePath())) { error_ = "Cannot create database directory"; if(error) *error=error_; return false; }
    db_ = QSqlDatabase::addDatabase("QSQLITE", connection_);
    db_.setDatabaseName(path_);
    if (!db_.open()) { error_ = db_.lastError().text(); if(error) *error=error_; return false; }
    QStringList sql = {
        "PRAGMA foreign_keys=ON",
        "PRAGMA busy_timeout=5000",
        "PRAGMA journal_mode=WAL",
        "CREATE TABLE IF NOT EXISTS assets (id TEXT PRIMARY KEY,asset_tag TEXT NOT NULL COLLATE NOCASE UNIQUE,name TEXT NOT NULL,category TEXT NOT NULL DEFAULT '',manufacturer TEXT NOT NULL DEFAULT '',model TEXT NOT NULL DEFAULT '',serial TEXT NOT NULL DEFAULT '',location TEXT NOT NULL DEFAULT '',assigned_to TEXT NOT NULL DEFAULT '',status TEXT NOT NULL DEFAULT 'Available',notes TEXT NOT NULL DEFAULT '',service_due TEXT NOT NULL DEFAULT '',registration TEXT NOT NULL DEFAULT '',description TEXT NOT NULL DEFAULT '',purchase_date TEXT NOT NULL DEFAULT '',purchase_invoice TEXT NOT NULL DEFAULT '',purchase_invoice_name TEXT NOT NULL DEFAULT '',website_url TEXT NOT NULL DEFAULT '',created_utc TEXT NOT NULL,updated_utc TEXT NOT NULL,deleted_utc TEXT NOT NULL DEFAULT '',server_rev TEXT NOT NULL DEFAULT '')",
        "CREATE TABLE IF NOT EXISTS activities (id TEXT PRIMARY KEY,kind TEXT NOT NULL,asset_id TEXT NOT NULL REFERENCES assets(id),title TEXT NOT NULL,status TEXT NOT NULL DEFAULT 'Open',severity TEXT NOT NULL DEFAULT '',summary TEXT NOT NULL DEFAULT '',when_date TEXT NOT NULL DEFAULT '',details TEXT NOT NULL DEFAULT '',created_utc TEXT NOT NULL,updated_utc TEXT NOT NULL,deleted_utc TEXT NOT NULL DEFAULT '',server_rev TEXT NOT NULL DEFAULT '')",
        "CREATE INDEX IF NOT EXISTS idx_activity_kind_asset ON activities(kind,asset_id)",
        "CREATE INDEX IF NOT EXISTS idx_assets_updated ON assets(updated_utc)",
        "CREATE TABLE IF NOT EXISTS outbox (id TEXT PRIMARY KEY,kind TEXT NOT NULL,record_id TEXT NOT NULL,operation TEXT NOT NULL,data_json TEXT NOT NULL,created_utc TEXT NOT NULL)",
        "CREATE TABLE IF NOT EXISTS metadata(key TEXT PRIMARY KEY,value TEXT NOT NULL)"
    };
    for (const auto &s:sql) if (!execute(s)) { if(error) *error=error_; return false; }
    // Additive migration: preserve every record from AssetForge 0.4.0.
    const QStringList additional={"registration","description","purchase_date","purchase_invoice","purchase_invoice_name","website_url"};
    QSet<QString> columns;
    QSqlQuery schema(db_);
    if (!schema.exec("PRAGMA table_info(assets)")) {error_=schema.lastError().text();if(error)*error=error_;return false;}
    while(schema.next()) columns.insert(schema.value(1).toString());
    for (const auto &field:additional) {
        if (!columns.contains(field) && !execute("ALTER TABLE assets ADD COLUMN "+field+" TEXT NOT NULL DEFAULT ''")) {
            if(error)*error=error_;return false;
        }
    }
    QSqlQuery q(db_);
    q.prepare("INSERT OR IGNORE INTO metadata(key,value) VALUES('client_id',?)");
    q.addBindValue(id()); if (!q.exec()) { error_=q.lastError().text(); if(error) *error=error_; return false; }
    // An upgrade with an existing outbox starts with downloads only. Never
    // convert, delete or auto-post the legacy queue during first launch.
    if (!execute("INSERT OR IGNORE INTO metadata(key,value) SELECT 'upload_review',CASE WHEN EXISTS(SELECT 1 FROM outbox) THEN 'held' ELSE 'ready' END")) {
        if(error)*error=error_;
        return false;
    }
    return true;
}
QList<QJsonObject> Store::fetchMany(const QString &sql, const QVariantList &params) const {
    QList<QJsonObject> result; QSqlQuery q(db_); q.prepare(sql);
    for (const auto &p:params) q.addBindValue(p);
    if (!q.exec()) return result;
    while(q.next()) result.append(resultObject(q));
    return result;
}
QJsonObject Store::fetchOne(const QString &table, const QString &identifier) const {
    // table is a fixed, internal string: never sourced from user input.
    auto items=fetchMany("SELECT * FROM " + table + " WHERE id=? LIMIT 1", {identifier});
    return items.isEmpty()?QJsonObject():items.first();
}
QJsonObject Store::asset(const QString &identifier) const { return fetchOne("assets",identifier); }
QJsonObject Store::activity(const QString &identifier) const { return fetchOne("activities",identifier); }
QList<QJsonObject> Store::assets(const QString &search) const {
    const QString like="%"+search+"%";
    return fetchMany("SELECT * FROM assets WHERE deleted_utc='' AND (asset_tag LIKE ? OR name LIKE ? OR serial LIKE ? OR location LIKE ? OR assigned_to LIKE ?) ORDER BY asset_tag COLLATE NOCASE",{like,like,like,like,like});
}
QList<QJsonObject> Store::activities(const QString &kind, const QString &search) const {
    const QString like="%"+search+"%";
    return fetchMany("SELECT a.* FROM activities a LEFT JOIN assets s ON s.id=a.asset_id WHERE a.deleted_utc='' AND a.kind=? AND (a.title LIKE ? OR a.summary LIKE ? OR a.details LIKE ? OR s.asset_tag LIKE ?) ORDER BY a.created_utc DESC",{kind,like,like,like,like});
}
bool Store::enqueue(const QString &kind,const QString &recordId,const QString &operation,const QJsonObject &data) {
    QSqlQuery q(db_); q.prepare("INSERT INTO outbox(id,kind,record_id,operation,data_json,created_utc) VALUES(?,?,?,?,?,?)");
    q.addBindValue(id()); q.addBindValue(kind); q.addBindValue(recordId); q.addBindValue(operation);
    q.addBindValue(QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact))); q.addBindValue(now());
    if(q.exec()) return true; error_=q.lastError().text(); return false;
}
bool Store::writeAsset(QJsonObject data, bool queued) {
    if (data.value("id").toString().isEmpty()) data["id"]=id();
    if (data.value("created_utc").toString().isEmpty()) data["created_utc"]=now();
    if (queued) data["updated_utc"]=now();
    if (data.value("status").toString().isEmpty()) data["status"]="Available";
    if (data.value("asset_tag").toString().trimmed().isEmpty() || data.value("name").toString().trimmed().isEmpty()) {error_="Asset tag and name are required";return false;}
    QStringList marks; for(int i=0;i<assetFields.size();++i) marks<<"?";
    QStringList updates; for (const auto &f:assetFields) if(f!="id" && f!="created_utc") updates<<f+"=excluded."+f;
    QSqlQuery q(db_);
    q.prepare("INSERT INTO assets("+assetFields.join(',')+") VALUES("+marks.join(',')+") ON CONFLICT(id) DO UPDATE SET "+updates.join(','));
    for(const auto &f:assetFields) q.addBindValue(data.value(f).toString(QStringLiteral("")));
    if(!q.exec()){error_=q.lastError().text();return false;}
    // Local invoice paths are private; the API sync protocol does not support binaries.
    QJsonObject remote=data;
    remote.remove("purchase_invoice");remote.remove("purchase_invoice_name");remote.remove("website_url");
    return !queued || enqueue("asset",data["id"].toString(),data.value("deleted_utc").toString().isEmpty()?"upsert":"delete",remote);
}
bool Store::writeActivity(QJsonObject data, bool queued) {
    if (data.value("id").toString().isEmpty()) data["id"]=id();
    if (data.value("created_utc").toString().isEmpty()) data["created_utc"]=now();
    if (queued) data["updated_utc"]=now();
    if (data.value("status").toString().isEmpty()) data["status"]="Open";
    if(data.value("title").toString().trimmed().isEmpty() || data.value("asset_id").toString().isEmpty() || data.value("kind").toString().isEmpty()){error_="Title, asset and type required";return false;}
    QStringList marks;for(int i=0;i<activityFields.size();++i) marks<<"?";
    QStringList updates;for (const auto &f:activityFields) if(f!="id" && f!="created_utc") updates<<f+"=excluded."+f;
    QSqlQuery q(db_);
    q.prepare("INSERT INTO activities("+activityFields.join(',')+") VALUES("+marks.join(',')+") ON CONFLICT(id) DO UPDATE SET "+updates.join(','));
    for(const auto &f:activityFields) q.addBindValue(data.value(f).toString(QStringLiteral("")));
    if(!q.exec()){error_=q.lastError().text();return false;}
    // Local attachment paths must never leave the computer without a dedicated upload workflow.
    return !queued || data.value("kind").toString()=="document" || enqueue(data["kind"].toString(),data["id"].toString(),data.value("deleted_utc").toString().isEmpty()?"upsert":"delete",data);
}
bool Store::saveAsset(QJsonObject data){
    QJsonObject previous=asset(data.value("id").toString());
    const QString oldState=previous.value("status").toString();
    const QString newState=data.value("status").toString("Available");
    if ((!previous.isEmpty() && oldState=="Isolated" && newState!="Isolated") ||
        (oldState!="Isolated" && newState=="Isolated")) {
        error_="Isolation changes require the recorded Isolate / Record release actions";
        return false;
    }
    if(!transaction())return false;bool ok=writeAsset(data,true);if(ok)ok=commit();if(!ok)db_.rollback();return ok;
}
bool Store::saveActivity(QJsonObject data){
    if(data.value("kind").toString()=="release") {error_="Isolation audit events are created only by recorded isolation and release actions";return false;}
    if(!transaction())return false;
    bool ok=writeActivity(data,true);
    // Critical fault automatically isolates a machine; never automatically release it.
    if(ok && data.value("kind").toString()=="fault" && data.value("severity").toString().compare("Critical",Qt::CaseInsensitive)==0 && data.value("deleted_utc").toString().isEmpty() && data.value("status").toString()!="Resolved" && data.value("status").toString()!="Closed") {
        QJsonObject a=asset(data.value("asset_id").toString());
        if(!a.isEmpty() && a.value("status").toString()!="Isolated") {a["status"]="Isolated";ok=writeAsset(a,true);}
    }
    if(ok)ok=commit();if(!ok)db_.rollback();return ok;
}
bool Store::archiveAsset(const QString &identifier){
    QSqlQuery q(db_);q.prepare("SELECT COUNT(*) FROM activities WHERE asset_id=? AND deleted_utc=''");q.addBindValue(identifier);
    if(!q.exec() || !q.next()){error_="Could not check linked records";return false;}
    if(q.value(0).toInt()>0){error_="Archive linked inspections, faults, orders, services and documents before archiving this asset";return false;}
    QJsonObject a=asset(identifier);if(a.isEmpty()){error_="Asset not found";return false;}
    a["deleted_utc"]=now();return saveAsset(a);
}
bool Store::archiveActivity(const QString &identifier){
    QJsonObject a=activity(identifier);if(a.isEmpty()){error_="Record not found";return false;}
    if(a.value("kind").toString()=="release"){error_="Isolation audit history cannot be archived";return false;}
    if(a.value("kind").toString()=="fault" && a.value("severity").toString()=="Critical" &&
        a.value("status").toString()!="Resolved" && a.value("status").toString()!="Closed"){
        error_="Resolve or close this critical fault before archiving it";return false;
    }
    a["deleted_utc"]=now();return saveActivity(a);
}
bool Store::setIsolation(const QString &assetId,bool isolate,const QString &operatorName,const QString &reason) {
    if(operatorName.trimmed().isEmpty() || reason.trimmed().isEmpty()){error_="Operator and reason required";return false;}
    QJsonObject a=asset(assetId);if(a.isEmpty()){error_="Asset not found";return false;}
    if(!isolate){
        if(a.value("status").toString()!="Isolated"){error_="Asset is not isolated";return false;}
        QSqlQuery q(db_); q.prepare("SELECT COUNT(*) FROM activities WHERE kind='fault' AND asset_id=? AND severity='Critical' AND status NOT IN ('Closed','Resolved') AND deleted_utc=''");q.addBindValue(assetId);
        if(!q.exec() || !q.next()){error_="Cannot verify critical faults";return false;}
        if(q.value(0).toInt()>0){error_="Cannot release: unresolved critical faults remain";return false;}
    }
    if(!transaction())return false;
    a["status"]=isolate?"Isolated":"Available";
    bool ok=writeAsset(a,true);
    if(ok){QJsonObject event{{"id",id()},{"kind","release"},{"asset_id",assetId},{"title",isolate?"Isolated by "+operatorName:"Released by "+operatorName},{"status",isolate?"Isolated":"Released"},{"summary",reason},{"when_date",QDate::currentDate().toString(Qt::ISODate)}};ok=writeActivity(event,true);}
    if(ok)ok=commit();if(!ok)db_.rollback();return ok;
}
QStringList Store::allAssetLabels() const {QStringList out;for(const auto &a:assets())out<<a.value("asset_tag").toString();return out;}
QStringList Store::categoryOptions() const {
    QStringList result;
    QSqlQuery q(db_);
    if(q.exec("SELECT DISTINCT TRIM(category) FROM assets WHERE TRIM(category)!='' ORDER BY category COLLATE NOCASE"))
        while(q.next())result<<q.value(0).toString();
    return result;
}
QString Store::nextAssetTag() const {
    // Provisional when offline: website must allocate authoritative numbers on sync.
    QRegularExpression expression("^AssetForge-(\\d+)$", QRegularExpression::CaseInsensitiveOption);
    qulonglong maximum=0;
    QSqlQuery q(db_);
    if(q.exec("SELECT asset_tag FROM assets")) while(q.next()) {
        const auto match=expression.match(q.value(0).toString());
        if(!match.hasMatch())continue;
        bool valid=false;const qulonglong number=match.captured(1).toULongLong(&valid);
        if(valid && number>maximum)maximum=number;
    }
    if(maximum==std::numeric_limits<qulonglong>::max()) return QString();
    return QString("AssetForge-%1").arg(maximum+1,6,10,QChar('0'));
}

bool Store::exportCsv(const QString &file) const {
    QSaveFile f(file);if(!f.open(QIODevice::WriteOnly|QIODevice::Text))return false;
    QTextStream out(&f);out.setEncoding(QStringConverter::Utf8);
    QStringList header={"asset_tag","name","category","manufacturer","model","serial","location","assigned_to","status","notes","service_due","registration","description","purchase_date"};out<<header.join(',')<<"\r\n";
    for(const auto &a:assets()){QStringList values;for(const auto &key:header)values<<csvCell(a.value(key).toString());out<<values.join(',')<<"\r\n";}
    out.flush();return f.commit();
}
bool Store::importCsv(const QString &file,int *imported,int *skipped) {
    if(imported)*imported=0;if(skipped)*skipped=0;
    QFile f(file);if(!f.open(QIODevice::ReadOnly)){error_=f.errorString();return false;}
    QString content=QString::fromUtf8(f.readAll());if(content.startsWith(QChar(0xFEFF)))content.remove(0,1);
    QString parseError;auto rows=parseCsv(content,&parseError);if(!parseError.isEmpty()){error_=parseError;return false;}
    if(rows.isEmpty()){error_="Empty CSV";return false;}
    QStringList header=rows.takeFirst();for(auto &h:header)h=h.trimmed().toLower().replace(' ', '_');
    if(!header.contains("asset_tag") || !header.contains("name")){error_="CSV needs asset_tag and name headers";return false;}
    QSet<QString> existing;for(const auto &tag:allAssetLabels())existing.insert(tag.toCaseFolded());
    if(!transaction())return false;
    int good=0,ignored=0;
    for(const auto &cells:rows){QJsonObject a;
        for(int j=0;j<header.size() && j<cells.size();++j) if(assetFields.contains(header[j]))a[header[j]]=cells[j];
        const QString tag=a.value("asset_tag").toString().trimmed();
        if(tag.isEmpty() || a.value("name").toString().trimmed().isEmpty() || existing.contains(tag.toCaseFolded())){++ignored;continue;}
        a["asset_tag"]=tag;a["status"]=a.value("status").toString("Available");
        if(!writeAsset(a,true)){db_.rollback();return false;}
        existing.insert(tag.toCaseFolded());++good;
    }
    if(!commit()){db_.rollback();return false;}
    if(imported)*imported=good;if(skipped)*skipped=ignored;return true;
}
// Read-only import. Never modify a previous AssetForge database, even on failure.
bool Store::importLegacy(const QString &file,int *imported,QString *message){
    if(imported)*imported=0;
    if(!QFile::exists(file)){error_="Legacy database not found";return false;}
    QString c="assetforge-legacy-"+id();
    QSqlDatabase old=QSqlDatabase::addDatabase("QSQLITE",c);old.setDatabaseName(file);old.setConnectOptions("QSQLITE_OPEN_READONLY");
    bool ok=old.open();QString err=old.lastError().text();QList<QJsonObject> rows;
    if(ok){QSqlQuery q(old);ok=q.exec("SELECT * FROM assets");if(!ok)err=q.lastError().text();while(ok && q.next())rows<<resultObject(q);}
    old.close();old=QSqlDatabase();QSqlDatabase::removeDatabase(c);
    if(!ok){error_="Cannot read legacy assets: "+err;return false;}
    if(!transaction())return false;
    QSet<QString> known;for(const auto &s:allAssetLabels())known.insert(s.toCaseFolded());
    int count=0,ignored=0;
    for(const auto &row:rows){
        auto field=[&row](std::initializer_list<const char*> names)->QString{for(auto key:names){QString val=row.value(QString::fromLatin1(key)).toString();if(!val.isEmpty())return val;}return {};};
        QJsonObject a; a["asset_tag"]=field({"asset_tag","tag","asset_id","code"});a["name"]=field({"name","description","asset_name"});
        a["category"]=field({"category","type"});a["manufacturer"]=field({"manufacturer","make","brand"});a["model"]=field({"model"});
        a["serial"]=field({"serial","serial_number"});a["location"]=field({"location","site"});a["assigned_to"]=field({"assigned_to","employee","assignee"});
        a["status"]=field({"status"});if(a["status"].toString().isEmpty())a["status"]="Available";
        a["notes"]=field({"notes"});a["service_due"]=field({"service_due","next_service"});
        QString tag=a["asset_tag"].toString();if(tag.isEmpty() || a["name"].toString().isEmpty() || known.contains(tag.toCaseFolded())){++ignored;continue;}
        if(!writeAsset(a,true)){db_.rollback();return false;}known.insert(tag.toCaseFolded());++count;
    }
    if(!commit()){db_.rollback();return false;}
    if(imported)*imported=count;if(message)*message=QString("Imported %1 assets; skipped %2 unrecognised/duplicate rows. Original untouched.").arg(count).arg(ignored);
    return true;
}
QJsonArray Store::outbox() const {
    QJsonArray arr;for(const auto &v:fetchMany("SELECT * FROM outbox ORDER BY rowid",{})) {
        QJsonObject obj{{"outbox_id",v.value("id")},{"kind",v.value("kind")},{"id",v.value("record_id")},{"action",v.value("operation")},{"queued_utc",v.value("created_utc")}};
        auto json=QJsonDocument::fromJson(v.value("data_json").toString().toUtf8());obj["record"]=json.object();arr.append(obj);
    }return arr;
}
int Store::pendingCount() const {QSqlQuery q(db_);return q.exec("SELECT COUNT(*) FROM outbox")&&q.next()?q.value(0).toInt():0;}
bool Store::uploadsHeld() const {
    const auto keys=fetchMany("SELECT value FROM metadata WHERE key='upload_review'",{});
    return keys.isEmpty() || keys[0].value("value").toString()!="ready";
}
bool Store::backupDatabase(const QString &label, QString *backupPath) {
    const QString folder=QFileInfo(path_).absolutePath()+"/backups";
    if(!QDir().mkpath(folder)){error_="Cannot create the backup folder";return false;}
    if(!QFile::setPermissions(folder,QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner)){error_="Cannot protect the backup folder";return false;}
    const QString file=folder+"/"+label+"-"+id()+".sqlite3";
    // VACUUM INTO copies a consistent database snapshot including WAL data.
    QSqlQuery backup(db_);
    backup.prepare("VACUUM INTO ?");backup.addBindValue(file);
    if(!backup.exec()){error_="Backup failed: "+backup.lastError().text();return false;}
    backup.finish();
    if(!QFile::setPermissions(file,QFileDevice::ReadOwner|QFileDevice::WriteOwner)){
        QFile::remove(file);error_="Cannot protect the backup permissions";return false;
    }
    if(backupPath)*backupPath=file;
    return true;
}
bool Store::releaseUploadHold(QString *backupPath) {
    if(!uploadsHeld())return true;
    if(!backupDatabase("before-sync",backupPath))return false;
    QSqlQuery release(db_);
    if(!release.exec("UPDATE metadata SET value='ready' WHERE key='upload_review'") || release.numRowsAffected()!=1){
        error_="Could not change the upload hold";return false;
    }
    return true;
}
bool Store::canDiscard(const QJsonObject &entry, QString *reason) const {
    const auto selected=entry.value("outbox_id").toString(), rid=entry.value("id").toString();
    bool exists=false, replacement=false, dependent=false;
    for(const auto &value:outbox()) {
        const auto row=value.toObject(), rec=row.value("record").toObject();
        if(row==entry){exists=true;continue;}
        if(row.value("kind").toString()=="asset" && row.value("id").toString()==rid && row.value("action").toString()=="upsert") replacement=true;
        if(row.value("kind").toString()!="asset" && rec.value("asset_id").toString()==rid) dependent=true;
    }
    if(!exists || selected.isEmpty()){if(reason)*reason="That queued operation is no longer available.";return false;}
    if(entry.value("kind").toString()=="asset" && entry.value("action").toString()=="upsert"
        && entry.value("record").toObject().value("server_rev").toString().isEmpty() && dependent && !replacement){
        if(reason)*reason="Another queued operation depends on this possible new asset. Review that operation first.";
        return false;
    }
    return true;
}
bool Store::discardOutbox(const QJsonObject &entry, QString *backupPath){
    if(!canDiscard(entry,&error_) || !backupDatabase("before-discard",backupPath))return false;
    QSqlQuery q(db_);q.prepare("DELETE FROM outbox WHERE id=?");q.addBindValue(entry.value("outbox_id").toString());
    if(!q.exec()||q.numRowsAffected()!=1){error_="Could not remove the selected queued operation";return false;}
    return true;
}
QString Store::cursor() const {auto rows=fetchMany("SELECT value FROM metadata WHERE key='sync_cursor'",{});return rows.isEmpty()?QString():rows[0].value("value").toString();}
QString Store::clientId() const {auto rows=fetchMany("SELECT value FROM metadata WHERE key='client_id'",{});return rows.isEmpty()?QString():rows[0].value("value").toString();}
bool Store::applyRemote(const QJsonObject &response,QString *summary,const QJsonObject &remainingEdit) {
    if (!response.value("accepted").isArray() || !response.value("records").isArray() || !response.value("cursor").isString()) {error_="Invalid sync response: accepted, records and cursor required";return false;}
    if(!transaction())return false;
    int accepted=0,downloaded=0,conflicts=response.value("conflicts").toArray().size();bool ok=true;
    QStringList conflictReasons;
    for (const auto &conflict : response.value("conflicts").toArray()) {
        const auto obj=conflict.toObject();
        if (conflict.isObject() && !obj.value("reason").toString().isEmpty() && conflictReasons.size()<3)
            conflictReasons << obj.value("reason").toString().left(180);
    }
    for (const auto &item:response.value("accepted").toArray()){
        if(!item.isString()) {ok=false;error_="Invalid accepted ID";break;}
        if(!remainingEdit.isEmpty()){
            QSqlQuery q(db_);
            q.prepare("UPDATE outbox SET id=?, data_json=? WHERE id=? AND kind='asset' AND record_id=? AND operation='upsert'");
            q.addBindValue(id());
            q.addBindValue(QString::fromUtf8(QJsonDocument(remainingEdit).toJson(QJsonDocument::Compact)));
            q.addBindValue(item.toString());
            q.addBindValue(remainingEdit.value("id").toString());
            if(response.value("accepted").toArray().size()!=1 || !q.exec() || q.numRowsAffected()!=1){
                ok=false;error_="Could not retain the remaining queued fields";break;
            }
            if(!q.exec("INSERT INTO metadata(key,value) VALUES('upload_review','held') ON CONFLICT(key) DO UPDATE SET value='held'")){
                ok=false;error_=q.lastError().text();break;
            }
            ++accepted;continue;
        }
        QSqlQuery q(db_);q.prepare("DELETE FROM outbox WHERE id=?");q.addBindValue(item.toString());
        if(!q.exec()){ok=false;error_=q.lastError().text();break;}accepted+=q.numRowsAffected();
    }
    if(ok)for(const auto &item:response.value("records").toArray()){
        if(!item.isObject()){ok=false;error_="Invalid record";break;}
        QJsonObject remote=item.toObject();const QString kind=remote.value("kind").toString();QJsonObject data=remote.value("record").toObject();
        const QString rid=data.value("id").toString();
        if(rid.isEmpty() || (kind!="asset" && !QStringList({"inspection","fault","work_order","service","release"}).contains(kind))) {ok=false;error_="Unexpected record kind or ID";break;}
        // Preserve any locally modified record instead of silently overwriting it.
        QSqlQuery chk(db_);chk.prepare("SELECT COUNT(*) FROM outbox WHERE record_id=?");chk.addBindValue(rid);
        if(!chk.exec() || !chk.next()){ok=false;error_="Cannot inspect pending edits";break;}
        if(chk.value(0).toInt()>0){
            // A site-reported isolation takes precedence over an offline release.
            // Never display a website-isolated machine as Available merely because
            // a different local field has unsynchronised edits.
            if(kind=="asset" && data.value("status").toString()=="Isolated") {
                QSqlQuery safety(db_);safety.prepare("UPDATE assets SET status='Isolated' WHERE id=? AND status!='Isolated'");
                safety.addBindValue(rid);
                if(!safety.exec()){ok=false;error_=safety.lastError().text();break;}
            }
            // The server URL is read-only canonical metadata. Apply it even
            // when the asset has unsynchronised local edits, without touching
            // the user's pending fields or outbox.
            if(kind=="asset" && data.contains("website_url")){
                QSqlQuery qr(db_);qr.prepare("UPDATE assets SET website_url=? WHERE id=?");
                qr.addBindValue(data.value("website_url").toString());qr.addBindValue(rid);
                if(!qr.exec()){ok=false;error_=qr.lastError().text();break;}
            }
            ++conflicts;continue;
        }
        // An independently created local asset with the same tag is not silently
        // merged with a website asset. Leave the local row and its outbox intact.
        if (kind=="asset") {
            QSqlQuery duplicate(db_);
            duplicate.prepare("SELECT id FROM assets WHERE asset_tag=? COLLATE NOCASE LIMIT 1");
            duplicate.addBindValue(data.value("asset_tag").toString());
            if (!duplicate.exec()) {ok=false;error_=duplicate.lastError().text();break;}
            if (duplicate.next() && duplicate.value(0).toString()!=rid) {
                // Do NOT merge records automatically. However the website's
                // canonical link for this exact unique tag can be attached
                // as read-only print metadata, avoiding tag-only QR labels.
                const QString localId=duplicate.value(0).toString();
                if(data.contains("website_url") && !data.value("website_url").toString().isEmpty()){
                    QSqlQuery qr(db_);
                    qr.prepare("UPDATE assets SET website_url=? WHERE id=?");
                    qr.addBindValue(data.value("website_url").toString());
                    qr.addBindValue(localId);
                    if(!qr.exec()){ok=false;error_=qr.lastError().text();break;}
                }
                ++conflicts;
                if(conflictReasons.size()<3) conflictReasons<<"Asset tag also exists locally; website QR link attached, record merge still needs review";
                continue;
            }
        }
        if (kind=="asset") {
            const auto previous=asset(rid);
            data["purchase_invoice"]=previous.value("purchase_invoice");
            data["purchase_invoice_name"]=previous.value("purchase_invoice_name");
            // Older website bridge versions omit these keys. Keep local values
            // rather than erasing unsynchronised purchase/registration metadata.
            for(const QString &key:{"purchase_date","registration","description"})
                if(!data.contains(key))data[key]=previous.value(key);
        }
        data["server_rev"]=remote.value("revision").toString();
        if(kind!="asset") data["kind"]=kind;
        ok=kind=="asset"?writeAsset(data,false):writeActivity(data,false);if(!ok)break;
        ++downloaded;
    }
    if(ok){QSqlQuery q(db_);q.prepare("INSERT INTO metadata(key,value) VALUES('sync_cursor',?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");q.addBindValue(response.value("cursor").toString());ok=q.exec();if(!ok)error_=q.lastError().text();}
    if(ok)ok=commit();if(!ok){db_.rollback();return false;}
    if(summary) {
        *summary=QString("Accepted %1 queued edits; received %2 records; %3 conflicts preserved.").arg(accepted).arg(downloaded).arg(conflicts);
        if(!conflictReasons.isEmpty()) *summary+=" Reasons: "+conflictReasons.join("; ");
    }
    return true;
}
