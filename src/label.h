#pragma once
#include <QJsonObject>
#include <QList>
#include <QString>
class QWidget;
namespace Label {
    bool print(const QJsonObject &asset, QWidget *parent, bool pdf, QString *error);
    bool print(const QList<QJsonObject> &assets, QWidget *parent, bool pdf, QString *error);
    bool pdfToPath(const QJsonObject &asset, const QString &path, QString *error);
    bool pdfToPath(const QList<QJsonObject> &assets, const QString &path, QString *error);
    bool qrAvailable();
    bool qaPrintBridgePayload(QString *error);
    bool qaBridgePrinterAliases(QString *error);
    QJsonObject qaPrintBridgePayloadForProfile(const QString &profile,QString *error);
}
