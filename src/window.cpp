#include "window.h"
#include "label.h"
#include "credential_store.h"
#include "runtime_log.h"
#include <QComboBox>
#include <QCloseEvent>
#include <QDate>
#include <QDateEdit>
#include <QCheckBox>
#include <QCompleter>
#include <QFileInfo>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QIcon>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSet>
#include <QSignalBlocker>
#include <functional>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>
#include <QScrollArea>
#include <QStatusBar>
#include <QSaveFile>
#include <QSysInfo>
#include <QTextStream>
#include <QDateTime>
#include <QSqlDatabase>
#include <QDir>
#include <QTimer>
#include <QProcess>
#include <QStandardPaths>

namespace {
QPushButton *action(const QString &name,const QString &icon,QWidget *parent=nullptr){
    auto *b=new QPushButton(QIcon::fromTheme(icon),name,parent);b->setMinimumHeight(36);return b;
}
QLabel *title(const QString &txt){auto *l=new QLabel(txt);l->setObjectName("PageTitle");return l;}
QLabel *subtitle(const QString &txt){auto *l=new QLabel(txt);l->setObjectName("Subheading");l->setWordWrap(true);return l;}
QString kindName(const QString &kind){
    static const QMap<QString,QString> labels={{"assets","Assets"},{"inspection","Prestart inspections"},{"fault","Faults"},{"work_order","Work orders"},{"service","Service history"},{"document","Documents"},{"release","Isolation history"}};
    return labels.value(kind,kind);
}
QLineEdit *line(QFormLayout *f,const QString &label,const QString &value={}){
    auto *e=new QLineEdit(value);e->setClearButtonEnabled(true);f->addRow(label,e);return e;
}
}

MainWindow::MainWindow(Store &store,QWidget *parent):QMainWindow(parent),store_(store){
    setWindowTitle("AssetForge 1.0.0 — Asset Register");
    resize(1420,860);setMinimumSize(770,520);
    // Everything below is asynchronous: no network activity blocks the UI.
    autoSyncTimer_=new QTimer(this);
    autoSyncTimer_->setObjectName("AutoSyncTimer");autoSyncTimer_->setInterval(60000);
    connect(autoSyncTimer_,&QTimer::timeout,this,[this]{
        if(!websiteConfigured())return;
        if(remoteChecked_)syncNow(true);
        else if(!connectionCheckInFlight_)testConnection(true);
    });
    editSyncTimer_=new QTimer(this);
    editSyncTimer_->setSingleShot(true);
    editSyncTimer_->setInterval(1800);
    connect(editSyncTimer_,&QTimer::timeout,this,[this]{syncNow(true);});
    credentialCheckTimer_=new QTimer(this);
    credentialCheckTimer_->setSingleShot(true);
    credentialCheckTimer_->setInterval(1500);
    connect(credentialCheckTimer_,&QTimer::timeout,this,[this]{
        if(websiteConfigured())testConnection(true);
    });
    setup();refreshAll();
    autoSyncTimer_->start();
}
void MainWindow::setup(){
    auto *root=new QWidget;setCentralWidget(root);auto *h=new QHBoxLayout(root);h->setContentsMargins(0,0,0,0);h->setSpacing(0);
    sidebar_=new QListWidget;sidebar_->setObjectName("Sidebar");sidebar_->setFixedWidth(218);sidebar_->setIconSize(QSize(22,22));
    h->addWidget(sidebar_);stack_=new QStackedWidget;h->addWidget(stack_,1);
    const QList<QPair<QString,QString>> choices={
        {"overview","view-dashboard"},{"assets","package-x-generic"},{"inspection","dialog-ok-apply"},
        {"fault","dialog-warning"},{"work_order","applications-engineering"},
        {"service","preferences-system"},{"document","folder-documents"},{"release","security-high"},{"sync","network-server"}
    };
    for(const auto &entry:choices){
        const QString kind=entry.first;auto *item=new QListWidgetItem(QIcon::fromTheme(entry.second),kind=="overview"?"Overview":kind=="sync"?"Website connection":kindName(kind));
        item->setData(Qt::UserRole,kind);sidebar_->addItem(item);
        if(kind=="overview")stack_->addWidget(createDashboard());
        else if(kind=="sync")stack_->addWidget(createSync());
        else stack_->addWidget(createRegister(kind,kindName(kind)));
    }
    connect(sidebar_,&QListWidget::currentRowChanged,this,[this](int idx){
        if(idx>=0){stack_->setCurrentIndex(idx);const QString kind=sidebar_->item(idx)->data(Qt::UserRole).toString();
            if(kind=="overview")refreshAll();else if(pages_.contains(kind))refresh(kind);
        }
    });
    sidebar_->setCurrentRow(0);
    statusBar()->showMessage("Local database: "+store_.path());
}
QWidget *MainWindow::createDashboard(){
    auto *root=new QWidget;auto *v=new QVBoxLayout(root);v->setContentsMargins(28,26,28,20);v->setSpacing(18);
    v->addWidget(title("AssetForge"));v->addWidget(subtitle("Your asset register is available offline. Website synchronisation is optional and never required for local records."));
    overview_=new QLabel;overview_->setMinimumHeight(100);overview_->setWordWrap(true);
    overview_->setStyleSheet("background:#222d3d;border:1px solid #35445a;border-radius:12px;padding:20px;font-size:16px;");
    v->addWidget(overview_);
    auto *statusRow=new QHBoxLayout;
    syncBadge_=subtitle("Local only");syncBadge_->setObjectName("SyncBadge");
    auto *pending=action("Pending changes","view-list-details");
    statusRow->addWidget(syncBadge_,1);statusRow->addWidget(pending);v->addLayout(statusRow);
    connect(pending,&QPushButton::clicked,this,[this]{showPendingChanges();});
    auto *controls=new QHBoxLayout;
    auto *newAsset=action("Add asset","list-add");auto *imp=action("Import CSV","document-import");auto *expo=action("Export CSV","document-export");auto *legacy=action("Import older AssetForge DB","database-import");
    controls->addWidget(newAsset);controls->addWidget(imp);controls->addWidget(expo);controls->addWidget(legacy);controls->addStretch();v->addLayout(controls);
    auto *diagnostics=action("Create diagnostic report","document-save");
    auto *openLogs=action("Open logs folder","folder-open");
    auto *diagnosticControls=new QHBoxLayout;diagnosticControls->addWidget(diagnostics);diagnosticControls->addWidget(openLogs);diagnosticControls->addStretch();v->addLayout(diagnosticControls);
    connect(diagnostics,&QPushButton::clicked,this,[this]{saveDiagnosticReport();});
    connect(openLogs,&QPushButton::clicked,this,[this]{QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(RuntimeLog::path()).absolutePath()));});
    connect(newAsset,&QPushButton::clicked,this,[this]{newRecord("assets");});
    connect(imp,&QPushButton::clicked,this,[this]{importCsv();});
    connect(expo,&QPushButton::clicked,this,[this]{exportCsv();});
    connect(legacy,&QPushButton::clicked,this,[this]{importLegacy();});
    v->addWidget(title("Maintenance and safety"));
    v->addWidget(subtitle("Critical faults isolate equipment immediately. Only an explicit recorded release can return isolated equipment to Available, and only after all critical faults have been resolved."));
    auto *toFaults=action("Open faults","dialog-warning");auto *toOrders=action("Open work orders","applications-engineering");
    auto *r=new QHBoxLayout;r->addWidget(toFaults);r->addWidget(toOrders);r->addStretch();v->addLayout(r);
    connect(toFaults,&QPushButton::clicked,this,[this]{switchTo("fault");});
    connect(toOrders,&QPushButton::clicked,this,[this]{switchTo("work_order");});
    v->addStretch();
    v->addWidget(subtitle("This version stores local data independently. AssetForge website integration requires a compatible, authorised Django API; the app will not guess internal endpoints or write directly to PostgreSQL."));
    return root;
}
QWidget *MainWindow::createRegister(const QString &kind,const QString &label){
    auto *root=new QWidget;auto *v=new QVBoxLayout(root);v->setContentsMargins(24,22,24,16);v->setSpacing(11);
    v->addWidget(title(label));
    auto *bar=new QHBoxLayout;auto *search=new QLineEdit;search->setPlaceholderText("Search "+label.toLower()+"...");search->setMinimumHeight(37);
    auto *add=action("New","list-add");auto *edit=action("Edit","document-edit");auto *archive=action("Archive","user-trash");
    bar->addWidget(search,2);bar->addWidget(add);bar->addWidget(edit);bar->addWidget(archive);v->addLayout(bar);
    auto *table=new QTableWidget;table->setSelectionBehavior(QAbstractItemView::SelectRows);table->setSelectionMode(kind=="assets"?QAbstractItemView::ExtendedSelection:QAbstractItemView::SingleSelection);table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setStretchLastSection(true);table->verticalHeader()->setVisible(false);table->setAlternatingRowColors(true);
    v->addWidget(table,1);pages_[kind]=Page{kind,table,search};
    connect(search,&QLineEdit::textChanged,this,[this,kind]{refresh(kind);});
    connect(add,&QPushButton::clicked,this,[this,kind]{newRecord(kind);});
    connect(edit,&QPushButton::clicked,this,[this,kind]{editRecord(kind);});
    connect(archive,&QPushButton::clicked,this,[this,kind]{archiveRecord(kind);});
    if(kind=="release") {add->hide();edit->hide();archive->hide();search->setPlaceholderText("Search immutable isolation audit trail…");}
    else connect(table,&QTableWidget::itemDoubleClicked,this,[this,kind]{editRecord(kind);});
    if(kind=="assets"){
        auto *tools=new QHBoxLayout;auto *print=action("Print label","document-print");auto *pdf=action("Save label PDF","application-pdf");auto *size=action("Label dimensions","document-properties");
        auto *isolate=action("Isolate","security-high");auto *release=action("Record release","emblem-default");
        tools->addWidget(print);tools->addWidget(pdf);tools->addWidget(size);tools->addWidget(isolate);tools->addWidget(release);tools->addStretch();v->addLayout(tools);
        assetNotice_=new QLabel;
        assetNotice_->setObjectName("AssetNotice");
        assetNotice_->setWordWrap(true);
        assetNotice_->setTextFormat(Qt::PlainText);
        assetNotice_->setVisible(false);
        v->addWidget(assetNotice_);
        connect(print,&QPushButton::clicked,this,[this]{printSelected(false);});
        connect(pdf,&QPushButton::clicked,this,[this]{printSelected(true);});
        connect(size,&QPushButton::clicked,this,[this]{configureLabel();});
        connect(isolate,&QPushButton::clicked,this,[this]{doIsolation(true);});
        connect(release,&QPushButton::clicked,this,[this]{doIsolation(false);});
    }
    if(kind=="document")v->addWidget(subtitle("Documents are copied into AssetForge's local storage. They are never sent to the website by general record synchronisation."));
    return root;
}
QWidget *MainWindow::createSync(){
    auto *content=new QWidget;auto *root=new QScrollArea;root->setWidgetResizable(true);root->setFrameShape(QFrame::NoFrame);root->setWidget(content);auto *v=new QVBoxLayout(content);v->setContentsMargins(30,25,30,20);v->setSpacing(15);
    v->addWidget(title("AssetForge website connection"));
    v->addWidget(subtitle("Automatic background sync on startup, after local changes and every minute. Sync now is optional. The offline database stays available during outages; no success/progress pop-ups."));
    auto *form=new QFormLayout;QSettings settings("AssetForge","AssetForge");
    remoteUrl_=new QLineEdit(settings.value("server_url",QString()).toString());remoteUrl_->setPlaceholderText("https://assets.example.org");
    remoteToken_=new QLineEdit;remoteToken_->setEchoMode(QLineEdit::Password);
    remoteToken_->setPlaceholderText("Saved securely in KDE Wallet when available");
    remoteUrl_->setObjectName("WebsiteUrl");remoteToken_->setObjectName("WebsiteToken");
    rememberToken_=new QCheckBox("Remember API token securely in KDE Wallet / Secret Service");
    rememberToken_->setChecked(true);rememberToken_->setObjectName("RememberWebsiteToken");
    localOnly_=new QCheckBox("Work locally (pause website connection and sync)");
    localOnly_->setObjectName("WebsitePaused");localOnly_->setChecked(settings.value("website_paused",false).toBool());
    form->addRow("Website",remoteUrl_);form->addRow("API token",remoteToken_);
    form->addRow(QString(),rememberToken_);form->addRow(QString(),localOnly_);v->addLayout(form);
    auto *bar=new QHBoxLayout;auto *check=action("Test connection","network-connect");
    auto *loadSaved=action("Load saved token","document-open");
    auto *forget=action("Forget saved token","edit-clear");
    syncButton_=action("Sync now","view-refresh");syncButton_->setEnabled(false);
    bar->addWidget(check);bar->addWidget(syncButton_);
    bar->addWidget(loadSaved);bar->addWidget(forget);bar->addStretch();v->addLayout(bar);
    auto *pending=action("Pending changes","view-list-details");v->addWidget(pending,0,Qt::AlignLeft);
    connect(pending,&QPushButton::clicked,this,[this]{showPendingChanges();});
    syncStatus_=subtitle(localOnly_->isChecked()?"Local only. Website sync is paused.":"Checking for a saved connection…");syncStatus_->setTextFormat(Qt::PlainText);v->addWidget(syncStatus_);
    v->addWidget(subtitle("Requires the optional AssetForge API bridge on the AssetForge website and a dedicated per-user token. Website prestart checklists, asset release, assignments and documents remain managed on the website. Pending edits are always retained if the server rejects them."));
    v->addStretch();
    connect(check,&QPushButton::clicked,this,[this]{testConnection(false);});
    connect(syncButton_,&QPushButton::clicked,this,[this]{syncNow(false);});
    connect(localOnly_,&QCheckBox::toggled,this,[this](bool paused){
        QSettings("AssetForge","AssetForge").setValue("website_paused",paused);
        remoteChecked_=false;endpoint_.clear();syncButton_->setEnabled(false);
        credentialCheckTimer_->stop();editSyncTimer_->stop();clearSyncWarning();
        if(websiteConfigured()){setWebsiteStatus("Checking website connection…");credentialCheckTimer_->start(100);}
        else setWebsiteStatus("Local only. Website sync is paused or not configured.");
        refreshAll();
    });
    connect(remoteUrl_,&QLineEdit::textChanged,this,[this]{
        remoteChecked_=false;endpoint_.clear();syncButton_->setEnabled(false);
        clearSyncWarning();tokenLoadedFromWallet_=false;
        credentialCheckTimer_->stop();editSyncTimer_->stop();
        remoteToken_->clear(); // Never send a token to a different website hostname.
    });
    connect(remoteToken_,&QLineEdit::textChanged,this,[this]{
        remoteChecked_=false;endpoint_.clear();syncButton_->setEnabled(false);
        clearSyncWarning();tokenLoadedFromWallet_=false;
        if(!websiteConfigured()){
            credentialCheckTimer_->stop();editSyncTimer_->stop();
            setWebsiteStatus("Local only. Website sync is paused or not configured.");
        }else credentialCheckTimer_->start();
        refreshAll();
    });
    connect(loadSaved,&QPushButton::clicked,this,[this]{
        QString token,error;
        if(CredentialStore::load(remoteUrl_->text().trimmed(),&token,&error)){
            remoteToken_->setText(token);tokenLoadedFromWallet_=true;
            setWebsiteStatus(websiteConfigured()?"Saved token loaded. Connecting automatically…":"Saved token loaded. Website sync is paused.");
        }else setWebsiteStatus("No saved token available or wallet locked: "+error);
    });
    connect(forget,&QPushButton::clicked,this,[this]{
        QString error;
        if(CredentialStore::remove(remoteUrl_->text().trimmed(),&error)){
            remoteToken_->clear();remoteChecked_=false;endpoint_.clear();syncButton_->setEnabled(false);
            credentialCheckTimer_->stop();editSyncTimer_->stop();
            setWebsiteStatus("Saved token forgotten. Automatic sync is paused until a new connection is configured.");
        }else setWebsiteStatus("Could not remove saved token: "+error);
    });
    // Read the saved token without a synchronous QProcess wait on the GUI thread.
    // Do not retain tokens in QSettings or include them in diagnostic logs.
    QTimer::singleShot(0,this,[this]{
        if(!CredentialStore::available()){
            setWebsiteStatus("No secure token store available. Enter the API token to enable automatic sync; it will not be saved in plaintext.");
            return;
        }
        const QString url=remoteUrl_->text().trimmed();
        auto *wallet=new QProcess(this);
        wallet->setProgram(QStandardPaths::findExecutable("secret-tool"));
        wallet->setArguments({"lookup","application","assetforge","server",url});
        wallet->setProcessChannelMode(QProcess::SeparateChannels);
        connect(wallet,&QProcess::finished,this,[this,wallet,url](int code,QProcess::ExitStatus state){
            QByteArray token=wallet->readAllStandardOutput();
            if(code==0 && state==QProcess::NormalExit && !token.trimmed().isEmpty()
                && remoteUrl_->text().trimmed()==url && remoteToken_->text().isEmpty()){
                remoteToken_->setText(QString::fromUtf8(token).trimmed());
                tokenLoadedFromWallet_=true;
                setWebsiteStatus(websiteConfigured()?"Saved token loaded. Connecting and syncing automatically…":"Saved token loaded. Website sync is paused.");
            }else if(remoteToken_->text().isEmpty()){
                setWebsiteStatus("Local only. Add an API token to enable website sync.");
            }
            token.fill('\0');
            wallet->deleteLater();
        });
        connect(wallet,&QProcess::errorOccurred,this,[wallet](QProcess::ProcessError){
            wallet->deleteLater();
        });
        wallet->start();
        QTimer::singleShot(15000,wallet,[wallet]{
            if(wallet->state()!=QProcess::NotRunning)wallet->kill();
        });
    });
    return root;
}
void MainWindow::switchTo(const QString &kind){for(int row=0;row<sidebar_->count();++row)if(sidebar_->item(row)->data(Qt::UserRole).toString()==kind){sidebar_->setCurrentRow(row);break;}}
void MainWindow::refreshAll(){for(const QString &kind:pages_.keys())refresh(kind);
    if(overview_){int count=store_.assets().size(),critical=0,isolated=0;for(const auto &a:store_.assets())if(a.value("status").toString()=="Isolated")++isolated;
        for(const auto &f:store_.activities("fault"))if(f.value("severity")=="Critical" && f.value("status")!="Resolved" && f.value("status")!="Closed")++critical;
        overview_->setText(QString("%1 assets     •     %2 isolated     •     %3 unresolved critical faults     •     %4 offline changes awaiting sync").arg(count).arg(isolated).arg(critical).arg(store_.pendingCount()));}
}
void MainWindow::refresh(const QString &kind){
    if(!pages_.contains(kind))return;auto &page=pages_[kind];
    const bool isAsset=kind=="assets";
    const QStringList columns=isAsset?QStringList{"ID","Tag","Name","Category","Location","Assigned to","Status","Service due"}:
        QStringList{"ID","Asset","Title","Status","Severity","Date","Summary"};
    auto records=isAsset?store_.assets(page.search->text()):store_.activities(kind,page.search->text());
    page.table->setUpdatesEnabled(false);page.table->clear();page.table->setRowCount(records.size());page.table->setColumnCount(columns.size());page.table->setHorizontalHeaderLabels(columns);
    QMap<QString,QString> tags;for(const auto &a:store_.assets())tags[a.value("id").toString()]=a.value("asset_tag").toString();
    for(int row=0;row<records.size();++row){const auto &obj=records[row];QStringList data;
        if(isAsset)data={obj.value("id").toString(),obj.value("asset_tag").toString(),obj.value("name").toString(),obj.value("category").toString(),obj.value("location").toString(),obj.value("assigned_to").toString(),obj.value("status").toString(),obj.value("service_due").toString()};
        else data={obj.value("id").toString(),tags.value(obj.value("asset_id").toString(),"(archived)"),obj.value("title").toString(),obj.value("status").toString(),obj.value("severity").toString(),obj.value("when_date").toString(),obj.value("summary").toString()};
        for(int col=0;col<data.size();++col){auto *item=new QTableWidgetItem(data[col]);item->setFlags(Qt::ItemIsEnabled|Qt::ItemIsSelectable);page.table->setItem(row,col,item);}
    }
    page.table->setColumnHidden(0,true);
    page.table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    page.table->horizontalHeader()->setStretchLastSection(true);
    for(int col=1;col<columns.size()-1;++col)page.table->setColumnWidth(col,col==2?190:150);
    page.table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    page.table->setUpdatesEnabled(true);
}
QString MainWindow::selected(const QString &kind) const {
    if(!pages_.contains(kind))return {};
    const auto *table=pages_[kind].table;const int row=table->currentRow();
    auto *item=row>=0?table->item(row,0):nullptr;return item?item->text():QString();
}
void MainWindow::showStoreError(const QString &title){
    qWarning().noquote() << "storage-operation-error:" << store_.lastError();
    QMessageBox::warning(this,title,store_.lastError());
}
QJsonObject MainWindow::editAssetDialog(QJsonObject record,bool *accepted){
    *accepted=false;
    const bool creating=record.isEmpty();
    if(creating){record["id"]=Store::id();record["asset_tag"]=store_.nextAssetTag();}
    QDialog dialog(this);dialog.setWindowTitle(creating?"Create asset":"Edit asset");dialog.resize(665,730);
    auto *outer=new QVBoxLayout(&dialog);
    auto *scroll=new QScrollArea;scroll->setWidgetResizable(true);
    auto *container=new QWidget;auto *form=new QFormLayout(container);
    auto *tag=line(form,"Asset tag *",record.value("asset_tag").toString());
    auto *name=line(form,"Name *",record.value("name").toString());
    tag->setToolTip("Suggested next local number. Website numbering is authoritative after sync. You can edit the tag.");
    auto *category=new QComboBox;category->setEditable(true);
    category->setInsertPolicy(QComboBox::NoInsert);
    category->addItems(store_.categoryOptions());
    category->setCurrentText(record.value("category").toString());
    if (category->completer()) category->completer()->setCaseSensitivity(Qt::CaseInsensitive);
    form->addRow("Category (select or type new)",category);
    QMap<QString,QLineEdit*> fields;
    const QList<QPair<QString,QString>> labels={
        {"manufacturer","Manufacturer"},{"model","Model"},{"serial","Serial number"},
        {"registration","Registration"},{"location","Location"},{"assigned_to","Assigned employee"}
    };
    for(const auto &pair:labels)fields[pair.first]=line(form,pair.second,record.value(pair.first).toString());
    // Native Qt calendar controls. Unchecked dates are stored as blank; no forced default.
    struct OptionalDate { QCheckBox *enabled; QDateEdit *date; };
    auto makeDate=[&](const QString &caption,const QString &stored)->OptionalDate {
        auto *row=new QWidget(&dialog);auto *layout=new QHBoxLayout(row);layout->setContentsMargins(0,0,0,0);
        auto *enabled=new QCheckBox("Set date",row);auto *edit=new QDateEdit(row);
        edit->setCalendarPopup(true);edit->setDisplayFormat("dd/MM/yyyy");edit->setDate(QDate::currentDate());
        const QDate existing=QDate::fromString(stored,Qt::ISODate);
        if(existing.isValid())edit->setDate(existing);
        enabled->setChecked(existing.isValid());edit->setEnabled(existing.isValid());
        QObject::connect(enabled,&QCheckBox::toggled,edit,&QWidget::setEnabled);
        layout->addWidget(enabled);layout->addWidget(edit,1);
        form->addRow(caption,row);return {enabled,edit};
    };
    auto purchase=makeDate("Purchase date",record.value("purchase_date").toString());
    auto service=makeDate("Next service date",record.value("service_due").toString());
    auto *invoiceRow=new QWidget(&dialog);auto *invoiceLayout=new QHBoxLayout(invoiceRow);
    invoiceLayout->setContentsMargins(0,0,0,0);
    auto *invoiceName=new QLineEdit(record.value("purchase_invoice_name").toString());
    invoiceName->setReadOnly(true);invoiceName->setPlaceholderText("No purchase invoice attached");
    auto *browse=action("Choose invoice…","document-open");
    auto *view=action("Open","document-open");
    invoiceLayout->addWidget(invoiceName,1);invoiceLayout->addWidget(browse);invoiceLayout->addWidget(view);
    form->addRow("Purchase invoice",invoiceRow);
    QString chosenInvoice;
    QObject::connect(browse,&QPushButton::clicked,&dialog,[&]{
        const QString path=QFileDialog::getOpenFileName(&dialog,"Select purchase invoice");
        if(!path.isEmpty()){chosenInvoice=path;invoiceName->setText(QFileInfo(path).fileName());}
    });
    QObject::connect(view,&QPushButton::clicked,&dialog,[&]{
        const QString path=chosenInvoice.isEmpty()?record.value("purchase_invoice").toString():chosenInvoice;
        if(QFileInfo(path).isFile())QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        else {invoiceName->setPlaceholderText("No local invoice attached");invoiceName->setFocus();}
    });
    auto *status=new QComboBox;status->addItems({"Available","In Use","Maintenance","Retired","Isolated"});
    status->setCurrentText(record.value("status").toString("Available"));
    status->setEnabled(record.value("status").toString()!="Isolated");
    form->addRow("Status (isolation uses recorded actions)",status);
    auto *description=new QPlainTextEdit(record.value("description").toString());
    description->setMinimumHeight(70);form->addRow("Description",description);
    auto *notes=new QPlainTextEdit(record.value("notes").toString());
    notes->setMinimumHeight(70);form->addRow("Notes",notes);
    scroll->setWidget(container);outer->addWidget(scroll);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);outer->addWidget(buttons);
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,[&]{
        if(tag->text().trimmed().isEmpty()||name->text().trimmed().isEmpty()){
            QMessageBox::warning(&dialog,"Required fields","Asset tag and name are required.");return;
        }
        record["asset_tag"]=tag->text().trimmed();record["name"]=name->text().trimmed();
        record["category"]=category->currentText().trimmed();
        for(auto it=fields.cbegin();it!=fields.cend();++it)record[it.key()]=it.value()->text().trimmed();
        record["purchase_date"]=purchase.enabled->isChecked()?purchase.date->date().toString(Qt::ISODate):QString();
        record["service_due"]=service.enabled->isChecked()?service.date->date().toString(Qt::ISODate):QString();
        record["description"]=description->toPlainText();record["notes"]=notes->toPlainText();
        record["status"]=status->currentText();
        if(!chosenInvoice.isEmpty()) {
            const QFileInfo info(chosenInvoice);
            if(!info.isFile()){
                QMessageBox::warning(&dialog,"Invoice","The selected invoice file is no longer available.");return;
            }
            const QString folder=QFileInfo(store_.path()).absolutePath()+"/invoices/"+record.value("id").toString();
            if(!QDir().mkpath(folder)){
                QMessageBox::warning(&dialog,"Invoice","Cannot create private invoice storage.");return;
            }
            // Invoice storage is private to the desktop account.
            const QString parentFolder=QFileInfo(store_.path()).absolutePath()+"/invoices";
            QFile::setPermissions(parentFolder,QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner);
            QFile::setPermissions(folder,QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner);
            const QString target=folder+"/"+Store::id()+"-"+info.fileName();
            if(!QFile::copy(chosenInvoice,target)){
                QMessageBox::warning(&dialog,"Invoice","Could not copy invoice into local storage.");return;
            }
            QFile::setPermissions(target,QFileDevice::ReadOwner|QFileDevice::WriteOwner);
            record["purchase_invoice"]=target;
            record["purchase_invoice_name"]=info.fileName();
            // Binary documents are deliberately NOT uploaded as part of JSON sync.
        }
        *accepted=true;dialog.accept();
    });
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    dialog.exec();return record;
}
QJsonObject MainWindow::editActivityDialog(const QString &kind,QJsonObject record,bool *accepted){
    *accepted=false;auto list=store_.assets();
    if(list.isEmpty()){statusBar()->showMessage("Create an asset before recording related work.",8000);return record;}
    QDialog dialog(this);dialog.setWindowTitle("Edit "+kindName(kind));dialog.resize(570,550);
    auto *v=new QVBoxLayout(&dialog);auto *form=new QFormLayout;
    auto *assetSelect=new QComboBox;
    for(const auto &a:list)assetSelect->addItem(a.value("asset_tag").toString()+" — "+a.value("name").toString(),a.value("id").toString());
    auto current=assetSelect->findData(record.value("asset_id").toString());if(current>=0)assetSelect->setCurrentIndex(current);
    form->addRow("Asset *",assetSelect);
    auto *name=line(form,"Title *",record.value("title").toString());
    auto *status=new QComboBox;status->setEditable(true);
    if(kind=="inspection")status->addItems({"Passed","Failed","Needs review"});
    else if(kind=="fault")status->addItems({"Open","Investigating","Resolved","Closed"});
    else if(kind=="service")status->addItems({"Scheduled","In progress","Completed"});
    else if(kind=="document")status->addItems({"Current","Superseded"});
    else if(kind=="work_order")status->addItems({"Open","Assigned","In progress","Completed","Closed"});
    else status->addItems({"Isolated","Released"});
    status->setCurrentText(record.value("status").toString(status->itemText(0)));form->addRow("Status",status);
    auto *severity=new QComboBox;severity->setEditable(true);severity->addItems({"Low","Medium","High","Critical"});
    severity->setCurrentText(record.value("severity").toString("Low"));
    if(kind=="fault")form->addRow("Severity",severity);
    auto *when=line(form,"Date (YYYY-MM-DD)",record.value("when_date").toString(QDate::currentDate().toString(Qt::ISODate)));
    auto *summary=line(form,"Summary",record.value("summary").toString());
    auto *details=new QPlainTextEdit(record.value("details").toString());details->setMinimumHeight(110);
    if(kind=="document"){
        auto *pick=action("Choose and copy document…","document-open");form->addRow("Local file",pick);
        connect(pick,&QPushButton::clicked,&dialog,[&]{
            QString path=QFileDialog::getOpenFileName(&dialog,"Choose attachment");
            if(!path.isEmpty())details->setPlainText(path);
        });
    }
    form->addRow(kind=="document"?"Document path":"Details",details);v->addLayout(form);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);v->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,[&]{
        if(name->text().trimmed().isEmpty()){QMessageBox::warning(&dialog,"Title required","Enter a title.");return;}
        if(!when->text().trimmed().isEmpty() && !QDate::fromString(when->text(),Qt::ISODate).isValid()){
            QMessageBox::warning(&dialog,"Date","Use YYYY-MM-DD.");return;
        }
        record["kind"]=kind;record["asset_id"]=assetSelect->currentData().toString();record["title"]=name->text().trimmed();record["status"]=status->currentText();
        record["severity"]=kind=="fault"?severity->currentText():QString();record["summary"]=summary->text();record["when_date"]=when->text().trimmed();
        QString d=details->toPlainText();
        if(kind=="document" && QFileInfo(d).isFile() && d!=record.value("details").toString()){
            const QString folder=QFileInfo(store_.path()).absolutePath()+"/documents";
            if(!QDir().mkpath(folder)){QMessageBox::warning(&dialog,"Document","Cannot create local document directory.");return;}
            QString dest=folder+"/"+Store::id()+"-"+QFileInfo(d).fileName();
            if(!QFile::copy(d,dest)){QMessageBox::warning(&dialog,"Document","Unable to copy the document into local storage.");return;}
            d=dest;
        }
        record["details"]=d;*accepted=true;dialog.accept();
    });
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);dialog.exec();return record;
}
void MainWindow::newRecord(const QString &kind){bool accepted=false;QJsonObject obj=kind=="assets"?editAssetDialog({},&accepted):editActivityDialog(kind,{},&accepted);
    if(!accepted)return;bool ok=kind=="assets"?store_.saveAsset(obj):store_.saveActivity(obj);
    RuntimeLog::event("record-create", ok?"success":"failed");
    if(!ok)showStoreError("Save failed");else scheduleAutomaticSync();refreshAll();
}
void MainWindow::editRecord(const QString &kind){QString identifier=selected(kind);if(identifier.isEmpty())return;
    QJsonObject obj=kind=="assets"?store_.asset(identifier):store_.activity(identifier);bool accepted=false;
    obj=kind=="assets"?editAssetDialog(obj,&accepted):editActivityDialog(kind,obj,&accepted);
    if(!accepted)return;bool ok=kind=="assets"?store_.saveAsset(obj):store_.saveActivity(obj);
    RuntimeLog::event("record-update",ok?"success":"failed");
    if(!ok)showStoreError("Save failed");else scheduleAutomaticSync();refreshAll();
}
void MainWindow::archiveRecord(const QString &kind){QString identifier=selected(kind);if(identifier.isEmpty())return;
    if(QMessageBox::question(this,"Archive record","Archive this record? Archived records are retained in the local database.")!=QMessageBox::Yes)return;
    bool ok=kind=="assets"?store_.archiveAsset(identifier):store_.archiveActivity(identifier);
    RuntimeLog::event("record-archive", ok?"success":"failed");
    if(!ok)showStoreError("Archive blocked");else scheduleAutomaticSync();refreshAll();
}
void MainWindow::showAssetNotice(const QString &message,bool warning,int durationMs){
    if(!assetNotice_)return;
    ++assetNoticeGeneration_;
    const int generation=assetNoticeGeneration_;
    assetNotice_->setText(message);
    assetNotice_->setStyleSheet(warning
       ?"QLabel#AssetNotice { background:#493827; color:#ffdeb1; border:1px solid #966b36; border-radius:6px; padding:9px; }"
       :"QLabel#AssetNotice { background:#203a30; color:#b4f5d1; border:1px solid #427d64; border-radius:6px; padding:9px; }");
    assetNotice_->show();
    if(durationMs>0)QTimer::singleShot(durationMs,this,[this,generation]{
        if(assetNotice_ && generation==assetNoticeGeneration_)assetNotice_->hide();
    });
}
void MainWindow::printSelected(bool pdf){
    if(!pages_.contains("assets"))return;
    const auto *table=pages_["assets"].table;
    QList<QJsonObject> selectedAssets;
    const auto rows=table->selectionModel()->selectedRows();
    for(const auto &index:rows){
        const auto *item=table->item(index.row(),0);
        if(!item)continue;
        const QJsonObject asset=store_.asset(item->text());
        if(!asset.isEmpty())selectedAssets.append(asset);
    }
    if(selectedAssets.isEmpty()){
        const QString currentId=selected("assets");
        if(!currentId.isEmpty()){
            const auto one=store_.asset(currentId);
            if(!one.isEmpty())selectedAssets.append(one);
        }
    }
    if(selectedAssets.isEmpty()){
        showAssetNotice("Select one or more asset rows before printing or saving labels.",true,9000);
        RuntimeLog::event(pdf?"label-pdf":"label-print","no-selection");return;
    }
    QString error;
    if(!Label::print(selectedAssets,this,pdf,&error)){
        if(!error.isEmpty()){
            RuntimeLog::event(pdf?"label-pdf":"label-print","failed");
            // A missing website link is a data/setup condition, not a reason
            // to block the user's work with a modal dialog.
            if(error.contains("no verified AssetForge website link",Qt::CaseInsensitive)){
                showAssetNotice("QR link not available for this asset yet. Automatic sync is running when connected; the website must have an asset record first.",true,0);
            }else QMessageBox::warning(this,pdf?"PDF export failed":"Print failed",error);
        }else RuntimeLog::event(pdf?"label-pdf":"label-print","cancelled");
        return;
    }
    RuntimeLog::event(pdf?"label-pdf":"label-print",pdf?"pdf-file-verified":"bridge-accepted-not-physically-verified");
    if(pdf)showAssetNotice("Label PDF saved successfully.",false,6000);
    else showAssetNotice("Label job accepted by the printer bridge. Check the QL-800 for physical output.",false,6000);
}

void MainWindow::configureLabel(){
    QSettings settings("AssetForge","AssetForge");
    QDialog dialog(this);
    dialog.setWindowTitle("AssetForge — Label stock and layout");
    dialog.resize(510,420);
    auto *outer=new QVBoxLayout(&dialog);
    auto *form=new QFormLayout;
    auto *stock=new QComboBox;
    stock->addItem("Die-cut · 62 × 29 mm", "diecut-62x29");
    stock->addItem("Continuous · 62 mm black/red (DK-22251)", "continuous-62");
    stock->addItem("Continuous · 29 mm black (DK-22210)", "continuous-29");
    stock->addItem("Custom label / roll", "custom");
    stock->addItem("A4 · multiple labels on a sheet", "a4");
    auto *width=new QDoubleSpinBox;
    auto *height=new QDoubleSpinBox;
    auto *length=new QDoubleSpinBox;
    auto *gap=new QDoubleSpinBox;
    for(auto *spin:{width,height,length,gap}){
        spin->setDecimals(1);spin->setRange(1,2000);spin->setSuffix(" mm");
    }
    gap->setRange(0,100);
    width->setValue(settings.value("label_width_mm",62).toDouble());
    height->setValue(settings.value("label_height_mm",29).toDouble());
    length->setValue(settings.value("label_length_mm",70).toDouble());
    gap->setValue(settings.value("label_gap_mm",2).toDouble());
    auto *qrScale=new QSpinBox;
    qrScale->setRange(50,160);qrScale->setSingleStep(10);qrScale->setSuffix(" %");
    qrScale->setValue(settings.value("label_qr_scale_pct",100).toInt());
    auto *scale=new QSpinBox;
    scale->setRange(25,300);scale->setSuffix(" %");
    scale->setValue(settings.value("label_text_scale",100).toInt());
    const int initial=stock->findData(settings.value("label_stock","diecut-62x29").toString());
    stock->setCurrentIndex(initial<0?0:initial);
    form->addRow("Paper / roll",stock);
    form->addRow("Label width",width);
    form->addRow("Label height",height);
    form->addRow("Cut length",length);
    form->addRow("A4 spacing",gap);
    form->addRow("QR size (auto = 100%)",qrScale);
    form->addRow("Text size",scale);
    auto *help=new QLabel;
    help->setWordWrap(true);help->setTextFormat(Qt::PlainText);
    outer->addLayout(form);outer->addWidget(help);
    const auto update=[&]{
        const QString type=stock->currentData().toString();
        const bool continuous=type.startsWith("continuous-");
        const bool custom=type=="custom" || type=="a4";
        if(type=="diecut-62x29"){
            width->setValue(62);height->setValue(29);
        }else if(type=="continuous-62"){
            width->setValue(62);height->setValue(length->value());
        }else if(type=="continuous-29"){
            width->setValue(29);height->setValue(length->value());
        }
        width->setReadOnly(!custom);height->setReadOnly(!custom);
        form->setRowVisible(length,continuous);
        form->setRowVisible(gap,type=="a4");
        if(continuous)
            help->setText("Selected roll width sets label width. Cut length sets label height. QR size adapts automatically; 100% is recommended.");
        else if(type=="a4")
            help->setText("A4 sheets arrange multiple labels of the chosen size and spacing. This is not a QL-800 roll setting.");
        else help->setText("The label preview, printed output and PDF use the same layout. QR size adjusts automatically.");
    };
    QObject::connect(stock,QOverload<int>::of(&QComboBox::currentIndexChanged),&dialog,[&](int){update();});
    QObject::connect(length,QOverload<double>::of(&QDoubleSpinBox::valueChanged),&dialog,[&](double){update();});
    update();
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);
    outer->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if(dialog.exec()!=QDialog::Accepted)return;
    settings.setValue("label_stock",stock->currentData().toString());
    settings.setValue("label_width_mm",width->value());
    settings.setValue("label_height_mm",height->value());
    settings.setValue("label_length_mm",length->value());
    settings.setValue("label_gap_mm",gap->value());
    settings.setValue("label_qr_scale_pct",qrScale->value());
    settings.setValue("label_text_scale",scale->value());
    // Do not persist copy count: every new print job starts at one.
    settings.sync();
    RuntimeLog::event("label-settings",settings.status()==QSettings::NoError?"saved":"failed");
    if(settings.status()!=QSettings::NoError)
        QMessageBox::warning(this,"Label settings","Unable to save label settings.");
}
void MainWindow::importCsv(){QString file=QFileDialog::getOpenFileName(this,"Import asset CSV",QString(),"CSV files (*.csv);;All files (*)");if(file.isEmpty())return;
    int added=0,skipped=0;const bool ok=store_.importCsv(file,&added,&skipped);
    RuntimeLog::event("csv-import",ok?"success":"failed");
    if(!ok)showStoreError("CSV import failed");
    else {statusBar()->showMessage(QString("Imported %1 assets; skipped %2. Automatic sync queued.").arg(added).arg(skipped),7000);scheduleAutomaticSync();}refreshAll();
}
void MainWindow::exportCsv(){QString file=QFileDialog::getSaveFileName(this,"Export asset CSV","assetforge-assets.csv","CSV files (*.csv)");
    if(file.isEmpty())return;const bool ok=store_.exportCsv(file);
    RuntimeLog::event("csv-export",ok?"success":"failed");
    if(!ok)QMessageBox::warning(this,"CSV export","Could not save the CSV file.");
}
void MainWindow::importLegacy(){QString defaultFile=QDir::homePath()+"/.local/share/assetforge/assets.db";
    QString file=QFileDialog::getOpenFileName(this,"Import old AssetForge SQLite database",defaultFile,"SQLite (*.db *.sqlite *.sqlite3);;All files (*)");
    if(file.isEmpty())return;int imported=0;QString message;
    const bool ok=store_.importLegacy(file,&imported,&message);
    RuntimeLog::event("legacy-import",ok?"success":"failed");
    if(!ok)showStoreError("Legacy import failed");else {statusBar()->showMessage(message,7000);scheduleAutomaticSync();}
    refreshAll();
}
void MainWindow::doIsolation(bool isolate){const QString id=selected("assets");if(id.isEmpty())return;
    bool ok=false;QString operatorName=QInputDialog::getText(this,isolate?"Isolate asset":"Release asset","Operator / supervisor name",QLineEdit::Normal,{},&ok);
    if(!ok)return;QString reason=QInputDialog::getMultiLineText(this,isolate?"Isolate asset":"Release asset","Reason and actions taken",{},&ok);
    if(!ok)return;const bool success=store_.setIsolation(id,isolate,operatorName,reason);
    RuntimeLog::event(isolate?"isolate":"release",success?"success":"failed");
    if(!success)showStoreError("Operation blocked");else scheduleAutomaticSync();refreshAll();
}
QString MainWindow::apiBase() const {QUrl url=QUrl::fromUserInput(remoteUrl_->text().trimmed());
    if(url.scheme()!="https" && !(url.scheme()=="http" && (url.host()=="localhost" || url.host()=="127.0.0.1")))return {};
    url.setPath("/api/assetforge/v1/");url.setQuery(QString());url.setFragment(QString());return url.toString();
}
void MainWindow::saveCredentialAsync(const QString &server,const QString &token){
    if(walletSaveInFlight_ || server.isEmpty() || token.isEmpty() || !CredentialStore::available())return;
    walletSaveInFlight_=true;
    auto *wallet=new QProcess(this);
    wallet->setProgram(QStandardPaths::findExecutable("secret-tool"));
    wallet->setArguments({"store","--label","AssetForge AssetForge API token",
                          "application","assetforge","server",server});
    wallet->setProcessChannelMode(QProcess::SeparateChannels);
    connect(wallet,&QProcess::started,this,[wallet,token]{
        QByteArray bytes=token.toUtf8();bytes.append('\n');
        wallet->write(bytes);wallet->closeWriteChannel();bytes.fill('\0');
    });
    connect(wallet,&QProcess::finished,this,[this,wallet,server,token](int code,QProcess::ExitStatus state){
        walletSaveInFlight_=false;
        if(code==0 && state==QProcess::NormalExit){
            if(remoteUrl_->text().trimmed()==server && remoteToken_->text()==token)
                tokenLoadedFromWallet_=true;
        }else RuntimeLog::event("wallet","save-unavailable");
        wallet->deleteLater();
    });
    connect(wallet,&QProcess::errorOccurred,this,[this,wallet](QProcess::ProcessError){
        walletSaveInFlight_=false;
        RuntimeLog::event("wallet","save-unavailable");
        wallet->deleteLater();
    });
    wallet->start();
    QTimer::singleShot(15000,wallet,[wallet]{
        if(wallet->state()!=QProcess::NotRunning)wallet->kill();
    });
}
void MainWindow::scheduleAutomaticSync(){
    if(!websiteConfigured())return;
    if(syncInFlight_){syncAgainAfterCurrent_=true;return;}
    if(remoteChecked_)editSyncTimer_->start();
    // With no validated connection the periodic check will connect later.
}
bool MainWindow::websiteConfigured() const {
    return remoteUrl_ && remoteToken_ && localOnly_ && !localOnly_->isChecked()
        && !remoteUrl_->text().trimmed().isEmpty() && !remoteToken_->text().trimmed().isEmpty();
}
void MainWindow::setWebsiteStatus(const QString &message) {
    if(syncStatus_)syncStatus_->setText(message);
    if(syncBadge_)syncBadge_->setText(message);
}
void MainWindow::clearSyncWarning() {
    failureNotified_=false;
    if(syncWarning_)syncWarning_->close();
}
void MainWindow::reportSyncError(const QString &message,bool automatic,bool transient){
    if(!websiteConfigured())return;
    setWebsiteStatus(message+" Local changes remain queued.");
    RuntimeLog::event("sync",transient?"offline-retry-scheduled":"error-needs-attention");
    // One non-blocking alert during an outage. Dismissing it does not re-arm
    // it; only successful synchronisation or changed configuration does.
    if(automatic && failureNotified_)return;
    if(syncWarning_)return;
    failureNotified_=true;
    auto *warning=new QMessageBox(QMessageBox::Warning,"AssetForge website sync",QString(),QMessageBox::Ok,this);
    warning->setTextFormat(Qt::PlainText);
    warning->setText(message+"\n\nYou can keep working locally. Pending changes are retained.");
    warning->setAttribute(Qt::WA_DeleteOnClose);
    warning->setWindowModality(Qt::NonModal);
    syncWarning_=warning;
    warning->show();
}
void MainWindow::testConnection(bool automatic){
    if(!websiteConfigured()){
        if(!automatic)setWebsiteStatus("Local only. Enter a website and API token, and unpause website sync to connect.");
        return;
    }
    if(connectionCheckInFlight_||syncInFlight_)return;
    if(automatic && remoteChecked_)return;
    const QString base=apiBase();
    if(base.isEmpty()){
        reportSyncError("Use an HTTPS website URL (HTTP is allowed only for localhost).",automatic);
        return;
    }
    if(remoteToken_->text().trimmed().isEmpty()){
        if(!automatic)setWebsiteStatus("Enter an API token to enable automatic sync.");
        return;
    }
    RuntimeLog::event("api-test",automatic?"automatic-begin":"manual-begin");
    connectionCheckInFlight_=true;
    remoteChecked_=false;syncButton_->setEnabled(false);
    setWebsiteStatus("Connecting to AssetForge website…");
    QNetworkRequest request(QUrl(base+"capabilities/"));
    request.setTransferTimeout(12000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    const QString checkedToken=remoteToken_->text();
    request.setRawHeader("Authorization","Bearer "+checkedToken.toUtf8());
    auto *reply=network_.get(request);
    connect(reply,&QNetworkReply::finished,this,[this,reply,base,checkedToken,automatic]{
        connectionCheckInFlight_=false;
        const int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto data=reply->readAll();
        const auto networkError=reply->error();
        reply->deleteLater();
        if(!websiteConfigured() || apiBase()!=base || remoteToken_->text()!=checkedToken){
            if(websiteConfigured())credentialCheckTimer_->start(100);
            return;
        }
        if(status!=200){
            RuntimeLog::event("api-test","failed-http-"+QString::number(status));
            const bool offline=(status==0 || status>=500 || networkError==QNetworkReply::TimeoutError);
            reportSyncError(offline?"Website unavailable; retrying automatically."
                :QString("AssetForge connection rejected (HTTP %1). Check your API token and server bridge.").arg(status),automatic,offline);
            return;
        }
        const auto doc=QJsonDocument::fromJson(data);
        if(!doc.isObject()||doc.object().value("api_version").toInt()!=1||!doc.object().value("supports_sync").toBool()){
            reportSyncError("Website API is not compatible with AssetForge v1 sync.",automatic);
            return;
        }
        remoteChecked_=true;endpoint_=base;syncButton_->setEnabled(true);
        RuntimeLog::event("api-test","success");
        QSettings settings("AssetForge","AssetForge");
        settings.setValue("server_url",remoteUrl_->text().trimmed());
        if(rememberToken_ && rememberToken_->isChecked() && !tokenLoadedFromWallet_)
            saveCredentialAsync(remoteUrl_->text().trimmed(),checkedToken); // Never log a token.
        setWebsiteStatus("Connected. Automatic background sync enabled.");
        // A successful capability check always starts an actual sync; no button needed.
        syncNow(true);
    });
}
void MainWindow::syncNow(bool automatic){
    if(!websiteConfigured())return;
    if(selectedUploadInFlight_)return;
    if(syncInFlight_){if(!automatic)syncAgainAfterCurrent_=true;return;}
    if(!remoteChecked_){
        if(!automatic)testConnection(false);
        return;
    }
    if(endpoint_.isEmpty() || remoteToken_->text().isEmpty())return;
    editSyncTimer_->stop();
    syncInFlight_=true;
    syncButton_->setEnabled(false);
    RuntimeLog::event("sync",automatic?"automatic-begin":"manual-begin");
    const QString base=endpoint_, checkedToken=remoteToken_->text();
    const bool held=store_.uploadsHeld();
    QJsonArray changes;
    QSet<QString> sentIds;
    if(!held && !pendingReviewOpen_)for(const auto &change:store_.outbox()){
        auto wire=change.toObject();wire.remove("queued_utc");
        sentIds.insert(wire.value("outbox_id").toString());changes.append(wire);
    }
    const QJsonObject body{{"client_id",store_.clientId()},
        {"cursor",store_.cursor()},{"changes",changes}};
    QNetworkRequest request(QUrl(base+"sync/"));
    request.setTransferTimeout(30000);
    request.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    request.setRawHeader("Authorization","Bearer "+checkedToken.toUtf8());
    setWebsiteStatus(held?"Downloading website changes. Uploads held for review.":"Synchronising in the background…");
    auto *reply=network_.post(request,QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply,&QNetworkReply::finished,this,[this,reply,base,checkedToken,automatic,sentIds]{
        syncInFlight_=false;
        const int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray bytes=reply->readAll();
        const auto networkError=reply->error();
        reply->deleteLater();
        syncButton_->setEnabled(remoteChecked_);
        if(!websiteConfigured() || endpoint_!=base || remoteToken_->text()!=checkedToken || !remoteChecked_){
            if(websiteConfigured())credentialCheckTimer_->start(100);
            return;
        }
        if(status!=200){
            const bool offline=(status==0 || status>=500 || networkError==QNetworkReply::TimeoutError);
            remoteChecked_=false;endpoint_.clear();syncButton_->setEnabled(false);
            reportSyncError(offline?"Website temporarily unavailable; automatic retry is scheduled."
                :QString("Sync rejected by AssetForge (HTTP %1). Check server permissions or API token.").arg(status),automatic,offline);
            return;
        }
        const auto document=QJsonDocument::fromJson(bytes);
        if(!document.isObject()){
            reportSyncError("Sync response was not valid JSON.",automatic);return;
        }
        const auto response=document.object();
        for(const auto &ack:response.value("accepted").toArray()){
            if(!ack.isString() || !sentIds.contains(ack.toString())){
                reportSyncError("The website acknowledged a change that was not sent. No records were updated.",automatic);return;
            }
        }
        QString result;
        if(!store_.applyRemote(response,&result)){
            reportSyncError("Sync response could not be applied safely: "+store_.lastError(),automatic);return;
        }
        RuntimeLog::event("sync","success");
        clearSyncWarning();
        setWebsiteStatus("Last synced "+QDateTime::currentDateTime().toString("HH:mm")+
            QString(". %1 local changes awaiting sync.").arg(store_.pendingCount())+
            (store_.uploadsHeld()?" Uploads held for review in Pending changes.":"")+
            (result.contains(" 0 conflicts preserved.")?"":" Review any conflicts on the Website connection page."));
        if(!automatic)statusBar()->showMessage("AssetForge website synchronised",4000);
        refreshAll();
        if(syncAgainAfterCurrent_){syncAgainAfterCurrent_=false;scheduleAutomaticSync();}
    });
}

namespace {
class PendingDialog : public QDialog {
public:
    using QDialog::QDialog;
    bool committing=false;
    void reject() override {if(!committing)QDialog::reject();}
    void closeEvent(QCloseEvent *event) override {if(committing)event->ignore();else QDialog::closeEvent(event);}
};
struct Comparison {
    QJsonObject record;
    QString state, blocked, revision;
    bool fieldReview=false;
};
const QMap<QString,QString> mergeFields={{"name","Name"},{"category","Category"},{"serial","Serial number"},
    {"manufacturer","Manufacturer"},{"model","Model"},{"location","Location"},{"notes","Notes"},{"service_due","Next service"}};
// The website bridge represents desktop In Use as Active and reads it back as Available.
bool sameWebsiteStatus(const QJsonValue &local,const QJsonValue &site) {
    return local==site || (local.toString()=="In Use" && site.toString()=="Available");
}
Comparison compareEntry(const QJsonObject &entry,const QJsonArray &rows) {
    const auto queued=entry.value("record").toObject();
    const auto kind=entry.value("kind").toString(), id=entry.value("id").toString();
    const auto tag=queued.value("asset_tag").toString().trimmed();
    const auto assetId=queued.value("asset_id").toString();
    const auto expected=queued.value("server_rev").toString();
    QJsonObject exact, collision;
    int count=0, competing=0;
    bool parent=false;
    for(const auto &item:rows){
        const auto row=item.toObject();
        const auto remoteKind=row.value("kind").toString();
        const auto rec=row.value("record").toObject();
        if(remoteKind=="asset" && !assetId.isEmpty() && rec.value("id").toString()==assetId)parent=true;
        if(remoteKind!=kind)continue;
        if(rec.value("id").toString()==id){exact=row;++count;}
        else if(kind=="asset" && !tag.isEmpty() && rec.value("asset_tag").toString().trimmed().compare(tag,Qt::CaseInsensitive)==0){collision=row;++competing;}
    }
    Comparison result;
    result.record=(count==1?exact:(count==0 && competing==1?collision:QJsonObject{})).value("record").toObject();
    result.revision=exact.value("revision").toString();
    result.state=count==1?"Matched by exact record ID":competing==1?"Tag matches a different server record":"Record not found on the server";
    if(count>1 || competing>1)result.state=result.blocked="Ambiguous server identity. No upload allowed.";
    else if(competing) result.blocked="Asset tag is already used by a different server record.";
    else if(entry.value("action").toString()!="upsert" || !queued.value("deleted_utc").toString().isEmpty())
        result.blocked="Website archiving must be done on the website.";
    else if(kind=="inspection" || kind=="release")
        result.blocked="Inspections and isolation/release records must use the website workflow.";
    else if(!QStringList{"asset","fault","work_order","service"}.contains(kind) || id.isEmpty() || id!=queued.value("id").toString())
        result.blocked="Unsupported or invalid queued record.";
    else if(count==0 && !expected.isEmpty())result.blocked="The original website record is missing. This edit cannot create a replacement.";
    else if(count==1 && kind!="asset")result.blocked="Existing activity records must be edited on the website.";
    else if(kind!="asset" && !parent)result.blocked="The linked asset is not on the website under the expected record ID.";
    else if(kind=="asset" && count==1){
        bool fullEditableSnapshot=!result.revision.isEmpty();
        bool selectable=false;
        auto requireServerFields=mergeFields.keys()+QStringList{"id","asset_tag","status","assigned_to","deleted_utc"};
        for(const auto &key:requireServerFields)fullEditableSnapshot &= result.record.value(key).isString();
        for(const auto &key:mergeFields.keys())
            selectable |= queued.value(key).isString() && queued.value(key)!=result.record.value(key);
        result.fieldReview=fullEditableSnapshot && selectable && result.record.value("deleted_utc").toString().isEmpty();
        if(expected.isEmpty())result.state+=". No recorded base revision.";
        else if(expected!=result.revision)result.state+=". Website revision differs from the queued base.";
        if(!sameWebsiteStatus(queued.value("status"),result.record.value("status")))
            result.state+=result.state.endsWith('.')?" Website status differs and will be kept; isolation and release use the website workflow.":". Website status differs and will be kept; isolation and release use the website workflow.";
        if(!fullEditableSnapshot)result.blocked="The website did not return all fields needed for a safe merge.";
        else if(!result.fieldReview)result.blocked="No uploadable values in this queued snapshot.";
        
    }
    return result;
}
QString fieldValue(const QJsonValue &value, bool server) {
    if(value.isUndefined())return server?"Not returned":"Not in queued snapshot";
    if(value.isNull())return "Not set";
    if(value.isString())return value.toString().isEmpty()?"(empty)":value.toString();
    if(value.isBool())return value.toBool()?"Yes":"No";
    if(value.isDouble())return QString::number(value.toDouble(),'g',15);
    return QString::fromUtf8(value.isArray()?QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact)
                                         :QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
}
}

void MainWindow::showPendingChanges() {
    PendingDialog dialog(this);
    pendingReviewOpen_=true; // never send unrelated entries while reviewing the queue
    dialog.setObjectName("PendingChangesDialog");
    dialog.setWindowTitle("Pending website changes");
    dialog.resize(950,720);
    auto *layout=new QVBoxLayout(&dialog);
    auto *count=subtitle(QString());layout->addWidget(count);
    auto *table=new QTableWidget(0,5,&dialog);table->setObjectName("PendingChangesTable");
    auto *diff=new QTableWidget(0,3,&dialog);diff->setObjectName("PendingComparisonTable");
    table->setHorizontalHeaderLabels({"Asset / record","Change","Type","Queued","Upload"});
    diff->setHorizontalHeaderLabels({"Field","Queued value","Website value"});
    for(auto *t:{table,diff}){
        t->verticalHeader()->setVisible(false);
        t->setSelectionBehavior(QAbstractItemView::SelectRows);
        t->setSelectionMode(QAbstractItemView::SingleSelection);
        t->setEditTriggers(QAbstractItemView::NoEditTriggers);
        t->setAlternatingRowColors(true);
    }
    diff->setSelectionBehavior(QAbstractItemView::SelectItems);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
    diff->horizontalHeader()->setSectionResizeMode(0,QHeaderView::ResizeToContents);
    diff->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Stretch);
    diff->horizontalHeader()->setSectionResizeMode(2,QHeaderView::Stretch);
    auto *onlyUploadable=new QCheckBox("Show uploadable records only",&dialog);
    onlyUploadable->setObjectName("PendingUploadableOnly");onlyUploadable->setChecked(true);layout->addWidget(onlyUploadable);
    auto *split=new QSplitter(Qt::Vertical,&dialog);
    split->addWidget(table);split->addWidget(diff);split->setSizes({230,320});layout->addWidget(split,1);
    auto *detail=subtitle(QString());detail->setTextFormat(Qt::PlainText);detail->setObjectName("PendingReviewStatus");layout->addWidget(detail);
    auto *onlyDiff=new QCheckBox("Show differences only",&dialog);onlyDiff->setChecked(true);layout->addWidget(onlyDiff);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Close,&dialog);
    auto *reload=buttons->addButton("Refresh website",QDialogButtonBox::ActionRole);
    auto *upload=buttons->addButton("Upload",QDialogButtonBox::ActionRole);
    auto *discard=buttons->addButton("Delete selected…",QDialogButtonBox::ActionRole);
    auto *resume=buttons->addButton("Enable future automatic uploads…",QDialogButtonBox::ActionRole);
    upload->setObjectName("PendingUpload");discard->setObjectName("PendingDiscard");
    layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);

    QJsonArray queued,snapshot;
    QString comparedBase,comparedToken,notice;
    bool busy=false,checked=false;
    bool freshUpload=false;
    QMap<QString,QString> rejected;
    const auto selectedEntry=[&]{
        const int row=table->currentRow();
        return row>=0 && row<queued.size()?queued.at(row).toObject():QJsonObject{};
    };
    const auto updateUpload=[&]{
        const auto entry=selectedEntry();
        const bool ready=checked && websiteConfigured() && apiBase()==comparedBase && remoteToken_->text()==comparedToken;
        const auto comparison=ready?compareEntry(entry,snapshot):Comparison{};
        const auto selected=diff->selectedItems();
        const bool hasField=selected.size()==1 && !selected.first()->data(Qt::UserRole).toString().isEmpty();
        const bool creates=ready && !entry.isEmpty() && comparison.record.isEmpty() && comparison.blocked.isEmpty();
        upload->setText(creates?"Upload new record":"Upload");
        upload->setToolTip(!comparison.blocked.isEmpty()?comparison.blocked:
            creates?"Create this queued record on the website.":"Select a queued value to upload only that field.");
        upload->setEnabled(!busy && !syncInFlight_ && ready && !entry.isEmpty() && comparison.blocked.isEmpty()
            && (creates || (comparison.fieldReview && hasField)));
    };
    const auto update=[&]{
        const auto entry=selectedEntry(), rec=entry.value("record").toObject();
        const auto id=entry.value("outbox_id").toString();
        const bool hasSnapshot=checked && websiteConfigured() && apiBase()==comparedBase && remoteToken_->text()==comparedToken;
        const auto c=hasSnapshot?compareEntry(entry,snapshot):Comparison{};
        QString discardReason;
        const bool canDiscard=!entry.isEmpty() && store_.canDiscard(entry,&discardReason);
        resume->setVisible(store_.uploadsHeld() && queued.isEmpty());
        resume->setEnabled(!busy && !syncInFlight_);
        reload->setEnabled(!busy && websiteConfigured() && !apiBase().isEmpty());
        discard->setEnabled(!busy && !syncInFlight_ && canDiscard);
        discard->setToolTip(discardReason);
        if(busy)detail->setText(freshUpload?"Checking latest website state for this operation…":"Reading current website records…");
        else if(entry.isEmpty())detail->setText(!notice.isEmpty()?notice:
            onlyUploadable->isChecked() && hasSnapshot && !queued.isEmpty()?
            "No queued values can upload. Clear the filter to review every entry.":"No queued operation selected.");
        else{
            QStringList lines;
            if(!notice.isEmpty())lines<<notice;
            lines<<(hasSnapshot?c.state:"Not checked against the website.");
            if(!c.blocked.isEmpty())lines<<c.blocked;
            if(hasSnapshot && rec.value("status").toString()=="In Use" && c.record.value("status").toString()=="Available")
                lines<<"Desktop In Use already maps to the website’s Active status (shown here as Available).";
            if(c.fieldReview)lines<<"Click a queued value, then Upload. Other website values stay as they are.";
            if(hasSnapshot && !c.record.isEmpty() && entry.value("kind").toString()=="asset"){
                bool hasLocalOnlyDifference=false;
                for(const QString &key:{"registration","description","purchase_date"})
                    hasLocalOnlyDifference |= !rec.value(key).toString().isEmpty() && rec.value(key)!=c.record.value(key);
                if(hasLocalOnlyDifference)lines<<"Registration, description and purchase date are not uploadable through this website bridge.";
            }
            if(rejected.contains(id))lines<<"Website: "+rejected.value(id);
            if(!discardReason.isEmpty())lines<<discardReason;
            detail->setText(lines.join('\n'));
        }
        const QSignalBlocker diffSignals(diff);
        diff->setRowCount(0);
        if(entry.isEmpty()){updateUpload();return;}
        const QMap<QString,QString> headings={{"asset_tag","Asset tag"},{"assigned_to","Assigned to"},{"serial","Serial number"},
          {"service_due","Next service"},{"when_date","Date"},{"deleted_utc","Archived at"},{"asset_id","Linked asset ID"},
          {"purchase_date","Purchase date"},{"website_url","Website URL"}};
        auto keys=rec.keys()+c.record.keys();keys.removeDuplicates();keys.sort();
        keys.removeAll("kind");keys.removeAll("id");keys.removeAll("server_rev");
        keys.removeAll("purchase_invoice"); // binary data, never rendered
        keys.removeAll("website_url"); // website metadata, not an editable field
        keys.removeAll("created_utc");keys.removeAll("updated_utc"); // local bookkeeping, not user edits
        for(const auto &key:keys){
            const auto local=rec.value(key), remote=c.record.value(key);
            if(hasSnapshot && !c.record.isEmpty() && onlyDiff->isChecked() &&
                (local==remote || (key=="status" && entry.value("kind").toString()=="asset" && sameWebsiteStatus(local,remote)) ||
                 (remote.isUndefined() && local.isString() && local.toString().isEmpty())))continue;
            QString name=headings.value(key);
            if(name.isEmpty()){name=key;name.replace('_',' ');if(!name.isEmpty())name[0]=name[0].toUpper();}
            int row=diff->rowCount();diff->insertRow(row);
            const QStringList cells={name,fieldValue(local,false),!hasSnapshot?"Not checked":c.record.isEmpty()?"No server record":fieldValue(remote,true)};
            for(int i=0;i<cells.size();++i){
                auto *cell=new QTableWidgetItem(cells[i]);cell->setToolTip(cells[i].toHtmlEscaped().prepend("<p>").append("</p>"));diff->setItem(row,i,cell);
                const bool pick=i==1 && c.fieldReview && mergeFields.contains(key) && local.isString() && local!=remote;
                cell->setFlags(pick?Qt::ItemIsEnabled|Qt::ItemIsSelectable:Qt::ItemIsEnabled);
                if(pick){cell->setData(Qt::UserRole,key);cell->setToolTip("Click to select this value for upload.");}
                if(i>0 && hasSnapshot && !c.record.isEmpty() && local!=remote)cell->setFont([&]{auto f=cell->font();f.setBold(true);return f;}());
            }
        }
        diff->resizeRowsToContents();
        updateUpload();
    };
    const auto applyQueueFilter=[&]{
        const QSignalBlocker blockedSignals(table);
        const bool ready=checked && websiteConfigured() && apiBase()==comparedBase && remoteToken_->text()==comparedToken;
        int available=0,firstVisible=-1;
        for(int row=0;row<queued.size();++row){
            const auto c=ready?compareEntry(queued.at(row).toObject(),snapshot):Comparison{};
            const bool canUpload=ready && c.blocked.isEmpty();
            if(canUpload)++available;
            auto *cell=table->item(row,4);
            if(cell){
                cell->setText(!ready?"Not checked":canUpload?(c.fieldReview?"Choose a value":"New record"):
                    c.blocked=="No uploadable values in this queued snapshot."?"No uploadable value":"Blocked");
                cell->setToolTip(c.blocked);
            }
            const bool visible=!ready || !onlyUploadable->isChecked() || canUpload;
            table->setRowHidden(row,!visible);
            if(visible && firstVisible<0)firstVisible=row;
        }
        if(table->currentRow()<0 || table->isRowHidden(table->currentRow()))table->setCurrentCell(firstVisible,firstVisible<0?-1:0);
        count->setText(ready?QString("%1 of %2 queued records can upload.%3").arg(available).arg(queued.size())
            .arg(store_.uploadsHeld()?" Automatic uploads are on hold.":""):QString("%1 queued records. Upload availability not checked.").arg(queued.size()));
    };
    const auto populate=[&](const QString &keep){
        const QSignalBlocker blocker(table);
        queued=store_.outbox();table->setRowCount(queued.size());
        int select=0;
        for(int i=0;i<queued.size();++i){
            const auto entry=queued.at(i).toObject(), rec=entry.value("record").toObject();
            const auto kind=entry.value("kind").toString(), op=entry.value("action").toString();
            if(entry.value("outbox_id").toString()==keep)select=i;
            const auto asset=kind=="asset"?rec:store_.asset(rec.value("asset_id").toString());
            const auto tag=asset.value("asset_tag").toString(), name=rec.value(kind=="asset"?"name":"title").toString();
            const auto time=QDateTime::fromString(entry.value("queued_utc").toString(),Qt::ISODate);
            const QStringList cells={(tag.isEmpty()?name:tag+" — "+name),op=="upsert"?"Create or update":op=="delete"?"Archive":op,
                kind=="asset"?"Asset":kindName(kind),time.isValid()?time.toLocalTime().toString("dd/MM/yy HH:mm:ss"):QString(),QString()};
            for(int j=0;j<cells.size();++j)table->setItem(i,j,new QTableWidgetItem(cells[j]));
        }
        if(!queued.isEmpty())table->setCurrentCell(select,0);
        applyQueueFilter();
        update();
    };
    using Response=std::function<void(const QJsonObject &,const QString &)>;
    const auto request=[&](const QJsonArray &changes,const QString &base,const QString &token,Response receive){
        QNetworkRequest r(QUrl(base+"sync/"));
        r.setTransferTimeout(30000);
        r.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
        r.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
        r.setRawHeader("Authorization","Bearer "+token.toUtf8());
        const QJsonObject body{{"client_id",store_.clientId()},{"cursor",QString()},{"changes",changes}};
        auto *reply=network_.post(r,QJsonDocument(body).toJson(QJsonDocument::Compact));
        connect(reply,&QNetworkReply::finished,reply,&QObject::deleteLater);
        connect(reply,&QNetworkReply::finished,&dialog,[&,reply,receive=std::move(receive)]{
            const int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const auto response=QJsonDocument::fromJson(reply->readAll()).object();
            if(status!=200){receive({},status==0?"Website did not respond.":QString("Website returned HTTP %1: %2").arg(status).arg(response.value("error").toString().left(350)));return;}
            if(!response.value("records").isArray()||!response.value("accepted").isArray()||
               !response.value("cursor").isString()||!response.value("conflicts").isArray()){
                receive({},"Website response was not a valid sync snapshot.");return;
            }
            for(const auto &item:response.value("records").toArray()){
                const auto row=item.toObject();
                if(row.value("kind").toString().isEmpty() || row.value("record").toObject().value("id").toString().isEmpty() ||
                    row.value("revision").toString().isEmpty()){
                    receive({},"Website returned an incomplete record; identity and revision could not be checked.");return;
                }
            }
            receive(response,{});
        });
    };
    const auto refresh=[&](QJsonObject toUpload,QStringList selectedFields=QStringList{}){
        if(busy || !websiteConfigured() || apiBase().isEmpty() || (!toUpload.isEmpty() && syncInFlight_))return;
        const auto base=apiBase(), token=remoteToken_->text(), id=toUpload.value("outbox_id").toString();
        const auto previouslyShown=compareEntry(toUpload,snapshot);
        freshUpload=!toUpload.isEmpty();
        dialog.committing=freshUpload;
        busy=true;notice.clear();if(freshUpload)selectedUploadInFlight_=true;
        table->setEnabled(!freshUpload);buttons->button(QDialogButtonBox::Close)->setEnabled(!freshUpload);
        update();
        const auto finish=[&,id](const QString &message){
            dialog.committing=false;
            busy=false;freshUpload=false;selectedUploadInFlight_=false;
            table->setEnabled(true);buttons->button(QDialogButtonBox::Close)->setEnabled(true);
            notice=message;populate(id.isEmpty()?selectedEntry().value("outbox_id").toString():id);
        };
        request({},base,token,[&,base,token,toUpload,id,previouslyShown,selectedFields,finish](const QJsonObject &data,const QString &error){
            if(!error.isEmpty() || !data.value("accepted").toArray().isEmpty() || !data.value("conflicts").toArray().isEmpty()
                || !websiteConfigured() || apiBase()!=base || remoteToken_->text()!=token){
                checked=false;finish(error.isEmpty()?"Website comparison could not be verified. Nothing sent.":error);return;
            }
            snapshot=data.value("records").toArray();checked=true;comparedBase=base;comparedToken=token;
            if(toUpload.isEmpty()){finish("Current website snapshot refreshed.");return;}
            const auto c=compareEntry(toUpload,snapshot);
            if(!c.blocked.isEmpty()){finish("Nothing sent. "+c.blocked);return;}
            if(c.record!=previouslyShown.record || c.revision!=previouslyShown.revision || c.state!=previouslyShown.state){
                finish("The website changed since review. Check the new comparison and click Upload again if appropriate.");return;
            }
            if(!store_.outbox().contains(toUpload)){finish("That queued operation is no longer available.");return;}
            auto wire=toUpload;wire.remove("queued_utc");
            QString mergeBackup;
            if(c.fieldReview){
                if(selectedFields.isEmpty()){finish("Nothing sent. Review the fields you want to upload.");return;}
                auto rebased=c.record;
                rebased.remove("website_url"); // canonical QR link is read-only metadata
                const auto original=toUpload.value("record").toObject();
                for(const auto &field:selectedFields){
                    if(!mergeFields.contains(field) || !original.value(field).isString()
                        || original.value(field)==c.record.value(field)){
                        finish("Nothing sent. A selected field is no longer eligible.");return;
                    }
                    rebased[field]=original.value(field);
                }
                rebased["server_rev"]=c.revision;
                wire["record"]=rebased;
                if(!store_.backupDatabase("before-field-upload",&mergeBackup)){
                    finish("Nothing sent. Could not back up the local snapshot: "+store_.lastError());return;
                }
            }else if(!selectedFields.isEmpty()){
                finish("Nothing sent. The selected field review is no longer valid.");return;
            }
            request(QJsonArray{wire},base,token,[&,id,finish,base,token,mergeBackup,toUpload,selectedFields,c](const QJsonObject &reply,const QString &failure){
                checked=false;
                if(!failure.isEmpty()){rejected[id]=failure;finish("Upload not confirmed; the local queue entry was kept.");return;}
                const auto accepted=reply.value("accepted").toArray(), conflicts=reply.value("conflicts").toArray();
                if(accepted!=QJsonArray{id} || !conflicts.isEmpty()){
                    QString reason="No exact acknowledgment for this operation.";
                    for(const auto &value:conflicts){
                        const auto item=value.toObject();
                        if(item.value("outbox_id").toString()==id && !item.value("reason").toString().isEmpty())reason=item.value("reason").toString().left(350);
                    }
                    if(reason.contains("operation ID was reused",Qt::CaseInsensitive)){
                        reason+=" This operation may already have been attempted with different values. Check the website before discarding or making a new edit.";
                    }
                    rejected[id]=reason;finish("Operation not accepted; still queued.");return;
                }
                if(!websiteConfigured() || apiBase()!=base || remoteToken_->text()!=token){
                    finish("Website settings changed during upload; review again before retrying.");return;
                }
                QJsonObject remaining;
                if(!selectedFields.isEmpty()){
                    const auto after=compareEntry(toUpload,reply.value("records").toArray());
                    if(!after.state.startsWith("Matched by exact record ID") || after.revision.isEmpty()){
                        finish("Website accepted the upload but did not return the updated asset. The queue was kept.");return;
                    }
                    const auto original=toUpload.value("record").toObject();
                    for(const auto &key:mergeFields.keys()){
                        if(!selectedFields.contains(key) && original.value(key).isString()
                           && original.value(key)!=c.record.value(key) && original.value(key)!=after.record.value(key)){
                            remaining=original;
                            for(const auto &field:mergeFields.keys()){
                                if(selectedFields.contains(field) || original.value(field)==c.record.value(field))
                                    remaining[field]=after.record.value(field);
                            }
                            remaining["server_rev"]=after.revision;
                            break;
                        }
                    }
                }
                QString summary;
                if(!store_.applyRemote(reply,&summary,remaining)){finish("Website accepted the operation, but the local update failed. The operation is still queued.");return;}
                snapshot=reply.value("records").toArray();checked=true;
                rejected.remove(id);refreshAll();
                finish(mergeBackup.isEmpty()?"Uploaded the new record. Other queued operations were kept.":
                    remaining.isEmpty()?"Uploaded one value. Other queued operations were kept.":
                    "Uploaded one value. The other values are still queued.");
            });
        });
    };
    connect(table,&QTableWidget::currentCellChanged,&dialog,[&]{update();});
    connect(onlyDiff,&QCheckBox::toggled,&dialog,[&]{update();});
    connect(onlyUploadable,&QCheckBox::toggled,&dialog,[&]{applyQueueFilter();update();});
    connect(reload,&QPushButton::clicked,&dialog,[&]{refresh({});});
    connect(diff,&QTableWidget::itemSelectionChanged,&dialog,[&]{updateUpload();});
    connect(diff,&QTableWidget::cellClicked,&dialog,[&](int row,int column){
        const auto *item=diff->item(row,column);
        if(!item || item->data(Qt::UserRole).toString().isEmpty())diff->clearSelection();
    });
    connect(upload,&QPushButton::clicked,&dialog,[&]{
        updateUpload();
        if(!upload->isEnabled())return;
        const auto entry=selectedEntry();
        const auto comparison=compareEntry(entry,snapshot);
        if(!comparison.fieldReview){refresh(entry);return;}
        const auto selected=diff->selectedItems();
        if(selected.size()!=1)return;
        const auto field=selected.first()->data(Qt::UserRole).toString();
        if(!mergeFields.contains(field) || !store_.outbox().contains(entry))return;
        refresh(entry,{field});
    });
    connect(resume,&QPushButton::clicked,&dialog,[&]{
        if(busy || syncInFlight_ || store_.pendingCount()!=0)return;
        if(QMessageBox::question(&dialog,"Enable future automatic uploads?",
            "The review queue is empty. Back up the database and automatically upload future changes?",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        if(syncInFlight_ || store_.pendingCount()!=0)return;
        QString backup;
        notice=store_.releaseUploadHold(&backup)?"Future automatic uploads enabled. Backup: "+backup:store_.lastError();
        populate({});refreshAll();
    });
    connect(discard,&QPushButton::clicked,&dialog,[&]{
        const auto entry=selectedEntry();
        if(busy || syncInFlight_ || entry.isEmpty())return;
        if(QMessageBox::question(&dialog,"Delete only this queued operation?",
            "A private database backup will be saved first. This only removes the selected item from the upload queue. It does not delete the asset, change its history, or send anything to the website. Other snapshots stay queued and may include the same fields. Later downloads may refresh the displayed record.",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        if(syncInFlight_)return;
        QString backup;
        if(!store_.discardOutbox(entry,&backup))notice=store_.lastError();
        else{notice="Queue entry deleted locally. Backup: "+backup;refreshAll();}
        populate({});
    });
    QTimer watch;
    connect(&watch,&QTimer::timeout,&dialog,[&]{
        const bool available=!busy && !syncInFlight_;
        static constexpr auto key="syncIdle";
        if(table->property(key).toBool()!=available){
            table->setProperty(key,available);
            if(available && !busy)populate(selectedEntry().value("outbox_id").toString());
            else update();
        }
    });watch.start(250);
    populate({});
    refresh({});
    dialog.exec();
    pendingReviewOpen_=false;
    selectedUploadInFlight_=false;
}

void MainWindow::saveDiagnosticReport() {
    // Contains only diagnostics and counts, never asset rows, passwords or sync tokens.
    const QString proposed=QDir::homePath()+"/Downloads/assetforge-diagnostics-"+QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss")+".txt";
    const QString dest=QFileDialog::getSaveFileName(this,"Save AssetForge diagnostic report",proposed,"Text files (*.txt)");
    if(dest.isEmpty())return;
    QSaveFile file(dest);
    if(!file.open(QIODevice::WriteOnly|QIODevice::Text)){
        QMessageBox::warning(this,"Diagnostic report",file.errorString());return;
    }
    QTextStream out(&file);
    out << "AssetForge 1.0.0 diagnostic report\n";
    out << "Generated UTC: " << QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs) << "\n";
    out << "Platform: " << QSysInfo::prettyProductName() << " (" << QSysInfo::currentCpuArchitecture() << ")\n";
    out << "Qt runtime version: " << qVersion() << "\n";
    out << "Qt GUI platform: " << QGuiApplication::platformName() << "\n";
    out << "SQLite driver available: " << (QSqlDatabase::drivers().contains("QSQLITE")?"yes":"no") << "\n";
    out << "Asset count: " << store_.assets().size() << "\n";
    out << "Pending offline changes: " << store_.pendingCount() << "\n";
    out << "Runtime log: " << RuntimeLog::path() << "\n";
    out << "\nThis report excludes all asset contents, tokens and database files.\n";
    out.flush();
    if(!file.commit()){ QMessageBox::warning(this,"Diagnostic report",file.errorString());RuntimeLog::event("diagnostic-report","failed");return; }
    RuntimeLog::event("diagnostic-report","success");
    statusBar()->showMessage("Diagnostic report saved: "+dest,8000);
}
