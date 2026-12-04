#include "label.h"
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QPainter>
#include <QPageLayout>
#include <QRegularExpression>
#include <QColor>
#include <QPageSize>
#include <QPrinterInfo>
#include <QDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QMessageBox>
#include <QPixmap>
#include <QFrame>
#include <QPrinter>
#include <QSettings>
#include <QDir>
#include <QtMath>
#include <qrencode.h>
#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonParseError>
#include <QEventLoop>
#include <QTimer>
#include <QUrl>
#include <QProgressDialog>
#include <QCoreApplication>
#include <QFontMetricsF>
#include <QCheckBox>
#include <QUrlQuery>

namespace {
struct Layout {
    QString stock;
    double rollWidth=62;
    double length=70;
    double width=62;
    double height=29;
    double gap=2;
    int qrScale=100;
    int copies=1;
    int textScale=100;
    bool a4=false;
    bool autoCut=true;
};
Layout layout(){
    QSettings s("AssetForge","AssetForge");
    Layout v;
    v.stock=s.value("label_stock","diecut-62x29").toString();
    v.rollWidth=s.value("label_width_mm",62).toDouble();
    v.length=s.value("label_length_mm",70).toDouble();
    v.width=s.value("label_width_mm",62).toDouble();
    v.height=s.value("label_height_mm",29).toDouble();
    v.gap=s.value("label_gap_mm",2).toDouble();
    v.qrScale=qBound(50,s.value("label_qr_scale_pct",100).toInt(),160);
    v.copies=1; // Every fresh print job starts with one copy. Do not inherit old persisted values.
    v.textScale=s.value("label_text_scale",100).toInt();
    v.autoCut=s.value("label_auto_cut",true).toBool();
    if(v.stock=="diecut-62x29") {v.width=62;v.height=29;}
    else if(v.stock=="continuous-62") {v.width=62;v.height=v.length;}
    else if(v.stock=="continuous-29") {v.width=29;v.height=v.length;}
    else if(v.stock=="a4") {v.a4=true;}
    else if(v.stock!="custom") {v.stock="diecut-62x29";v.width=62;v.height=29;}
    return v;
}
// Canonical target from the authenticated AssetForge sync snapshot. A local UUID
// or printed tag cannot be converted into the site's Django primary key.
QUrl trustedAssetOrigin(){
    const QSettings settings;
    const QUrl configured(settings.value("server_url").toString());
    if(configured.isValid() && configured.scheme()=="https" && !configured.host().isEmpty()
       && configured.userName().isEmpty() && configured.password().isEmpty()){
        QUrl origin;origin.setScheme("https");origin.setHost(configured.host());origin.setPort(configured.port());
        return origin;
    }
    return QUrl("https://assets.example.org");
}
QString canonicalTarget(const QJsonObject &asset){
    const QString raw=asset.value("website_url").toString().trimmed();
    const QUrl url(raw);
    const QUrl origin=trustedAssetOrigin();
    if(!url.isValid() || url.scheme()!="https" || url.host()!=origin.host() ||
       url.port(443)!=origin.port(443) || !url.userName().isEmpty() || !url.password().isEmpty() ||
       !url.query().isEmpty() || !url.fragment().isEmpty() ||
       !QRegularExpression(R"(^/assets/[1-9][0-9]*/$)").match(url.path()).hasMatch())return {};
    return origin.toString()+url.path();
}

struct LabelField { QString text; qreal px; bool bold; QColor color; qreal height=0; };
QList<LabelField> labelFields(const QJsonObject &asset,const Layout &opts){
    const qreal k=qBound(0.75,opts.textScale/100.0,1.7);
    const QColor red=opts.stock=="continuous-62"?QColor(186,0,27):Qt::black;
    QList<LabelField> out={
        {"ASSETFORGE",2.7*k,true,Qt::black},
        {asset.value("asset_tag").toString().trimmed(),3.75*k,true,red},
        {asset.value("name").toString().trimmed(),3.0*k,false,Qt::black},
        {asset.value("location").toString().trimmed(),2.65*k,false,QColor(45,45,45)},
    };
    for(int i=out.size()-1;i>=0;--i)if(out[i].text.isEmpty())out.removeAt(i);
    return out;
}
qreal fieldHeight(LabelField &field,qreal width){
    QFont f("DejaVu Sans");f.setBold(field.bold);
    f.setPixelSize(qMax(2,qRound(field.px)));
    const QFontMetricsF metrics(f);
    const int flags=Qt::TextWordWrap|Qt::TextWrapAnywhere|Qt::AlignLeft;
    const qreal h=metrics.boundingRect(QRectF(0,0,qMax<qreal>(6,width),2000),flags,field.text).height();
    field.height=qMax<qreal>(metrics.lineSpacing(),h)+0.35;
    return field.height;
}
struct CompactGeometry {qreal side=0,margin=1.6,gap=1.5,textWidth=0,totalText=0,cut=0;bool stacked=false;QList<LabelField> fields;};
CompactGeometry geometry(const QJsonObject &asset,const Layout &opts){
    CompactGeometry g;
    g.stacked=opts.width<42;
    g.margin=g.stacked?1.25:1.45;
    g.gap=g.stacked?1.1:1.8;
    const qreal natural=g.stacked?21.0:24.0;
    // At 300 DPI the complete QR (including four modules' quiet zone) needs
    // sufficient pixels for reliable phone scanning. Do not shrink below 19 mm.
    g.side=qBound<qreal>(19.0,natural*qBound(50,opts.qrScale,160)/100.0,
                         g.stacked?opts.width-2*g.margin:26.0);
    g.side=qMin(g.side,opts.width-2*g.margin);
    g.textWidth=g.stacked?opts.width-2*g.margin:opts.width-2*g.margin-g.side-g.gap;
    g.fields=labelFields(asset,opts);
    for(auto &field:g.fields)g.totalText+=fieldHeight(field,g.textWidth);
    if(g.fields.size()>1)g.totalText+=(g.fields.size()-1)*0.45;
    g.cut=2*g.margin+(g.stacked?g.side+g.gap+g.totalText:qMax(g.side,g.totalText));
    // Small safety clearance at the ends of each cut; no fixed 75mm fallback.
    g.cut=qCeil((g.cut+0.6)*2.0)/2.0;
    return g;
}
Layout effectiveLayout(const QJsonObject &asset,Layout cfg){
    if(cfg.autoCut && (cfg.stock=="continuous-62"||cfg.stock=="continuous-29")){
        cfg.height=geometry(asset,cfg).cut;
        cfg.length=cfg.height;
    }
    return cfg;
}

// Draw a vector QR with a full four-module quiet zone.  Both PDF and print
// use the identical painter routine as the preview; no raster/barcode fallback.
bool drawQr(QPainter &p,const QString &data,const QRectF &area){
    QRcode *qr=QRcode_encodeString(data.toUtf8().constData(),0,QR_ECLEVEL_M,QR_MODE_8,1);
    if(!qr)return false;
    p.save();
    p.setRenderHint(QPainter::Antialiasing,false);
    p.setPen(Qt::NoPen);
    p.fillRect(area,Qt::white);
    const qreal module=qMin(area.width(),area.height())/(qr->width+8.0);
    p.setBrush(Qt::black);
    for(int y=0;y<qr->width;++y){
        for(int x=0;x<qr->width;++x){
            if(qr->data[y*qr->width+x]&1){
                p.drawRect(QRectF(area.left()+(x+4)*module,
                                  area.top()+(y+4)*module,module,module));
            }
        }
    }
    QRcode_free(qr);
    p.restore();
    return true;
}

// Fit real asset text inside its box, using the same physical dimensions for
// on-screen preview, PDF export and CUPS. Never overlay the QR or other text.
void fittedText(QPainter &p,const QString &text,const QRectF &rect,qreal initial,
                qreal minimum,bool bold,const QColor &ink,int flags){
    if(text.trimmed().isEmpty()||rect.width()<=0||rect.height()<=0)return;
    QFont f("DejaVu Sans");f.setBold(bold);
    qreal fontSize=initial;
    while(fontSize>minimum){
        f.setPixelSize(qMax(1,qRound(fontSize)));
        p.setFont(f);
        QRectF needed=p.boundingRect(rect,flags,text);
        if(needed.height()<=rect.height()+0.2 && needed.width()<=rect.width()+0.2)break;
        fontSize-=0.5;
    }
    f.setPixelSize(qMax(1,qRound(fontSize)));
    p.setFont(f);p.setPen(ink);
    p.drawText(rect,flags,text);
}

void drawAsset(QPainter &p,const QJsonObject &asset,const QRectF &cell,const Layout &opts){
    p.save();p.setClipRect(cell);p.fillRect(cell,Qt::white);
    if(cell.isEmpty()||opts.width<=0||opts.height<=0){p.restore();return;}
    p.translate(cell.topLeft());p.scale(cell.width()/opts.width,cell.height()/opts.height);
    const CompactGeometry g=geometry(asset,opts);
    const qreal h=opts.height,w=opts.width;
    QRectF qrBox;
    qreal textX=g.margin,textY=0;
    if(g.stacked){
        qrBox=QRectF((w-g.side)/2,g.margin,g.side,g.side);
        textY=qrBox.bottom()+g.gap;
    }else{
        qrBox=QRectF(g.margin,(h-g.side)/2,g.side,g.side);
        textX=qrBox.right()+g.gap;
        textY=(h-g.totalText)/2;
    }
    drawQr(p,canonicalTarget(asset),qrBox);
    const int flags=(g.stacked?Qt::AlignHCenter:Qt::AlignLeft)|Qt::AlignVCenter|
                    Qt::TextWordWrap|Qt::TextWrapAnywhere;
    for(const auto &field:g.fields){
        const QRectF area(textX,textY,g.textWidth,field.height);
        fittedText(p,field.text,area,field.px,qMax<qreal>(2,field.px*0.85),
                   field.bold,field.color,flags);
        textY+=field.height+0.45;
    }
    p.restore();
}
Layout resolved(Layout v){
    v.a4=false;
    if(v.stock=="diecut-62x29"){v.width=62;v.height=29;}
    else if(v.stock=="continuous-62"){v.width=62;v.height=v.length;}
    else if(v.stock=="continuous-29"){v.width=29;v.height=v.length;}
    else if(v.stock=="a4")v.a4=true;
    return v;
}
bool render(QPrinter &printer,const QList<QJsonObject> &assets,QString *error,const Layout &options){
    Layout cfg=options;
    if(cfg.autoCut && !cfg.a4 && (cfg.stock=="continuous-62"||cfg.stock=="continuous-29")){
        cfg.height=0;
        for(const auto &asset:assets){
            const auto single=effectiveLayout(asset,options);
            cfg.height=qMax(cfg.height,single.height);
        }
        cfg.length=cfg.height;
    }
    if(cfg.width<=0 || cfg.height<=0 || cfg.width>2000 || cfg.height>2000 || cfg.length<=0){
        if(error)*error="Invalid label dimensions. Open Label settings and correct the values.";return false;
    }
    // For continuous media, physical width is the roll, while page length follows the roll.
    // Browser/CUPS/printer drivers may still need a matching media setting.
    const bool mediaAccepted=cfg.a4
        ?printer.setPageSize(QPageSize(QPageSize::A4))
        :printer.setPageSize(QPageSize(QSizeF(cfg.width,cfg.height),QPageSize::Millimeter));
    if(!mediaAccepted){
        if(error)*error="The printer driver refused the requested page dimensions. Check the CUPS media/roll settings.";
        return false;
    }
    printer.setPageOrientation(QPageLayout::Portrait);
    printer.setFullPage(true);
    printer.setPageMargins(QMarginsF(0,0,0,0),QPageLayout::Millimeter);
    QPainter painter;
    if(!painter.begin(&printer)){
        if(error)*error="Cannot start label print rendering. Check the selected printer or PDF path.";
        return false;
    }
    const QRectF page=printer.pageLayout().fullRectPixels(printer.resolution());
    const double scale=printer.resolution()/25.4;
    if(cfg.a4){
        const double margin=5*scale;
        const double gap=cfg.gap*scale;
        const double w=cfg.width*scale, h=cfg.height*scale;
        const int columns=qFloor((page.width()-2*margin+gap)/(w+gap));
        const int rows=qFloor((page.height()-2*margin+gap)/(h+gap));
        if(columns<1 || rows<1){
            painter.end();
            if(error)*error="The custom label is too large for A4 with 5 mm margins.";
            return false;
        }
        const int perPage=columns*rows;
        for(int i=0;i<assets.size()*qMax(1,cfg.copies);++i){
            if(i && i%perPage==0 && !printer.newPage()){
                painter.end();if(error)*error="Cannot add a PDF/print page.";return false;
            }
            const int pos=i%perPage;
            drawAsset(painter,assets[i/qMax(1,cfg.copies)],
                QRectF(margin+(pos%columns)*(w+gap),margin+(pos/columns)*(h+gap),w,h),cfg);
        }
    }else{
        for(int i=0;i<assets.size()*qMax(1,cfg.copies);++i){
            if(i && !printer.newPage()){
                painter.end();if(error)*error="Cannot add the next label page.";return false;
            }
            drawAsset(painter,assets[i/qMax(1,cfg.copies)],page,cfg);
        }
    }
    if(!painter.end()){
        if(error)*error="The printer or PDF writer could not finish the output.";return false;
    }
    return true;
}
// The AssetForge website already prints QL-800 continuous media through this
// loopback bridge. Use exactly the same 300-DPI bitplane JSON protocol.
// Never submit generic Qt PDF-sized jobs to QL-800 continuous stock.
constexpr int bridgeDpi=300;
constexpr char bridgeUrl[]="http://127.0.0.1:18769";
struct BridgeProfile {
    QString key;
    int pins=0;
    bool red=false;
};
BridgeProfile bridgeProfile(const Layout &cfg){
    if(cfg.stock=="continuous-62")return {"62-black-red",696,true};
    if(cfg.stock=="continuous-29")return {"29-black",306,false};
    return {};
}

QJsonObject bridgePayload(const QJsonObject &asset,const Layout &options,QString *error){
    const Layout cfg=effectiveLayout(asset,options);
    const auto profile=bridgeProfile(cfg);
    if(profile.pins==0){
        if(error)*error="The AssetForge print bridge supports only 62 mm black/red or 29 mm black continuous rolls. Choose your loaded continuous roll, or use Save PDF for other stock.";
        return {};
    }
    if(!qIsFinite(cfg.height)||cfg.height<12.7||cfg.height>1000){
        if(error)*error="QL-800 continuous cut length must be between 12.7 and 1000 mm.";
        return {};
    }
    if(cfg.height+0.01<geometry(asset,cfg).cut){
        if(error)*error="Manual cut length is too short for readable text and a scannable QR. Enable Auto-fit or increase the cut length.";
        return {};
    }
    const int rows=qRound(cfg.height*bridgeDpi/25.4);
    if(rows<150||rows>11811){
        if(error)*error="QL-800 cut length cannot be represented at 300 DPI.";
        return {};
    }
    // A QR with four modules of white border must retain at least four
    // printer pixels per module. Reject unusually dense codes instead of
    // quietly producing a label that appears printed but cannot be scanned.
    const QByteArray target=canonicalTarget(asset).toUtf8();
    QRcode *encoded=QRcode_encodeString(target.constData(),0,QR_ECLEVEL_M,QR_MODE_8,1);
    if(target.isEmpty() || !encoded){
        if(error)*error="Asset has no valid website QR link or QR generation failed. Sync the asset first.";
        if(encoded)QRcode_free(encoded);
        return {};
    }
    const qreal pixelsPerModule=geometry(asset,cfg).side*profile.pins/cfg.width/(encoded->width+8.0);
    QRcode_free(encoded);
    if(pixelsPerModule<4.0){
        if(error)*error="QR density is too high for reliable scanning on this roll. Increase QR size or use a wider roll.";
        return {};
    }
    // The bridge expects physical PRINTABLE pins, not an arbitrary custom
    // page size: 696 for DK-22251 and 306 for DK-22210.
    QImage image(profile.pins,rows,QImage::Format_RGB32);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing,true);
        drawAsset(painter,asset,QRectF(0,0,image.width(),image.height()),cfg);
    }
    const int pitch=(profile.pins+7)/8;
    QByteArray black(pitch*rows,'\0');
    QByteArray red(profile.red?pitch*rows:0,'\0');
    int darkPixels=0;
    for(int y=0;y<rows;++y){
        const auto *line=reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for(int x=0;x<profile.pins;++x){
            const QRgb c=line[x];
            const int r=qRed(c),g=qGreen(c),b=qBlue(c);
            const int offset=y*pitch+(x>>3);
            const char bit=static_cast<char>(1u<<(7-(x&7)));
            if(profile.red && r>120 && r>g*1.5 && r>b*1.5){
                red[offset]=static_cast<char>(red.at(offset)|bit);
            }else if(qMin(r,qMin(g,b))<150){
                black[offset]=static_cast<char>(black.at(offset)|bit);
                ++darkPixels;
            }
        }
    }
    if(darkPixels<50){
        if(error)*error="The rendered QL-800 label is blank or has no readable black QR/text content.";
        return {};
    }
    QJsonObject obj{{"profile",profile.key},{"rows",rows},
                     {"width_pixels",profile.pins},
                     {"black",QString::fromLatin1(black.toBase64())}};
    if(profile.red)obj.insert("red",QString::fromLatin1(red.toBase64()));
    if(QJsonDocument(obj).toJson(QJsonDocument::Compact).size()>3900000){
        if(error)*error="Generated QL-800 label exceeds the local print bridge request size.";
        return {};
    }
    return obj;
}

// Restrict all network calls to the exact local bridge endpoint. The bridge
// checks Origin and Host on both /health and /print, matching website calls.
struct BridgeResponse { int status=0; QJsonObject data; QString error; bool timeout=false; };
BridgeResponse bridgeRequest(QNetworkAccessManager &network,const QString &path,
                             const QJsonObject *body=nullptr){
    BridgeResponse out;
    const QUrl url(QString::fromLatin1(bridgeUrl)+path);
    QNetworkRequest req(url);
    req.setRawHeader("Origin",trustedAssetOrigin().toEncoded());
    req.setRawHeader("Cache-Control","no-store");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    if(body)req.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    QNetworkReply *reply=body
        ?network.post(req,QJsonDocument(*body).toJson(QJsonDocument::Compact))
        :network.get(req);
    QEventLoop loop;
    QTimer timeout;timeout.setSingleShot(true);
    QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
    QObject::connect(&timeout,&QTimer::timeout,&loop,[&](){out.timeout=true;reply->abort();});
    timeout.start(body?30000:6000);
    if(!reply->isFinished())loop.exec();
    timeout.stop();
    out.status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto networkError=reply->errorString();
    const QByteArray responseBody=reply->readAll();
    const QJsonDocument json=QJsonDocument::fromJson(responseBody);
    if(json.isObject())out.data=json.object();
    if(out.timeout)out.error="Local QL-800 bridge timed out. A job may have reached CUPS; check the printer before retrying.";
    else if(reply->error()!=QNetworkReply::NoError)out.error=networkError;
    else if(out.status!=200)out.error=out.data.value("error").toString(QString("HTTP %1").arg(out.status));
    else if(!json.isObject())out.error="Local QL-800 bridge returned a non-JSON response.";
    reply->deleteLater();
    return out;
}

// CUPS may advertise the same Brother QL-800 queue as "QL800" while the
// website bridge reports "QL-800". The bridge is the authoritative target
// for RAW print jobs; this check only confirms that both names identify the
// QL-800 model. Never accept other printers as aliases.
bool ql800PrinterAlias(const QString &queue){
    QString value=queue.trimmed().toUpper();
    value.remove(QRegularExpression(R"([\s_-])"));
    return value=="QL800" || value=="BROTHERQL800";
}
bool sameBridgePrinter(const QString &selected,const QString &bridge){
    if(!ql800PrinterAlias(selected) || !ql800PrinterAlias(bridge))return false;
    return true; // bridge /print always uses its own verified CUPS queue.
}

bool printViaWebsiteBridge(const QList<QJsonObject> &assets,const Layout &cfg,
                           const QString &printerName,QWidget *parent,QString *error){
    const auto profile=bridgeProfile(cfg);
    if(profile.pins==0){
        if(error)*error="The QL-800 direct bridge handles 62 mm black/red and 29 mm black continuous rolls only. Do not send die-cut or custom stock through generic PDF printing.";
        return false;
    }
    if(!ql800PrinterAlias(printerName)){
        if(error)*error="Choose the Brother QL-800 queue for direct continuous-roll printing.";
        return false;
    }
    QNetworkAccessManager network;
    network.setProxy(QNetworkProxy::NoProxy); // Loopback must never use a system HTTP proxy.
    const auto health=bridgeRequest(network,"/health");
    if(!health.error.isEmpty()){
        if(error)*error="The AssetForge website's local QL-800 print bridge is unavailable: "+health.error+
            "\nStart it on Fedora: systemctl --user restart assetforge-label-bridge.service";
        return false;
    }
    if(!health.data.value("ok").toBool()){
        if(error)*error="The AssetForge local print bridge did not report ready status.";
        return false;
    }
    const QString actualPrinter=health.data.value("printer").toString();
    if(!sameBridgePrinter(printerName,actualPrinter)){
        if(error)*error="The AssetForge website print bridge uses '"+actualPrinter+"' but AssetForge selected '"+printerName+"'. Both must be QL-800 printers; no print job was sent.";
        return false;
    }
    bool profileFound=false;
    for(const auto &item:health.data.value("profiles").toArray())
        if(item.toString()==profile.key)profileFound=true;
    if(!profileFound){
        if(error)*error="The running AssetForge print bridge does not support "+profile.key+". Update its website print bridge first.";
        return false;
    }
    if(health.data.value("orientation").toString()=="unconfigured"){
        if(error)*error="The QL-800 print bridge requires physical orientation calibration. Complete the website bridge calibration before printing.";
        return false;
    }
    const int count=assets.size()*qMax(1,cfg.copies);
    QProgressDialog progress("Sending QL-800 labels through AssetForge's working local print bridge…",
                             "Stop after current label",0,count,parent);
    progress.setWindowTitle("Printing via AssetForge QL-800 bridge");
    progress.setMinimumDuration(0);
    progress.setValue(0);
    int submitted=0;
    for(const auto &asset:assets){
        for(int c=0;c<qMax(1,cfg.copies);++c){
            QCoreApplication::processEvents();
            if(progress.wasCanceled()){
                if(error)*error=QString("Stopped after %1 of %2 label jobs. Check CUPS for submitted jobs before retrying.").arg(submitted).arg(count);
                return false;
            }
            QString why;
            const auto payload=bridgePayload(asset,cfg,&why);
            if(payload.isEmpty()){
                if(error)*error=QString("Label %1 not submitted: %2").arg(submitted+1).arg(why);
                return false;
            }
            const auto result=bridgeRequest(network,"/print",&payload);
            if(!result.error.isEmpty()||!result.data.value("ok").toBool()){
                if(error)*error=QString("QL-800 print stopped at label %1/%2. %3\n%4 job(s) were accepted earlier; don't resend those without checking the printer.")
                    .arg(submitted+1).arg(count).arg(result.error.isEmpty()?"Invalid response from AssetForge label bridge":result.error).arg(submitted);
                return false;
            }
            ++submitted;
            progress.setValue(submitted);
        }
    }
    return true;
}

bool validAsset(const QJsonObject &asset,QString *error){
    if(asset.value("asset_tag").toString().trimmed().isEmpty()){
        if(error)*error="Select an asset with a nonempty asset tag.";
        return false;
    }
    // Fail before producing a blank label if QR encoding is unavailable.
    const QString url=canonicalTarget(asset);
    if(url.isEmpty()){
        if(error)*error="This asset has no verified AssetForge website link. In Website connection, press Sync now after the server QR-link update. An offline-only asset cannot receive a website QR code until it exists on the website.";
        return false;
    }
    const QByteArray data=url.toUtf8();
    QRcode *probe=QRcode_encodeString(data.constData(),0,QR_ECLEVEL_M,QR_MODE_8,1);
    if(!probe){if(error)*error="Unable to encode the AssetForge website asset URL as a QR code.";return false;}
    QRcode_free(probe);
    return true;
}
}
namespace Label {
bool qaBridgePrinterAliases(QString *error){
    const QStringList names={"QL-800","QL800","QL 800","ql_800","Brother QL-800"};
    for(const auto &selected:names){
        for(const auto &bridge:names){
            if(!sameBridgePrinter(selected,bridge)){
                if(error)*error="Valid QL-800 printer alias rejected: '"+selected+"' / '"+bridge+"'.";
                return false;
            }
        }
    }
    for(const auto &invalid:QStringList{"","MFC-J6940DW","QL-700","QL-820NWB","QL800-BACKUP","QL800-extra"}){
        if(sameBridgePrinter(invalid,"QL-800") || sameBridgePrinter("QL800",invalid)){
            if(error)*error="Non-QL-800 printer alias incorrectly accepted: '"+invalid+"'.";
            return false;
        }
    }
    return true;
}
bool qaPrintBridgePayload(QString *error){
    if(canonicalTarget(QJsonObject{{"asset_tag","LOCAL-PROVISIONAL"}})!="" ||
       canonicalTarget(QJsonObject{{"website_url","https://evil.example/assets/123/"}})!="" ||
       canonicalTarget(QJsonObject{{"website_url","https://assets.example.org/assets/0/"}})!="" ||
       canonicalTarget(QJsonObject{{"website_url","https://assets.example.org/assets/123/"}})!="https://assets.example.org/assets/123/"){
        if(error)*error="QL-800 QR target QA: invalid or unauthorised asset URL accepted";
        return false;
    }
    for(const QString &stock:QStringList{"continuous-62","continuous-29"}){
        Layout cfg; cfg.stock=stock;cfg.length=75;cfg.height=75;cfg.width=stock=="continuous-62"?62:29;
        const QJsonObject asset{{"asset_tag","AssetForge-TEST-0001"},{"website_url","https://assets.example.org/assets/123/"},{"name","QL800 raster contract"},{"location","test bench"}};
        const QJsonObject payload=bridgePayload(asset,cfg,error);
        if(payload.isEmpty())return false;
        const int pins=stock=="continuous-62"?696:306;
        const int rows=payload.value("rows").toInt();
        if(rows>=qRound(75.0*300/25.4) || rows<150){
            if(error)*error="Auto-fit label did not shorten the previous 75 mm fixed cut";
            return false;
        }
        const QByteArray black=QByteArray::fromBase64(payload.value("black").toString().toLatin1());
        const QByteArray red=QByteArray::fromBase64(payload.value("red").toString().toLatin1());
        const int n=((pins+7)/8)*rows;
        if(payload.value("rows").toInt()!=rows || payload.value("width_pixels").toInt()!=pins ||
           black.size()!=n || (pins==696 ? red.size()!=n : !red.isEmpty())){
            if(error)*error="QL-800 bridge raster QA: invalid bitplane size or media profile";
            return false;
        }
        bool blackUsed=false;
        for(char value:black)if(value){blackUsed=true;break;}
        if(!blackUsed){if(error)*error="QL-800 bridge raster QA: empty black layer";return false;}
    }
    // A fixed label can only go to /print for supported continuous stock.
    Layout unsupported;unsupported.stock="diecut-62x29";
    if(!bridgePayload(QJsonObject{{"asset_tag","AssetForge"},{"website_url","https://assets.example.org/assets/123/"}},unsupported,nullptr).isEmpty()){
        if(error)*error="QL-800 bridge QA: unsupported die-cut media accepted";
        return false;
    }
    return true;
}
QJsonObject qaPrintBridgePayloadForProfile(const QString &profile,QString *error){
    Layout cfg;cfg.stock=profile;cfg.length=75;cfg.height=75;cfg.width=profile=="continuous-29"?29:62;
    return bridgePayload(QJsonObject{{"asset_tag","AssetForge-TEST-0001"},{"website_url","https://assets.example.org/assets/123/"},
                                     {"name","Website bridge test"},{"location","test"}},cfg,error);
}
bool qrAvailable(){
return true;
}
bool pdfToPath(const QList<QJsonObject> &assets,const QString &path,QString *error){
    if(assets.isEmpty()){
        if(error)*error="Select at least one asset to create labels.";return false;
    }
    for(const auto &asset:assets)if(!validAsset(asset,error))return false;
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(path);
    if(!render(printer,assets,error,layout()))return false;
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly) || f.size()<1024 || f.read(5)!="%PDF-"){
        if(error)*error="PDF output was not created correctly: "+path;
        return false;
    }
    return true;
}
bool pdfToPath(const QJsonObject &asset,const QString &path,QString *error){
    return pdfToPath(QList<QJsonObject>{asset},path,error);
}
// Custom label-specific print workflow: Qt's generic QPrintDialog exposes every
// driver media size, including irrelevant roll dimensions, and can overwrite the
// selected asset stock size. Use one dialog and send exact mm dimensions to CUPS.
bool print(const QList<QJsonObject> &assets,QWidget *parent,bool pdf,QString *error){
    if(assets.isEmpty()){
        if(error)*error="Select at least one asset row before printing.";
        return false;
    }
    for(const auto &asset:assets)if(!validAsset(asset,error))return false;
    QSettings saved("AssetForge","AssetForge");
    const Layout previous=layout();
    QDialog dialog(parent);
    dialog.setWindowTitle("AssetForge — Print labels");
    dialog.setMinimumWidth(690);
    dialog.resize(850,560);
    auto *outer=new QVBoxLayout(&dialog);
    auto *header=new QLabel("Print asset labels — choose only your actual stock size");
    QFont headerFont=header->font();headerFont.setBold(true);headerFont.setPointSize(headerFont.pointSize()+2);
    header->setFont(headerFont);
    outer->addWidget(header);
    auto *main=new QHBoxLayout;
    auto *form=new QFormLayout;
    auto *printerList=new QComboBox;
    printerList->setObjectName("AssetLabelPrinter");
    printerList->setMinimumWidth(240);
    // availablePrinterNames() is preferred by Qt over eagerly constructing
    // QPrinterInfo for every network printer.
    const QStringList printers=QPrinterInfo::availablePrinterNames();
    for(const auto &name:printers)printerList->addItem(name,name);
    // AssetForge has its own label-printer preference. The system default may
    // be a Brother MFC; favour QL-800 independently on the first 0.4.8 launch.
    QString ql800;
    const QRegularExpression qlName(R"((^|[^A-Za-z0-9])QL[-_ ]?800([^A-Za-z0-9]|$))",
                                    QRegularExpression::CaseInsensitiveOption);
    for(const auto &name:printers)if(name.contains(qlName)){ql800=name;break;}
    const QString stored=saved.value("label_printer_name").toString();
    QString initialPrinter;
    if(!saved.value("label_printer_preference_046",false).toBool() && !ql800.isEmpty())
        initialPrinter=ql800;
    else if(printers.contains(stored))initialPrinter=stored;
    else if(!ql800.isEmpty())initialPrinter=ql800;
    else initialPrinter=QPrinterInfo::defaultPrinterName();
    if(!printers.contains(initialPrinter)&&!printers.isEmpty())initialPrinter=printers.front();
    const int foundPrinter=printerList->findData(initialPrinter);
    if(foundPrinter>=0)printerList->setCurrentIndex(foundPrinter);
    form->addRow("Printer",printerList);

    auto *stock=new QComboBox;
    stock->setObjectName("AssetLabelMedia");
    stock->addItem("Die-cut · 62 × 29 mm","diecut-62x29");
    stock->addItem("Continuous · 62 mm black/red (DK-22251)","continuous-62");
    stock->addItem("Continuous · 29 mm black (DK-22210)","continuous-29");
    stock->addItem("Custom roll / label","custom");
    stock->addItem("A4 · multiple labels per sheet","a4");
    const int initialStock=stock->findData(previous.stock);
    stock->setCurrentIndex(initialStock<0?0:initialStock);
    form->addRow("Paper / roll",stock);
    auto *width=new QDoubleSpinBox;
    auto *height=new QDoubleSpinBox;
    auto *length=new QDoubleSpinBox;
    auto *gap=new QDoubleSpinBox;
    width->setObjectName("AssetLabelWidth");
    height->setObjectName("AssetLabelHeight");
    length->setObjectName("AssetLabelCutLength");
    gap->setObjectName("AssetLabelA4Spacing");
    for(auto *spin:{width,height,length,gap}){
        spin->setDecimals(1);spin->setRange(1,2000);spin->setSuffix(" mm");
    }
    gap->setRange(0,100);
    width->setValue(saved.value("label_width_mm",62).toDouble());
    height->setValue(saved.value("label_height_mm",29).toDouble());
    length->setValue(previous.length);
    gap->setValue(previous.gap);
    form->addRow("Label width",width);
    form->addRow("Label height",height);
    form->addRow("Cut length",length);
    auto *autoCut=new QCheckBox("Auto-fit: smallest readable/scannable label");
    autoCut->setObjectName("AssetLabelAutoCut");
    autoCut->setChecked(previous.autoCut);
    form->addRow("Length mode",autoCut);
    form->addRow("A4 spacing",gap);
    auto *qrScale=new QSpinBox;
    qrScale->setObjectName("AssetLabelQrScale");
    qrScale->setRange(50,160);qrScale->setSingleStep(10);qrScale->setSuffix(" %");
    qrScale->setValue(previous.qrScale);
    form->addRow("QR size (automatic = 100%)",qrScale);
    auto *copies=new QSpinBox;
    copies->setObjectName("AssetLabelCopies");
    copies->setRange(1,10000);
    copies->setValue(1); // Never inherit '2' from old per-user settings.
    form->addRow("Copies of each asset",copies);
    auto *textSize=new QSpinBox;
    textSize->setRange(25,300);textSize->setSuffix(" %");
    textSize->setValue(previous.textScale);
    form->addRow("Text size",textSize);
    auto *left=new QWidget;
    left->setLayout(form);
    main->addWidget(left,3);
    auto *right=new QVBoxLayout;
    auto *previewCaption=new QLabel("Label preview (first selected asset)");
    auto *preview=new QLabel;
    preview->setObjectName("AssetLabelLivePreview");
    preview->setAlignment(Qt::AlignCenter);
    preview->setMinimumSize(300,275);
    preview->setStyleSheet("QLabel#AssetLabelLivePreview{background:#101923;border:1px solid #566a86;border-radius:6px;}");
    auto *summary=new QLabel;
    summary->setWordWrap(true);
    right->addWidget(previewCaption);
    right->addWidget(preview,1);
    right->addWidget(summary);
    main->addLayout(right,3);
    outer->addLayout(main,1);
    auto *info=new QLabel;
    info->setWordWrap(true);
    info->setTextFormat(Qt::PlainText);
    outer->addWidget(info);
    auto *controls=new QHBoxLayout;
    auto *printButton=new QPushButton("Print labels");
    printButton->setObjectName("AssetLabelPrintNow");
    auto *pdfButton=new QPushButton("Save PDF…");
    auto *cancelButton=new QPushButton("Cancel");
    controls->addStretch();controls->addWidget(pdfButton);controls->addWidget(cancelButton);controls->addWidget(printButton);
    outer->addLayout(controls);
    printButton->setEnabled(!printers.isEmpty());
    if(printers.isEmpty()){
        info->setText("No system printer detected. Save PDF is still available. Configure a CUPS printer to enable printing.");
    }
    auto getLayout=[&](){
        Layout v=previous;
        v.stock=stock->currentData().toString();
        v.width=width->value();v.height=height->value();v.length=length->value();
        v.gap=gap->value();v.qrScale=qrScale->value();v.copies=copies->value();v.textScale=textSize->value();
        v.autoCut=autoCut->isChecked();
        return resolved(v);
    };
    const auto refresh=[&](){
        const QString type=stock->currentData().toString();
        const bool continuous=type.startsWith("continuous-");
        const bool editSize=type=="custom"||type=="a4";
        width->setReadOnly(!editSize);
        height->setReadOnly(!editSize);
        form->setRowVisible(length,continuous && !autoCut->isChecked());
        form->setRowVisible(autoCut,continuous);
        form->setRowVisible(gap,type=="a4");
        Layout current=getLayout();
        if(continuous && current.autoCut){
            current=effectiveLayout(assets.front(),current);
            height->blockSignals(true);height->setValue(current.height);height->blockSignals(false);
        }
        const QString size=current.a4?QString("A4 (labels %1 × %2 mm)").arg(current.width).arg(current.height)
            :QString("%1 × %2 mm").arg(current.width,0,'f',1).arg(current.height,0,'f',1);
        summary->setText(QString("%1 selected asset(s) × %2 copy/copies = %3 labels\nMedia: %4")
            .arg(assets.size()).arg(current.copies).arg(assets.size()*current.copies).arg(size));
        if(!printers.isEmpty()){
            info->setText(continuous
                ?"Brother QL-800 continuous stock prints via the existing AssetForge website bridge (RAW raster, correct roll and cut commands). No generic PDF page sizes are sent to CUPS."
                :"Print uses the selected queue. Match the loaded paper/roll; CUPS submission does not guarantee physical printing.");
        }
        QPixmap pixmap(370,288);
        pixmap.fill(QColor(16,24,34));
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing,true);
        const QRectF area(12,12,346,264);
        const double physicalW=current.a4?210.0:current.width;
        const double physicalH=current.a4?297.0:current.height;
        const double factor=qMin(area.width()/physicalW,area.height()/physicalH);
        const QRectF sheet(area.center().x()-physicalW*factor/2,area.center().y()-physicalH*factor/2,
                            physicalW*factor,physicalH*factor);
        if(current.a4){
            p.fillRect(sheet,Qt::white);
            const double margin=5*factor, g=current.gap*factor;
            const double labelW=current.width*factor,labelH=current.height*factor;
            const int columns=qMax(1,qFloor((sheet.width()-2*margin+g)/(labelW+g)));
            const int rows=qMax(1,qFloor((sheet.height()-2*margin+g)/(labelH+g)));
            const int n=qMin(assets.size()*current.copies,columns*rows);
            for(int i=0;i<n;++i){
                const QRectF cell(sheet.x()+margin+(i%columns)*(labelW+g),
                                  sheet.y()+margin+(i/columns)*(labelH+g),labelW,labelH);
                drawAsset(p,assets[i/current.copies],cell,current);
            }
        }else if(canonicalTarget(assets.front()).isEmpty()){
            p.fillRect(sheet,Qt::white);
            p.setPen(Qt::black);
            p.drawText(sheet.adjusted(5,5,-5,-5),Qt::AlignCenter|Qt::TextWordWrap,
                       "QR link unavailable. Sync with the AssetForge website first.");
        }else drawAsset(p,assets.front(),sheet,current);
        p.setPen(QColor(143,165,191));p.setBrush(Qt::NoBrush);p.drawRect(sheet);
        p.end();
        preview->setPixmap(pixmap);
    };
    const auto applyMedia=[&](){
        const QString type=stock->currentData().toString();
        if(type=="diecut-62x29"){
            width->setValue(62);height->setValue(29);
        }else if(type=="continuous-62"){
            width->setValue(62);height->setValue(length->value());
        }else if(type=="continuous-29"){
            width->setValue(29);height->setValue(length->value());
        }
    };
    const auto updatePrinterMedia=[&](){
        const bool ql=printerList->currentData().toString().contains(qlName);
        const int a4Index=stock->findData("a4");
        // A4 is irrelevant for the Brother QL-800, so omit it entirely.
        if(ql && a4Index>=0){
            if(stock->currentIndex()==a4Index)stock->setCurrentIndex(stock->findData("continuous-62"));
            stock->removeItem(a4Index);
        }else if(!ql && a4Index<0)stock->addItem("A4 · multiple labels per sheet","a4");
    };
    QObject::connect(stock,QOverload<int>::of(&QComboBox::currentIndexChanged),&dialog,[&](int){
        applyMedia();refresh();
    });
    QObject::connect(printerList,QOverload<int>::of(&QComboBox::currentIndexChanged),&dialog,[&](int){
        updatePrinterMedia();applyMedia();refresh();
    });
    QObject::connect(autoCut,&QCheckBox::toggled,&dialog,[&](bool){applyMedia();refresh();});
    QObject::connect(length,QOverload<double>::of(&QDoubleSpinBox::valueChanged),&dialog,[&](double){
        if(stock->currentData().toString().startsWith("continuous-"))height->setValue(length->value());
        refresh();
    });
    for(auto *spin:{width,height,gap})
        QObject::connect(spin,QOverload<double>::of(&QDoubleSpinBox::valueChanged),&dialog,[&](double){refresh();});
    for(auto *spin:{qrScale,copies,textSize})
        QObject::connect(spin,QOverload<int>::of(&QSpinBox::valueChanged),&dialog,[&](int){refresh();});
    updatePrinterMedia();
    applyMedia();
    refresh();
    int operation=0; // 1: CUPS print; 2: PDF. Cancel does not modify preferences.
    QObject::connect(printButton,&QPushButton::clicked,&dialog,[&](){operation=1;dialog.accept();});
    QObject::connect(pdfButton,&QPushButton::clicked,&dialog,[&](){operation=2;dialog.accept();});
    QObject::connect(cancelButton,&QPushButton::clicked,&dialog,&QDialog::reject);
    if(dialog.exec()!=QDialog::Accepted)return false;
    const Layout chosen=getLayout();
    if(chosen.width<=0 || chosen.height<=0 || chosen.width>2000 || chosen.height>2000 || chosen.length<=0){
        if(error)*error="Invalid media dimensions. Please correct the paper size and try again.";
        return false;
    }
    if(chosen.stock.startsWith("continuous-") && !chosen.autoCut){
        for(const auto &asset:assets)if(chosen.height+0.01<geometry(asset,chosen).cut){
            if(error)*error="Manual cut length cannot fit this asset's readable text and scannable QR. Enable Auto-fit or choose a longer length.";
            return false;
        }
    }
    bool ok=false;
    if(operation==2){
        QString suggested=assets.size()==1?assets.front().value("asset_tag").toString():"assetforge-label-sheet";
        suggested.replace(QRegularExpression("[^A-Za-z0-9._-]"),"_");
        QString path=QFileDialog::getSaveFileName(parent,"Save asset labels as PDF",
            QDir::homePath()+"/Downloads/"+suggested+".pdf","PDF (*.pdf)");
        if(path.isEmpty())return false;
        if(!path.endsWith(".pdf",Qt::CaseInsensitive))path+=".pdf";
        QPrinter pdfPrinter(QPrinter::HighResolution);
        pdfPrinter.setOutputFormat(QPrinter::PdfFormat);
        pdfPrinter.setOutputFileName(path);
        ok=render(pdfPrinter,assets,error,chosen);
        if(ok){
            QFile f(path);
            ok=f.open(QIODevice::ReadOnly)&&f.size()>=1024&&f.read(5)=="%PDF-";
            if(!ok && error)*error="PDF was not created correctly at "+path;
        }
    }else if(operation==1){
        const QString name=printerList->currentData().toString();
        if(name.isEmpty() || QPrinterInfo::printerInfo(name).isNull()){
            if(error)*error="Selected CUPS printer is no longer available. Select a different printer.";
            return false;
        }
        if(name.contains(qlName)){
            // QL-800 direct RAW path: the website's already calibrated bridge
            // owns media selection, bitplanes, raster commands and cutting.
            ok=printViaWebsiteBridge(assets,chosen,name,parent,error);
        }else{
            QPrinter native(QPrinter::HighResolution);
            native.setPrinterName(name);
            if(!native.isValid() || native.outputFormat()!=QPrinter::NativeFormat){
                if(error)*error="Cannot open the CUPS printer '"+name+"'. Check its connection.";
                return false;
            }
            native.setDocName("AssetForge asset labels");
            native.setDuplex(QPrinter::DuplexNone);
            native.setColorMode(chosen.stock=="continuous-62"?QPrinter::Color:QPrinter::GrayScale);
            ok=render(native,assets,error,chosen);
        }
    }
    if(ok){
        // Save only successful choices, keeping printer credentials out of QSettings.
        saved.setValue("label_stock",chosen.stock);
        saved.setValue("label_width_mm",width->value());
        saved.setValue("label_height_mm",height->value());
        saved.setValue("label_length_mm",length->value());
        saved.setValue("label_auto_cut",autoCut->isChecked());
        saved.setValue("label_gap_mm",gap->value());
        saved.setValue("label_qr_scale_pct",qrScale->value());
        // Copies are per-job, never persisted. New dialog always begins with one.
        saved.setValue("label_text_scale",textSize->value());
        if(operation==1){
            saved.setValue("label_printer_name",printerList->currentData().toString());
            saved.setValue("label_printer_preference_046",true);
        }
        saved.sync();
        if(saved.status()!=QSettings::NoError)
            QMessageBox::warning(parent,"Label settings","Label job completed but default settings could not be saved.");
    }
    return ok;
}
bool print(const QJsonObject &asset,QWidget *parent,bool pdf,QString *error){
    return print(QList<QJsonObject>{asset},parent,pdf,error);
}
}
