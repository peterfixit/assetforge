#pragma once
#include "store.h"
#include <QMainWindow>
#include <QMap>
#include <QPointer>
#include <QJsonObject>
#include <QNetworkAccessManager>
class QListWidget;
class QStackedWidget;
class QTableWidget;
class QLineEdit;
class QLabel;
class QComboBox;
class QCheckBox;
class QPushButton;
class QTimer;
class QMessageBox;

class MainWindow : public QMainWindow {
public:
    explicit MainWindow(Store &store, QWidget *parent=nullptr);
private:
    struct Page { QString kind; QTableWidget *table=nullptr; QLineEdit *search=nullptr; };
    Store &store_;
    QListWidget *sidebar_=nullptr;
    QStackedWidget *stack_=nullptr;
    QMap<QString,Page> pages_;
    QNetworkAccessManager network_;
    QLineEdit *remoteUrl_=nullptr,*remoteToken_=nullptr;
    QCheckBox *rememberToken_=nullptr,*localOnly_=nullptr;
    QLabel *syncStatus_=nullptr,*overview_=nullptr,*syncBadge_=nullptr;
    QPushButton *syncButton_=nullptr;
    bool remoteChecked_=false;
    bool connectionCheckInFlight_=false;
    bool pendingReviewOpen_=false;
    bool selectedUploadInFlight_=false;
    bool syncInFlight_=false;
    bool syncAgainAfterCurrent_=false;
    bool tokenLoadedFromWallet_=false;
    bool walletSaveInFlight_=false;
    bool failureNotified_=false;
    QPointer<QMessageBox> syncWarning_;
    QString endpoint_;
    QTimer *autoSyncTimer_=nullptr;
    QTimer *editSyncTimer_=nullptr;
    QTimer *credentialCheckTimer_=nullptr;
    QLabel *assetNotice_=nullptr;
    int assetNoticeGeneration_=0;
    void setup();
    QWidget *createDashboard();
    QWidget *createRegister(const QString &kind,const QString &label);
    QWidget *createSync();
    void switchTo(const QString &kind);
    void refresh(const QString &kind);
    void refreshAll();
    void newRecord(const QString &kind);
    void editRecord(const QString &kind);
    void archiveRecord(const QString &kind);
    QString selected(const QString &kind) const;
    void printSelected(bool pdf);
    void configureLabel();
    void importCsv();
    void exportCsv();
    void importLegacy();
    void doIsolation(bool isolate);
    QJsonObject editAssetDialog(QJsonObject record,bool *accepted);
    QJsonObject editActivityDialog(const QString &kind,QJsonObject record,bool *accepted);
    void testConnection(bool automatic=false);
    void syncNow(bool automatic=false);
    bool websiteConfigured() const;
    void showPendingChanges();
    void clearSyncWarning();
    void setWebsiteStatus(const QString &message);
    void scheduleAutomaticSync();
    void saveCredentialAsync(const QString &server,const QString &token);
    void reportSyncError(const QString &message,bool automatic,bool transient=false);
    void showAssetNotice(const QString &message,bool warning=false,int durationMs=7000);
    QString apiBase() const;
    void showStoreError(const QString &title);
    void saveDiagnosticReport();
};
