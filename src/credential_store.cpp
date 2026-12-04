#include "credential_store.h"
#include <QProcess>
#include <QStandardPaths>
namespace {
constexpr int timeoutMs=30000;
QString tool(){return QStandardPaths::findExecutable("secret-tool");}
bool run(const QStringList &args,const QByteArray &stdinData,QByteArray *stdoutData,QString *error){
    const auto binary=tool();
    if(binary.isEmpty()){
        if(error)*error="Secret Service CLI (secret-tool) is unavailable. Install Fedora's libsecret package and ensure KDE Wallet is enabled.";
        return false;
    }
    QProcess process;
    process.setProgram(binary);process.setArguments(args);
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.start();
    if(!process.waitForStarted(3000)){
        if(error)*error="Cannot start secret-tool.";return false;
    }
    if(!stdinData.isEmpty())process.write(stdinData);
    process.closeWriteChannel();
    if(!process.waitForFinished(timeoutMs)){
        process.kill();process.waitForFinished(2000);
        if(error)*error="KDE Wallet did not respond in time. You may need to unlock it.";
        return false;
    }
    if(process.exitStatus()!=QProcess::NormalExit||process.exitCode()!=0){
        if(error)*error="KDE Wallet/Secret Service refused or could not complete this request.";
        return false;
    }
    if(stdoutData)*stdoutData=process.readAllStandardOutput();
    return true;
}
QStringList attrs(const QString &url){return {"application","assetforge","server",url.trimmed()};}
}
namespace CredentialStore {
bool available(){return !tool().isEmpty();}
bool load(const QString &server,QString *secret,QString *error){
    if(secret)secret->clear();
    QByteArray output;
    if(!run(QStringList{"lookup"}+attrs(server),{},&output,error))return false;
    if(secret)*secret=QString::fromUtf8(output).trimmed();
    output.fill('\0');
    return true;
}
bool save(const QString &server,const QString &secret,QString *error){
    if(server.trimmed().isEmpty()||secret.isEmpty()){
        if(error)*error="Server and token must not be empty.";return false;
    }
    QByteArray data=secret.toUtf8();data.append('\n');
    bool ok=run(QStringList{"store","--label","AssetForge AssetForge API token"}+attrs(server),data,nullptr,error);
    data.fill('\0');return ok;
}
bool remove(const QString &server,QString *error){
    return run(QStringList{"clear"}+attrs(server),{},nullptr,error);
}
}
