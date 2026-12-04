#include "runtime_log.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QLoggingCategory>
#include <QDebug>
#include <QRegularExpression>
#include <QTextStream>
#include <QMutex>
#include <QMutexLocker>
#include <QCoreApplication>
#include <cstdio>

namespace {
QFile &file() { static QFile f; return f; }
QMutex &mutex() { static QMutex m; return m; }
QString &filename() { static QString s; return s; }
QString cleanMessage(QString message) {
    // A defence-in-depth scrubber; avoid logging credentials in the first place.
    static const QRegularExpression bearer(R"((\bBearer\s+)[^\s\"']+)", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression pairs(R"((\b(?:password|passwd|token|api[_-]?key|secret|authorization)\s*[:=]\s*)[^\s,;&]+)", QRegularExpression::CaseInsensitiveOption);
    message.replace(bearer, "\\1[REDACTED]");
    message.replace(pairs, "\\1[REDACTED]");
    return message;
}
void handler(QtMsgType type, const QMessageLogContext &context, const QString &message) {
    const char *severity = type == QtDebugMsg ? "DEBUG" : type == QtInfoMsg ? "INFO" : type == QtWarningMsg ? "WARN" : type == QtCriticalMsg ? "ERROR" : "FATAL";
    const QString stamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    const QString line = stamp + " [" + QString::fromLatin1(severity) + "] " + cleanMessage(message) + '\n';
    QMutexLocker lock(&mutex());
    if (file().isOpen()) { file().write(line.toUtf8()); file().flush(); }
    std::fputs(line.toUtf8().constData(), stderr);
    std::fflush(stderr);
    (void)context; // Avoid emitting source paths, arguments, tokens or customer data.
}
}
namespace RuntimeLog {
bool start(QString *error) {
    const QString env = qEnvironmentVariable("ASSETFORGE_LOG_DIR");
    const QString dir = env.isEmpty() ? QDir::homePath() + "/Downloads/logs" : env;
    if (!QDir().mkpath(dir)) { if (error) *error = "Could not create log folder"; return false; }
    const QString filenameValue = dir + "/assetforge-runtime-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz") + "-" + QString::number(QCoreApplication::applicationPid()) + ".log";
    QMutexLocker lock(&mutex());
    filename() = filenameValue;
    file().setFileName(filenameValue);
    if (!file().open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        if (error) *error = file().errorString();
        return false;
    }
    file().setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    qInstallMessageHandler(handler);
    return true;
}
QString path() { QMutexLocker lock(&mutex()); return filename(); }
void event(const QString &category, const QString &status) {
    // Categories and statuses are fixed operational strings, not user input.
    qInfo().noquote() << "operation=" + category << "status=" + status;
}
}
