#pragma once
#include "store.h"
#include "window.h"
#include <QApplication>
#include <QCheckBox>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <functional>
#include <QHostAddress>
#include <QJsonDocument>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QSettings>
#include <QSqlQuery>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QTableWidget>
#include <QDebug>
#include <QFileInfo>
#include <QDir>
#include <QDialog>
#include <QLabel>

namespace AssetForgeTests {
inline bool waitUntil(const std::function<bool()> &done,int ms=4000){
    QElapsedTimer timer;timer.start();
    do {
        QCoreApplication::processEvents(QEventLoop::AllEvents,20);
        if(done())return true;
        QThread::msleep(10);
    } while(timer.elapsed()<ms);
    return done();
}
inline int syncUiSmoke(){
#define REQUIRE_SYNC(x) do{if(!(x)){qCritical()<<"sync GUI QA failed at line"<<__LINE__<<#x;return 55;}}while(false)
    QTemporaryDir tmp;REQUIRE_SYNC(tmp.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,tmp.path());
    const auto dbPath=tmp.filePath("upgrade.sqlite");
    {
        Store old(dbPath);REQUIRE_SYNC(old.open());
        REQUIRE_SYNC(old.saveAsset({{"name","Test item"},{"asset_tag","LOCAL-TEST-001"}}));
        auto d=QSqlDatabase::addDatabase("QSQLITE","sync-ui-legacy-fixture");d.setDatabaseName(dbPath);REQUIRE_SYNC(d.open());
        {QSqlQuery q(d);REQUIRE_SYNC(q.exec("DELETE FROM metadata WHERE key='upload_review'"));}
        d.close();d=QSqlDatabase();QSqlDatabase::removeDatabase("sync-ui-legacy-fixture");
    }
    int checks=0,syncs=0,sentCount=-1;
    bool down=true, injectUnsentAck=false;
    QTcpServer mock;
    REQUIRE_SYNC(mock.listen(QHostAddress::LocalHost));
    QObject::connect(&mock,&QTcpServer::newConnection,&mock,[&]{
        while(auto *sock=mock.nextPendingConnection()) {
            QObject::connect(sock,&QTcpSocket::disconnected,sock,&QObject::deleteLater);
            QObject::connect(sock,&QTcpSocket::readyRead,sock,[&,sock]{
                auto request=sock->property("httpData").toByteArray()+sock->readAll();
                sock->setProperty("httpData",request);
                const auto end=request.indexOf("\r\n\r\n");
                if(end<0)return;
                int length=0;
                for(const auto &line:request.left(end).toLower().split('\n'))
                    if(line.startsWith("content-length:"))length=line.mid(15).trimmed().toInt();
                if(request.size()<end+4+length)return;
                QByteArray payload;
                const bool capabilities=request.startsWith("GET /api/assetforge/v1/capabilities/");
                if(capabilities){
                    ++checks;payload="{\"api_version\":1,\"supports_sync\":true}";
                }else{
                    ++syncs;
                    const auto input=QJsonDocument::fromJson(request.mid(end+4,length)).object();
                    const auto changes=input.value("changes").toArray();
                    sentCount=changes.size();
                    QJsonArray accepted;
                    for(const auto &row:changes)accepted.append(row.toObject().value("outbox_id"));
                    if(injectUnsentAck)accepted.append("unrequested-id");
                    payload=QJsonDocument(QJsonObject{{"accepted",accepted},{"records",QJsonArray()},{"cursor",QString::number(syncs)}}).toJson(QJsonDocument::Compact);
                }
                if(down)payload="{}";
                const auto header=QByteArray(down?"HTTP/1.1 503 Service Unavailable":"HTTP/1.1 200 OK")
                    +"\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "+QByteArray::number(payload.size())+"\r\n\r\n";
                sock->write(header+payload);sock->disconnectFromHost();
            });
        }
    });
    Store db(dbPath);REQUIRE_SYNC(db.open());REQUIRE_SYNC(db.uploadsHeld());
    MainWindow win(db);
    const auto url=win.findChild<QLineEdit*>("WebsiteUrl"), token=win.findChild<QLineEdit*>("WebsiteToken");
    const auto pause=win.findChild<QCheckBox*>("WebsitePaused"), remember=win.findChild<QCheckBox*>("RememberWebsiteToken");
    const auto tick=win.findChild<QTimer*>("AutoSyncTimer");
    REQUIRE_SYNC(url&&token&&pause&&remember&&tick);
    const auto pulse=[&]{QMetaObject::invokeMethod(tick,"timeout",Qt::DirectConnection);};
    const auto warning=[&]()->QMessageBox*{
        for(auto *box:win.findChildren<QMessageBox*>())if(box->isVisible())return box;
        return nullptr;
    };
    remember->setChecked(false);url->setText(QString("http://127.0.0.1:%1").arg(mock.serverPort()));
    pulse();REQUIRE_SYNC(!waitUntil([&]{return checks||warning();},175));
    token->setText("test-credential-not-persisted");
    REQUIRE_SYNC(waitUntil([&]{return checks==1 && warning();}));
    warning()->close();
    pulse();REQUIRE_SYNC(waitUntil([&]{return checks==2;}));
    REQUIRE_SYNC(!waitUntil([&]{return warning()!=nullptr;},180));
    down=false;injectUnsentAck=true;pulse();
    REQUIRE_SYNC(waitUntil([&]{return syncs==1;}));
    REQUIRE_SYNC(!waitUntil([&]{return !db.cursor().isEmpty();},180));REQUIRE_SYNC(db.pendingCount()==1);
    injectUnsentAck=false;pulse();
    REQUIRE_SYNC(waitUntil([&]{return syncs==2&&!db.cursor().isEmpty();}));
    REQUIRE_SYNC(db.pendingCount()==1&&sentCount==0);
    bool viewed=false;
    QTimer::singleShot(0,&win,[&]{
        if(auto *d=win.findChild<QDialog*>("PendingChangesDialog")){
            auto *table=d->findChild<QTableWidget*>("PendingChangesTable");
            viewed=table&&table->rowCount()==1&&table->item(0,0)->text().startsWith("LOCAL-TEST-001");
            d->reject();
        }
    });
    for(auto *b:win.findChildren<QPushButton*>())if(b->text()=="Pending changes"){b->click();break;}
    REQUIRE_SYNC(viewed);
    down=true;pulse();REQUIRE_SYNC(waitUntil([&]{return syncs>=3&&warning();}));
    const int afterOffline=syncs;
    pause->setChecked(true);pulse();
    REQUIRE_SYNC(!waitUntil([&]{return syncs>afterOffline||warning();},180));
    down=false;pause->setChecked(false);
    REQUIRE_SYNC(waitUntil([&]{return syncs>afterOffline&&db.cursor()==QString::number(syncs);}));
    REQUIRE_SYNC(db.pendingCount()==1&&sentCount==0);
    const int beforeEnable=syncs;
    QString backup;REQUIRE_SYNC(db.releaseUploadHold(&backup));pulse();
    REQUIRE_SYNC(waitUntil([&]{return syncs>beforeEnable&&db.pendingCount()==0;}));
    REQUIRE_SYNC(sentCount==1);
    qInfo()<<"AssetForge sync GUI QA PASS: quiet local mode, startup/periodic check, one popup per outage, hold and preserved acknowledgement, pending details, and resumed upload";
    return 0;
#undef REQUIRE_SYNC
}
}
namespace AssetForgeTests {
inline int pendingReviewSmoke(){
    bool ok=true;
#define REVIEW(x) do{if(!(x)){qCritical()<<"pending review QA failed at"<<__LINE__<<#x;ok=false;}}while(false)
    QTemporaryDir tmp;
    if(!tmp.isValid())return 56;
    QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,tmp.path());
    const auto path=tmp.filePath("review.sqlite");
    const auto conflictId=Store::id(), approvedId=Store::id(), rejectedId=Store::id();
    const auto record=[](const QString &id, const QString &tag,const QString &category){
        return QJsonObject{{"id",id},{"asset_tag",tag},{"name","Mock asset"},{"category",category},{"status","Available"},
            {"assigned_to",""},{"deleted_utc",""},{"serial",""},{"manufacturer",""},{"model",""},{"location",""},{"notes",""},{"service_due",""}};
    };
    auto localConflict=record(conflictId,"TEST-OLD","other");localConflict["server_rev"]="rev-before";localConflict["notes"]="chosen local notes";
    auto approved=record(approvedId,"TEST-SAFE","tools");
    auto rejected=record(rejectedId,"TEST-REJECT","tools");
    {
        Store old(path);
        if(!old.open() || !old.saveAsset(localConflict) || !old.saveAsset(approved) || !old.saveAsset(rejected))return 56;
        auto d=QSqlDatabase::addDatabase("QSQLITE","review-ui-legacy-fixture");d.setDatabaseName(path);
        if(!d.open())return 56;
        {QSqlQuery q(d);if(!q.exec("DELETE FROM metadata WHERE key='upload_review'"))return 56;}
        d.close();d=QSqlDatabase();QSqlDatabase::removeDatabase("review-ui-legacy-fixture");
    }
    Store db(path);if(!db.open()||!db.uploadsHeld()||db.pendingCount()!=3)return 56;
    const auto initial=db.outbox();
    const auto conflictOut=initial.at(0).toObject().value("outbox_id");
    const auto approvedOut=initial.at(1).toObject().value("outbox_id");
    const auto rejectedOut=initial.at(2).toObject().value("outbox_id");
    const auto snapshotRow=[](const QJsonObject &r,const QString &rev){
        return QJsonObject{{"kind","asset"},{"record",r},{"revision",rev}};
    };
    auto remoteConflict=record(conflictId,"TEST-OLD","Tubs");
    remoteConflict["notes"]="website notes";
    remoteConflict["status"]="Isolated";
    remoteConflict["assigned_to"]="website employee";
    QJsonArray rows{snapshotRow(remoteConflict,"rev-after")};
    QJsonArray batches;int reads=0;
    QTcpServer mock;if(!mock.listen(QHostAddress::LocalHost))return 56;
    QObject::connect(&mock,&QTcpServer::newConnection,&mock,[&]{
        while(auto *sock=mock.nextPendingConnection()){
            QObject::connect(sock,&QTcpSocket::disconnected,sock,&QObject::deleteLater);
            QObject::connect(sock,&QTcpSocket::readyRead,sock,[&,sock]{
                const auto req=sock->property("data").toByteArray()+sock->readAll();sock->setProperty("data",req);
                const int end=req.indexOf("\r\n\r\n");if(end<0)return;
                int length=0;
                for(const auto &line:req.left(end).toLower().split('\n'))
                    if(line.startsWith("content-length:"))length=line.mid(15).trimmed().toInt();
                if(req.size()<end+4+length)return;
                REVIEW(req.left(end).toLower().contains("authorization: bearer mock-review"));
                QByteArray payload;
                if(req.startsWith("GET"))payload="{\"api_version\":1,\"supports_sync\":true}";
                else{
                    QJsonArray accepted,conflicts;
                    const auto changes=QJsonDocument::fromJson(req.mid(end+4,length)).object().value("changes").toArray();
                    if(changes.isEmpty())++reads;
                    else {
                        batches.append(changes);
                        const auto id=changes.first().toObject().value("outbox_id");
                        if(id==approvedOut){accepted.append(id);rows.append(snapshotRow(approved,"new-revision"));}
                        else if(id==rejectedOut)conflicts.append(QJsonObject{{"outbox_id",id},{"reason","Test site rejected category"}});
                        else if(id==conflictOut){
                            const auto merged=changes.first().toObject().value("record").toObject();
                            REVIEW(changes.size()==1 && merged.value("server_rev").toString()=="rev-after" &&
                                merged.value("notes").toString()=="chosen local notes" && merged.value("category").toString()=="Tubs" &&
                                merged.value("status").toString()=="Isolated" && merged.value("assigned_to").toString()=="website employee" &&
                                merged.value("id").toString()==conflictId && merged.value("asset_tag").toString()=="TEST-OLD");
                            auto newState=remoteConflict;newState["notes"]=merged.value("notes");
                            rows.replace(0,snapshotRow(newState,"rev-merged"));accepted.append(id);
                        }
                        else if(batches.size()==4){
                            const auto merged=changes.first().toObject().value("record").toObject();
                            REVIEW(changes.size()==1 && id!=conflictOut &&
                                merged.value("server_rev").toString()=="rev-merged" &&
                                merged.value("notes").toString()=="chosen local notes" &&
                                merged.value("category").toString()=="other" &&
                                merged.value("status").toString()=="Isolated");
                            auto newState=remoteConflict;newState["notes"]=merged.value("notes");newState["category"]=merged.value("category");
                            rows.replace(0,snapshotRow(newState,"rev-final"));accepted.append(id);
                        }
                        else REVIEW(false);
                    }
                    payload=QJsonDocument(QJsonObject{{"accepted",accepted},{"conflicts",conflicts},{"records",rows},{"cursor","test-cursor"}}).toJson(QJsonDocument::Compact);
                }
                sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "+QByteArray::number(payload.size())+"\r\n\r\n"+payload);
                sock->disconnectFromHost();
            });
        }
    });
    MainWindow win(db);
    win.findChild<QCheckBox*>("RememberWebsiteToken")->setChecked(false);
    win.findChild<QLineEdit*>("WebsiteUrl")->setText(QString("http://127.0.0.1:%1").arg(mock.serverPort()));
    win.findChild<QLineEdit*>("WebsiteToken")->setText("mock-review");
    if(!waitUntil([&]{return db.cursor()=="test-cursor";}))return 56;
    QTimer::singleShot(250,&win,[&]{
        auto *d=win.findChild<QDialog*>("PendingChangesDialog");
        if(!d){REVIEW(false);return;}
        auto *table=d->findChild<QTableWidget*>("PendingChangesTable");
        auto *diff=d->findChild<QTableWidget*>("PendingComparisonTable");
        auto *upload=d->findChild<QPushButton*>("PendingUpload");
        auto *discard=d->findChild<QPushButton*>("PendingDiscard");
        auto *status=d->findChild<QLabel*>("PendingReviewStatus");
        auto *filter=d->findChild<QCheckBox*>("PendingUploadableOnly");
        if(!table || !diff || !upload || !discard || !status || !filter){REVIEW(false);d->reject();return;}
        REVIEW(filter->isChecked());
        filter->setChecked(false);
        REVIEW(waitUntil([&]{return status->text().contains("Website revision differs");}));
        if(!ok)qCritical()<<status->text()<<table->currentRow()<<reads<<diff->rowCount();
        REVIEW(!upload->isEnabled());
        bool sideBySide=false;
        for(int i=0;i<diff->rowCount();++i)
            if(diff->item(i,0)->text()=="Category")
                sideBySide=diff->item(i,1)->text()=="other" && diff->item(i,2)->text()=="Tubs";
        REVIEW(sideBySide);
        table->setCurrentCell(1,0);
        REVIEW(status->text().contains("Record not found") && upload->isEnabled());
        // Change between displayed snapshot and click: collision must block without POSTing a change.
        rows.append(snapshotRow(record(Store::id(),"TEST-SAFE","different"),"collision"));
        const int before=reads;
        upload->click();
        d->reject(); // Esc and the window close cannot cancel an in-flight selected operation.
        REVIEW(waitUntil([&]{return status->text().contains("different server record");}));
        REVIEW(reads>before && batches.isEmpty() && db.pendingCount()==3);
        rows.removeLast();
        for(auto *b:d->findChildren<QPushButton*>())if(b->text()=="Refresh website"){b->click();break;}
        REVIEW(waitUntil([&]{return upload->isEnabled();}));
        upload->click();
        REVIEW(waitUntil([&]{return db.pendingCount()==2 && status->text().contains("Uploaded the new record");}));
        REVIEW(db.uploadsHeld() && batches.size()==1);
        if(!batches.isEmpty())REVIEW(batches.at(0).toArray().size()==1 && batches.at(0).toArray().first().toObject().value("outbox_id")==approvedOut);
        table->setCurrentCell(1,0);
        REVIEW(upload->isEnabled());
        upload->click();
        REVIEW(waitUntil([&]{return status->text().contains("Test site rejected category");}));
        REVIEW(db.pendingCount()==2 && batches.size()==2 && db.uploadsHeld());
        if(batches.size()==2)REVIEW(batches.at(1).toArray().size()==1 && batches.at(1).toArray().first().toObject().value("outbox_id")==rejectedOut);
        QTimer::singleShot(0,d,[&]{
            for(auto *box:d->findChildren<QMessageBox*>())if(box->isVisible() && box->button(QMessageBox::Yes)){box->button(QMessageBox::Yes)->click();break;}
        });
        discard->click();
        REVIEW(db.pendingCount()==1 && db.uploadsHeld() && batches.size()==2 && !db.asset(rejectedId).isEmpty());
        const QDir backups(tmp.filePath("backups"));
        const auto files=backups.entryList({"before-discard-*.sqlite3"},QDir::Files);
        REVIEW(files.size()==1);
        if(files.size()==1){
            const QFileInfo info(backups.filePath(files.first()));
            REVIEW((info.permissions()&(QFileDevice::ReadGroup|QFileDevice::ReadOther))==0);
            Store previous(info.absoluteFilePath());
            REVIEW(previous.open() && previous.pendingCount()==2 && previous.uploadsHeld());
        }
        REVIEW(db.outbox().size()==1 && db.outbox().first().toObject().value("id").toString()==conflictId);
        for(auto *b:d->findChildren<QPushButton*>())if(b->text()=="Refresh website"){b->click();break;}
        if(!waitUntil([&]{return status->text().contains("Current website snapshot refreshed.");})){
            qCritical()<<status->text();
            REVIEW(false);d->reject();return;
        }
        auto clickValue=[&](const QString &field,int column){
            for(int row=0;row<diff->rowCount();++row){
                if(diff->item(row,0)->text()!=field)continue;
                const auto *item=diff->item(row,column);
                diff->scrollToItem(item);
                const QPoint pos=diff->visualItemRect(item).center();
                auto *viewport=diff->viewport();
                const QPoint global=viewport->mapToGlobal(pos);
                QMouseEvent press(QEvent::MouseButtonPress,pos,global,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
                QMouseEvent release(QEvent::MouseButtonRelease,pos,global,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
                QApplication::sendEvent(viewport,&press);
                QApplication::sendEvent(viewport,&release);
                return true;
            }
            return false;
        };
        REVIEW(!upload->isEnabled());
        REVIEW(clickValue("Status",1) && !upload->isEnabled());
        REVIEW(clickValue("Notes",2) && !upload->isEnabled());
        REVIEW(clickValue("Notes",1) && upload->isEnabled());
        REVIEW(clickValue("Notes",2) && !upload->isEnabled());
        REVIEW(clickValue("Notes",1) && upload->isEnabled() && batches.size()==2);
        upload->click();
        REVIEW(waitUntil([&]{return status->text().contains("other values are still queued");}));
        REVIEW(db.pendingCount()==1 && batches.size()==3 && db.uploadsHeld() && !upload->isEnabled());
        REVIEW(db.outbox().first().toObject().value("outbox_id")!=conflictOut);
        REVIEW(clickValue("Category",1) && upload->isEnabled());
        upload->click();
        REVIEW(waitUntil([&]{return db.pendingCount()==0 && status->text().contains("Uploaded one value");}));
        REVIEW(batches.size()==4 && db.uploadsHeld());
        REVIEW(backups.entryList({"before-field-upload-*.sqlite3"},QDir::Files).size()==2);
        auto active=record(Store::id(),"TEST-STATUS","tools");
        rows.append(snapshotRow(active,"active-rev"));
        active["status"]="In Use";active["server_rev"]="active-rev";
        REVIEW(db.saveAsset(active));
        auto editable=record(Store::id(),"TEST-FILTER","tools");
        rows.append(snapshotRow(editable,"status-filter-rev"));
        editable["notes"]="Local only until approved";editable["server_rev"]="status-filter-rev";
        REVIEW(db.saveAsset(editable));
        filter->setChecked(true);
        for(auto *b:d->findChildren<QPushButton*>())if(b->text()=="Refresh website"){b->click();break;}
        REVIEW(waitUntil([&]{return table->rowCount()==2 && table->isRowHidden(0) && !table->isRowHidden(1);}));
        REVIEW(table->currentRow()==1 && !upload->isEnabled() && batches.size()==4);
        filter->setChecked(false);
        table->setCurrentCell(0,0);
        REVIEW(!table->isRowHidden(0) && !upload->isEnabled() && diff->rowCount()==0);
        REVIEW(status->text().contains("already maps") && db.pendingCount()==2);
        d->reject();
    });
    for(auto *b:win.findChildren<QPushButton*>())if(b->text()=="Pending changes"){b->click();break;}
    if(ok)qInfo()<<"AssetForge pending-review QA PASS: exact comparisons, refreshed collision, one-row upload, server rejection, backup and local deletion, hold preserved";
    return ok?0:56;
#undef REVIEW
}
}
