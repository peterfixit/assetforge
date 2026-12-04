#!/usr/bin/env python3
"""Prebuild source contract for AssetForge 0.4.11 label fixes.
A compiled Qt6 build, runtime dialog QA and PDF smoke test are also mandatory.
"""
from pathlib import Path
root=Path(__file__).resolve().parents[1]
cpp=(root/'src/label.cpp').read_text()
window=(root/'src/window.cpp').read_text()
main=(root/'src/main.cpp').read_text()
cmake=(root/'CMakeLists.txt').read_text()
cred=(root/'src/credential_store.cpp').read_text()
for feature in ('continuous-62','continuous-29','diecut-62x29','custom','a4',
                'QPrinterInfo::availablePrinterNames','QPrinter::PdfFormat','pdfToPath','%PDF-',
                'Cannot start label print rendering','printer.newPage()',
                'QL[-_ ]?800','label_printer_preference_046',
                'AssetLabelMedia', 'AssetLabelPrinter', 'AssetLabelLivePreview',
                'AssetLabelWidth', 'AssetLabelHeight','AssetLabelCutLength',
                'AssetLabelA4Spacing', 'AssetLabelQrScale','AssetLabelCopies',
                'Copies of each asset','copies->setValue(1)',
                'QR size (automatic = 100%)','qrScale->setValue(previous.qrScale)',
                'width->setValue(62);height->setValue(length->value())',
                'width->setValue(29);height->setValue(length->value())',
                'form->setRowVisible(gap,type=="a4")',
                'stock->removeItem(a4Index)',
                'QRcode_encodeString','drawQr(p,canonicalTarget(asset),qrBox)',
                'label_qr_scale_pct','AssetLabelAutoCut','label_auto_cut','canonicalTarget', 'effectiveLayout', 'geometry(asset,cfg).cut', 'pixelsPerModule<4.0', 'AssetLabelPrintNow','QPrinter::NativeFormat'):
    assert feature in cpp,feature
assert 'code39(' not in cpp, 'Unrequested linear barcode must not be drawn'
assert 'patterns=' not in cpp, 'Code39 fallback must be removed'
assert 'label_qr_mm' not in cpp, 'QR mm setting must use automatic percent scale'
assert 'saved.setValue("label_copies"' not in cpp, 'Copy count must not persist'
assert 'v.copies=1' in cpp, 'Old two-copy preference must be ignored'
assert '#include <QPrintDialog>' not in cpp and 'QPrintDialog dialog' not in cpp
for feature in ('AssetForge — Label stock and layout','QR size (auto = 100%)',
                'form->setRowVisible(gap,type=="a4")','width->setValue(62);height->setValue(29)',
                'Select one or more asset rows','Label PDF saved',
                'saveCredentialAsync','CredentialStore::load','CredentialStore::remove'):
    assert feature in window,feature
assert 'settings.setValue("label_copies"' not in window
save_path=window.split('void MainWindow::saveCredentialAsync(',1)[1].split('void MainWindow::scheduleAutomaticSync',1)[0]
assert 'setProgram(QStandardPaths::findExecutable("secret-tool"))' in save_path
assert '"store","--label"' in save_path and 'wallet->write(bytes)' in save_path
assert 'wallet->closeWriteChannel()' in save_path and "bytes.fill('\\0')" in save_path
assert 'QSettings' not in save_path and 'setArguments({token' not in save_path
assert 'saveCredentialAsync(remoteUrl_->text().trimmed(),checkedToken)' in window

assert '--qa-label-pdf' in main and '--qa-label-dialog' in main
assert 'copies->value()==1' in main and 'qr->value()==100' in main
assert 'secret-tool' in cred and 'store' in cred and 'lookup' in cred
assert 'pkg_check_modules(QRENCODE REQUIRED IMPORTED_TARGET libqrencode)' in cmake
print('PASS: 0.4.11 label dialog defaults, media coupling, QR-only rendering, required libqrencode and key store')

# QL-800 website bridge must be the ONLY continuous-roll print path.
for token in ('printViaWebsiteBridge(assets,chosen,name,parent,error)',
              'http://127.0.0.1:18769','https://assets.example.org',
              '62-black-red','29-black','width_pixels','QNetworkAccessManager',
              'QJsonDocument(*body)','if(name.contains(qlName))',
              'AssetForge print bridge supports only'):
    assert token in cpp,token
assert '--qa-ql800-bridge' in main
print('PASS: QL-800 continuous stock is directed to website native RAW raster bridge')

assert 'network.setProxy(QNetworkProxy::NoProxy)' in cpp
assert 'bridgeRequest(network,"/health")' in cpp and 'bridgeRequest(network,"/print",&payload)' in cpp
assert 'The QL-800 direct bridge handles 62 mm' in cpp
print('PASS: uses fixed local website print bridge and disallows implicit network proxy')

# The original 0.4.7 check incorrectly compared exact CUPS queue spellings.
assert 'if(actualPrinter!=printerName)' not in cpp
assert 'sameBridgePrinter(printerName,actualPrinter)' in cpp
assert 'value=="QL800" || value=="BROTHERQL800"' in cpp
assert 'bool qaBridgePrinterAliases(QString *error)' in cpp
assert '--qa-ql800-printer-alias' in main
print('PASS: CUPS QL800/QL-800 spelling mismatch guarded and offline Qt QA included')

store=(root/'src/store.cpp').read_text()
assert 'website_url TEXT NOT NULL' in store
assert '"website_url"' in store
assert 'remote.remove("website_url")' in store
assert 'asset.value("asset_tag").toString().trimmed().toUtf8()' not in cpp
assert 'QR link unavailable' in cpp
assert 'Manual cut length is too short' in cpp
print('PASS: verified AssetForge URL, minimal auto-fit cut, and false-QR prevention')
