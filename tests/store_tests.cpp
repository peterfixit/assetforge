#include "store.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTextStream>
#include <iostream>

#define REQUIRE(test) do { if (!(test)) { std::cerr << "FAILED line " << __LINE__ << ": " << #test << std::endl; return 1; } } while(false)

int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    QTemporaryDir temp; REQUIRE(temp.isValid());
    Store s(temp.path()+"/assets.sqlite");QString err;REQUIRE(s.open(&err));
    // The live installation may have an older database; test additive upgrade below.
    REQUIRE(s.assets().isEmpty());REQUIRE(!s.clientId().isEmpty());
    REQUIRE(s.nextAssetTag()=="AssetForge-000001");
    REQUIRE(s.categoryOptions().isEmpty());
    QJsonObject forklift{{"asset_tag","FORK-001"},{"name","Forklift"},{"category","Mobile plant"},{"status","Available"},{"location","Workshop"}};
    if (!s.saveAsset(forklift)) { std::cerr << "Initial save error: " << s.lastError().toStdString() << std::endl; return 1; }REQUIRE(s.assets().size()==1);REQUIRE(s.pendingCount()==1);
    REQUIRE(s.assets("fork").size()==1);REQUIRE(s.assets("workshop").size()==1);
    REQUIRE(s.nextAssetTag()=="AssetForge-000001");
    REQUIRE(s.categoryOptions().contains("Mobile plant"));
    QJsonObject numbered{{"asset_tag","AssetForge-000012"},{"name","Truck"},
        {"category","Special equipment"},{"registration","1ABC123"},
        {"purchase_date","2026-11-14"},{"description","Heavy vehicle"},
        {"purchase_invoice","/private/local/invoice.pdf"},
        {"purchase_invoice_name","invoice.pdf"}};
    REQUIRE(s.saveAsset(numbered));REQUIRE(s.nextAssetTag()=="AssetForge-000013");
    REQUIRE(s.categoryOptions().contains("Special equipment"));
    auto numberedSaved=s.assets("Truck").first();
    REQUIRE(numberedSaved.value("registration")=="1ABC123");
    REQUIRE(numberedSaved.value("purchase_date")=="2026-11-14");
    for(const auto &item:s.outbox()) {
        const auto sent=item.toObject().value("record").toObject();
        REQUIRE(!sent.contains("purchase_invoice"));
        REQUIRE(!sent.contains("purchase_invoice_name"));
    }
    QString fid=s.assets().first().value("id").toString();REQUIRE(!fid.isEmpty());
    QJsonObject fault{{"kind","fault"},{"asset_id",fid},{"title","Brakes unsafe"},{"severity","Critical"},{"status","Open"}};
    REQUIRE(s.saveActivity(fault));REQUIRE(s.asset(fid).value("status").toString()=="Isolated");
    REQUIRE(!s.setIsolation(fid,false,"Supervisor","Checked"));
    auto bypass=s.asset(fid);bypass["status"]="Available";
    REQUIRE(!s.saveAsset(bypass)); // Cannot bypass a recorded release from the edit form.
    REQUIRE(!s.archiveActivity(s.activities("fault").first().value("id").toString()));
    auto faults=s.activities("fault");REQUIRE(faults.size()==1);
    auto closed=faults.first();closed["status"]="Resolved";REQUIRE(s.saveActivity(closed));
    REQUIRE(s.setIsolation(fid,false,"Supervisor","Brakes tested and cleared"));
    REQUIRE(s.asset(fid).value("status").toString()=="Available");
    REQUIRE(s.activities("release").size()==1);
    REQUIRE(!s.archiveAsset(fid));
    QString csv=temp.path()+"/export.csv";REQUIRE(s.exportCsv(csv));
    REQUIRE(QFile::exists(csv));
    QFile import(temp.path()+"/in.csv");REQUIRE(import.open(QIODevice::WriteOnly));
    import.write("asset_tag,name,notes\r\nNEW-001,Compressor,\"line 1\nline 2\"\r\nFORK-001,Duplicate,No\r\n");import.close();
    int added=0,skipped=0;REQUIRE(s.importCsv(import.fileName(),&added,&skipped));REQUIRE(added==1 && skipped==1);
    REQUIRE(s.assets().size()==3);REQUIRE(s.assets("Compressor").size()==1);
    REQUIRE(s.assets("Compressor").first().value("notes").toString()=="line 1\nline 2");
    auto pending=s.outbox();REQUIRE(!pending.isEmpty());
    QJsonArray accepted;for(const auto &r:pending)accepted.append(r.toObject().value("outbox_id"));
    QJsonObject response{{"accepted",accepted},{"records",QJsonArray()},{"cursor","cursor-1"}};
    QString summary;REQUIRE(s.applyRemote(response,&summary));REQUIRE(s.pendingCount()==0);REQUIRE(s.cursor()=="cursor-1");
    // A remote edit never silently overwrites locally pending work.
    auto local=s.asset(fid);local["notes"]="Local inspection notes";REQUIRE(s.saveAsset(local));
    auto remote=local;remote["notes"]="Server changed description";
    remote["website_url"]="https://assets.example.org/assets/18/";
    QJsonObject remoteRecord{{"kind","asset"},{"revision","remote-2"},{"record",remote}};
    QJsonObject conflictResponse{{"accepted",QJsonArray()},{"records",QJsonArray{remoteRecord}},{"cursor","cursor-2"}};
    REQUIRE(s.applyRemote(conflictResponse,&summary));REQUIRE(s.asset(fid).value("notes")=="Local inspection notes");
    REQUIRE(s.pendingCount()==1);
    const QByteArray originalPending=QJsonDocument(s.outbox()).toJson(QJsonDocument::Compact);
    REQUIRE(s.asset(fid).value("website_url").toString()=="https://assets.example.org/assets/18/");
    // The server's isolation state wins over pending offline edits, preventing
    // an unsafe asset from appearing Available after a sync conflict.
    auto isolated=remote;isolated["status"]="Isolated";
    QJsonObject remoteIsolation{{"kind","asset"},{"revision","remote-3"},{"record",isolated}};
    REQUIRE(s.applyRemote(QJsonObject{{"accepted",QJsonArray()},
        {"records",QJsonArray{remoteIsolation}},{"cursor","cursor-3"}},&summary));
    REQUIRE(s.asset(fid).value("status").toString()=="Isolated");
    REQUIRE(s.pendingCount()==1);
    // Website-only asset rows can be downloaded without being queued for re-upload.
    QJsonObject siteAsset{{"id",Store::id()},{"asset_tag","SITE-001"},
        {"name","AssetForge website asset"},{"category","equipment"},{"status","Available"}};
    REQUIRE(s.applyRemote(QJsonObject{{"accepted",QJsonArray()},
        {"records",QJsonArray{QJsonObject{{"kind","asset"},{"revision","rev-1"},{"record",siteAsset}}}},
        {"cursor","cursor-4"}},&summary));
    REQUIRE(s.assets("AssetForge website asset").size()==1);
    // An independently created local record with the same tag must never be
    // silently merged, but the verified website URL should be usable by labels.
    const QString numberedId=numberedSaved.value("id").toString();
    auto duplicateSite=numberedSaved;
    duplicateSite["id"]=Store::id();
    duplicateSite["website_url"]="https://assets.example.org/assets/81/";
    REQUIRE(s.applyRemote(QJsonObject{{"accepted",QJsonArray()},
      {"records",QJsonArray{QJsonObject{{"kind","asset"},{"revision","remote-4"},{"record",duplicateSite}}}},
      {"cursor","cursor-5"}},&summary));
    REQUIRE(s.asset(numberedId).value("website_url").toString()=="https://assets.example.org/assets/81/");
    REQUIRE(s.asset(numberedId).value("name").toString()=="Truck");
    REQUIRE(s.asset(duplicateSite.value("id").toString()).isEmpty());
    if(QJsonDocument(s.outbox()).toJson(QJsonDocument::Compact)!=originalPending){
        std::cerr << "FAILED: remote QR metadata changed pending outbox, before="
                  << QJsonDocument::fromJson(originalPending).array().size()
                  << " after=" << s.pendingCount() << std::endl;
        return 1;
    }
    // Persist and reopen the local database with all original rows intact.
    {Store second(temp.path()+"/assets.sqlite");REQUIRE(second.open());REQUIRE(second.assets().size()==4);}
    // Simulate a pre-0.4.12 database with a pending full snapshot.
    const QString oldPath=temp.path()+"/upgrade.sqlite";
    {
        Store old(oldPath);REQUIRE(old.open());REQUIRE(!old.uploadsHeld());
        REQUIRE(old.saveAsset(forklift));
        auto raw=QSqlDatabase::addDatabase("QSQLITE","legacy-migration-fixture");
        raw.setDatabaseName(oldPath);REQUIRE(raw.open());
        {QSqlQuery q(raw);REQUIRE(q.exec("DELETE FROM metadata WHERE key='upload_review'"));}
        raw.close();raw=QSqlDatabase();
        QSqlDatabase::removeDatabase("legacy-migration-fixture");
    }
    {
        Store upgraded(oldPath);REQUIRE(upgraded.open());REQUIRE(upgraded.uploadsHeld());
        REQUIRE(upgraded.pendingCount()==1);
        const auto pendingBefore=upgraded.outbox();
        REQUIRE(upgraded.applyRemote(QJsonObject{{"accepted",QJsonArray()},{"records",QJsonArray()},{"cursor","pull-only"}},nullptr));
        REQUIRE(upgraded.outbox()==pendingBefore);
        REQUIRE(!upgraded.outbox().first().toObject().value("queued_utc").toString().isEmpty());
        QString backup;REQUIRE(upgraded.releaseUploadHold(&backup));
        REQUIRE(QFile::exists(backup));REQUIRE(!upgraded.uploadsHeld());
        REQUIRE(upgraded.outbox()==pendingBefore);
        Store saved(backup);REQUIRE(saved.open());REQUIRE(saved.uploadsHeld());
        REQUIRE(saved.outbox()==pendingBefore);
    }
    {Store reopened(oldPath);REQUIRE(reopened.open());REQUIRE(!reopened.uploadsHeld());REQUIRE(reopened.pendingCount()==1);}
    std::cout<<"PASS: offline CRUD, search, isolation, release, CSV, outbox, conflict handling, persistence"<<std::endl;
    return 0;
}
