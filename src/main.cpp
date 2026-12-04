#include "window.h"
#include "store.h"
#include "runtime_log.h"
#include "label.h"
#include "../tests/sync_ui_smoke.h"
#include <QFile>
#include <QJsonObject>
#include <QJsonDocument>
#include <QSettings>
#include <QApplication>
#include <QIcon>
#include <QMessageBox>
#include <QStyleFactory>
#include <QTemporaryDir>
#include <QDebug>
#include <QDialog>
#include <QComboBox>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QTimer>
#include <QEventLoop>
#include <QStringList>

int main(int argc,char **argv){
    QApplication app(argc,argv);
    if(app.arguments().contains("--qa-sync-safety"))return AssetForgeTests::syncUiSmoke();
    if(app.arguments().contains("--version")){qInfo().noquote()<<"AssetForge 1.0.0";return 0;}
    if(app.arguments().contains("--qa-ql800-printer-alias")){
        QString error;
        if(!Label::qaBridgePrinterAliases(&error)){
            qCritical().noquote()<<"QL-800 queue alias QA FAILED:"<<error;
            return 33;
        }
        qInfo()<<"AssetForge QL-800 queue alias QA PASS: QL800 and QL-800 accepted; other printers rejected";
        return 0;
    }
    if(app.arguments().contains("--qa-ql800-bridge")){
        QString error;
        if(!Label::qaPrintBridgePayload(&error)){
            qCritical().noquote()<<"QL-800 bridge raster QA FAILED:"<<error;
            return 31;
        }
        qInfo()<<"AssetForge AssetForge website bridge QA PASS: both 300-DPI bitplanes, media profiles, no die-cut submission";
        return 0;
    }
    if(app.arguments().contains("--qa-ql800-payload")){
        const auto args=app.arguments();
        const QString profile=args.value(args.indexOf("--qa-ql800-payload")+1);
        QString error;
        const auto payload=Label::qaPrintBridgePayloadForProfile(profile,&error);
        if(payload.isEmpty()){qCritical().noquote()<<error;return 32;}
        QFile file;
        if(!file.open(stdout,QIODevice::WriteOnly)){
            qCritical()<<"Failed to open stdout for label QA payload";
            return 34;
        }
        file.write(QJsonDocument(payload).toJson(QJsonDocument::Compact));
        file.write("\n");
        file.flush();
        return 0;
    }
    if (app.arguments().contains("--qa-label-pdf")) {
        QTemporaryDir temp;
        if(!temp.isValid())return 10;
        // Isolate QA settings from the user's real label preferences.
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
        QSettings settings("AssetForge","AssetForge");
        QJsonObject first{{"asset_tag","AssetForge-000123"},{"website_url","https://assets.example.org/assets/123/"},{"name","Label QA test"},{"location","Test location"}};
        QJsonObject second{{"asset_tag","AssetForge-000124"},{"website_url","https://assets.example.org/assets/124/"},{"name","Second label"},{"location","Test location"}};
        for(const auto &stock:QStringList{"diecut-62x29","continuous-62","continuous-29","a4"}){
            settings.setValue("label_stock",stock);
            settings.setValue("label_length_mm",75);
            settings.setValue("label_width_mm",62);
            settings.setValue("label_height_mm",29);
            settings.setValue("label_copies",2); // Legacy preference ignored.
            settings.sync();
            if(settings.status()!=QSettings::NoError)return 13;
            const QString path=temp.filePath("label-"+stock+".pdf");
            QString error;
            if(!Label::pdfToPath(QList<QJsonObject>{first,second},path,&error)){
                qCritical().noquote()<<"Label PDF QA FAILED for"<<stock<<":"<<error;return 11;
            }
            QFile pdf(path);
            if(!pdf.open(QIODevice::ReadOnly)||pdf.size()<1024||pdf.read(5)!="%PDF-"){
                qCritical()<<"Label PDF QA FAILED: invalid PDF"<<stock;return 12;
            }
        }
        qInfo()<<"AssetForge label PDF QA PASS: four stock types and two assets (legacy copy preference ignored)";
        return 0;
    }
    if (app.arguments().contains("--qa-label-dialog")) {
        QTemporaryDir temp;
        if(!temp.isValid())return 20;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
        QSettings settings("AssetForge","AssetForge");
        settings.setValue("label_stock","continuous-62");
        settings.setValue("label_length_mm",75);
        settings.setValue("label_auto_cut",true);
        settings.setValue("label_qr_scale_pct",100);
        settings.setValue("label_copies",2); // Stale preference must not be reused.
        settings.sync();
        if(settings.status()!=QSettings::NoError)return 22;
        bool inspected=false;
        QStringList failures;
        const auto check=[&](const QString &what,bool ok){
            if(!ok)failures.append(what);
        };
        // The dialog is modal: inspect and reject it after the event loop
        // has displayed it. Each setting is checked independently so a
        // regression identifies the exact media/UI state that failed.
        QTimer::singleShot(30,[&](){
            QDialog *dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog){failures<<"modal dialog not active";return;}
            inspected=true;
            auto *stock=dialog->findChild<QComboBox*>("AssetLabelMedia");
            auto *width=dialog->findChild<QDoubleSpinBox*>("AssetLabelWidth");
            auto *height=dialog->findChild<QDoubleSpinBox*>("AssetLabelHeight");
            auto *length=dialog->findChild<QDoubleSpinBox*>("AssetLabelCutLength");
            auto *spacing=dialog->findChild<QDoubleSpinBox*>("AssetLabelA4Spacing");
            auto *copies=dialog->findChild<QSpinBox*>("AssetLabelCopies");
            auto *qr=dialog->findChild<QSpinBox*>("AssetLabelQrScale");
            auto *autoCut=dialog->findChild<QCheckBox*>("AssetLabelAutoCut");
            if(!stock||!width||!height||!length||!spacing||!copies||!qr||!autoCut){
                failures<<"missing stock/dimensions/spacing/copies/QR/auto-fit widget";
                dialog->reject();return;
            }
            check("default copy count is not one",copies->value()==1);
            check("default automatic QR is not 100%",qr->value()==100);
            check("auto-fit not enabled",autoCut->isChecked());
            auto choose=[&](const char *value){
                const int i=stock->findData(QString::fromLatin1(value));
                if(i<0){failures<<QString("media preset missing: %1").arg(value);return false;}
                stock->setCurrentIndex(i);
                QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
                return true;
            };
            if(choose("continuous-29")){
                check("29mm width did not update",qAbs(width->value()-29)<0.01);
                check("29mm auto-cut length not compact",height->value()>20 && height->value()<75);
                check("A4 spacing shown for continuous roll",!spacing->isVisible());
                autoCut->setChecked(false);
                length->setValue(90);
                QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
                check("manual cut length did not update height",qAbs(height->value()-90)<0.01);
                check("manual cut length control is hidden",length->isVisible());
            }
            if(choose("diecut-62x29")){
                check("die-cut width incorrect",qAbs(width->value()-62)<0.01);
                check("die-cut height incorrect",qAbs(height->value()-29)<0.01);
                check("cut-length control shown for die-cut",!length->isVisible());
                check("A4 spacing shown for die-cut",!spacing->isVisible());
            }
            qr->setValue(120);
            check("QR size adjustment not applied",qr->value()==120);
            dialog->reject();
        });
        QString error;
        QJsonObject first{{"asset_tag","AssetForge-000123"},{"website_url","https://assets.example.org/assets/123/"},{"name","Label QA test"}};
        const bool printed=Label::print(QList<QJsonObject>{first},nullptr,false,&error);
        check("label was submitted despite cancelling dialog",!printed);
        check("modal dialog never inspected",inspected);
        if(!failures.isEmpty()){
            qCritical().noquote()<<"AssetForge label dialog QA FAILED:"<<failures.join("; ");
            return 21;
        }
        qInfo()<<"AssetForge label UI QA PASS: copy=1, automatic QR, 29mm/62mm presets, hidden A4 and manual cut-length controls";
        return 0;
    }
    if (app.arguments().contains("--qa-pending-review-ui")) return AssetForgeTests::pendingReviewSmoke();
    if (app.arguments().contains("--qa-auto-sync-ui")) {
        QTemporaryDir temp;
        if(!temp.isValid())return 50;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
        Store probe(temp.path()+"/sync-test.sqlite");
        QString error;
        if(!probe.open(&error)){qCritical().noquote()<<error;return 51;}
        MainWindow testWindow(probe);
        bool periodic=false,debounced=false;
        for(auto *timer:testWindow.findChildren<QTimer*>()){
            if(timer->interval()==60000 && timer->isActive() && !timer->isSingleShot())periodic=true;
            if(timer->interval()==1800 && timer->isSingleShot())debounced=true;
        }
        if(!periodic || !debounced){
            qCritical()<<"AssetForge auto sync GUI QA FAILED: periodic"<<periodic<<"debounced"<<debounced;
            return 52;
        }
        qInfo()<<"AssetForge automatic sync GUI QA PASS: startup connection, periodic retry, coalesced edit sync timers";
        return 0;
    }
    if (app.arguments().contains("--smoke-test")) {
        QTemporaryDir temp;
        if (!temp.isValid()) { qCritical() << "Smoke test: temporary directory unavailable"; return 3; }
        Store probe(temp.path()+"/smoke.sqlite");
        QString error;
        if (!probe.open(&error)) { qCritical().noquote() << "Smoke test: SQLite initialization failed:" << error; return 4; }
        qInfo() << "AssetForge smoke test PASS: Qt platform" << QGuiApplication::platformName() << "and SQLite";
        return 0;
    }
    QString logError;
    if (!RuntimeLog::start(&logError)) qWarning().noquote() << "Unable to start persistent runtime logging:" << logError;
    RuntimeLog::event("startup", "begin version=1.0.0");
    app.setApplicationName("AssetForge");app.setOrganizationName("AssetForge");app.setApplicationVersion("1.0.0");
    app.setWindowIcon(QIcon(":/icon.png"));
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    app.setStyleSheet(R"(
        QMainWindow,QWidget { background:#151922; color:#e4eaf4; }
        QWidget#Sidebar { background:#0f131b; }
        QListWidget { background:#0f131b; border:0; color:#cbd6e6; outline:0; }
        QListWidget::item { padding:12px 14px; border-radius:8px; }
        QListWidget::item:selected { background:#253957; color:#fff; }
        QLineEdit,QPlainTextEdit,QComboBox,QDateEdit,QDoubleSpinBox,QSpinBox,QTableWidget { background:#202632; color:#f1f5fb; border:1px solid #3c4658; border-radius:6px; padding:6px; selection-background-color:#355e95; }
        QTableWidget { gridline-color:#2c3545; padding:0px; }
        QHeaderView::section { background:#243044; color:#e9f0ff; border:0; padding:9px; }
        QPushButton { background:#2a4160; color:white; border:1px solid #4a6283; border-radius:7px; padding:8px 13px; }
        QPushButton:hover { background:#365b87; }
        QPushButton:disabled { background:#232937; color:#738096; }
        QLabel#PageTitle {font-size:24px;font-weight:700;}
        QLabel#Subheading {color:#9daec6;}
        QLabel#SyncBadge {background:#1c2c42;border:1px solid #395174;border-radius:8px;padding:9px;color:#d3e5ff;}
        QScrollBar:vertical {background:#151922;width:12px;}
        QScrollBar::handle:vertical {background:#455169;border-radius:4px;min-height:28px;}
    )");
    Store store;QString error;
    if(!store.open(&error)){
        RuntimeLog::event("database-open", "failed");
        qCritical().noquote() << "database-error:" << error;
        QMessageBox::critical(nullptr,"AssetForge database error",error+"\n\nDatabase: "+store.path());return 2;
    }
    RuntimeLog::event("database-open", "success");
    MainWindow window(store);window.show();
    RuntimeLog::event("gui", "started");
    const int code=app.exec();
    RuntimeLog::event("shutdown", QString::number(code));
    return code;
}
