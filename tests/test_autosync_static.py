#!/usr/bin/env python3
"""Source-level contract checks; real Qt GUI tests execute on Fedora."""
from pathlib import Path
r=Path(__file__).resolve().parents[1]
w=(r/"src/window.cpp").read_text()
h=(r/"src/window.h").read_text()
m=(r/"src/main.cpp").read_text()
checks={
"periodic background sync":'autoSyncTimer_->setInterval(60000)' in w,
"startup saved token":'wallet->setArguments({"lookup","application","assetforge","server",url})' in w,
"non-blocking wallet save":'void MainWindow::saveCredentialAsync' in w and 'connect(wallet,&QProcess::started' in w,
"non-blocking wallet lookup":'connect(wallet,&QProcess::finished' in w,
"automatic connection and immediate sync":'syncNow(true);' in w and 'void MainWindow::testConnection(bool automatic)' in w,
"local edit debounce":'editSyncTimer_->setInterval(1800)' in w and 'scheduleAutomaticSync();refreshAll();' in w,
"no overlapping synchronisations":'if(syncInFlight_)' in w and 'syncAgainAfterCurrent_' in w,
"silent success notification":'QMessageBox::information(this,"Label job accepted"' not in w and 'QMessageBox::information(this,"Label PDF saved"' not in w,
"no modal on missing link":'if(error.contains("no verified AssetForge website link"' in w,
"one non-modal popup per outage":'if(automatic && failureNotified_)return;' in w and 'setWindowModality(Qt::NonModal)' in w,
"quiet local mode":'if(!websiteConfigured())return;' in w and 'website_paused' in w,
"status shown locally":'setWebsiteStatus("Last synced "' in w and 'syncBadge_->setText(message)' in w,
"pending changes are inspectable":'void MainWindow::showPendingChanges()' in w and 'QAbstractItemView::NoEditTriggers' in w,
"held queue is download-only":'if(!held && !pendingReviewOpen_)for(const auto &change:store_.outbox())' in w and 'sentIds.contains(ack.toString())' in w,
"tests included":'--qa-auto-sync-ui' in m and '--qa-sync-safety' in m,
"timers in window state":all(x in h for x in ['autoSyncTimer_', 'editSyncTimer_', 'credentialCheckTimer_']),
}
for item,passed in checks.items():
    print(('PASS' if passed else 'FAIL')+': '+item)
if not all(checks.values()):raise SystemExit(1)
