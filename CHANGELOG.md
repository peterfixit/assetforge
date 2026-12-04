## 1.0.0

- Native Linux Wayland desktop release with offline asset tracking, maintenance records, and labels.
- Optional website connection with automatic checks and sync. Held queues stay on hold during upgrade.
- Pending changes default to uploadable records. Click a queued value and then Upload to send that field without overwriting unselected website fields.
- Website-only actions and unsupported fields remain separate; no server upgrade is required for this desktop release.

## 0.4.17

- Show which pending records can upload, and default to those records after comparing with the website. Desktop In Use and website Available map to the same website Active status.

## 0.4.16

- Click a queued value in the existing comparison and choose Upload. No separate field picker. Only that supported field is sent on existing assets.

## 0.4.15

- Make the queued value clickable and add a labelled checkbox plus selection count in conflict review. Keep every field unselected initially and keep the website value unless explicitly chosen.

## 0.4.14

- Stale asset edits with an exact website record can be resolved field by field. Unselected fields retain website values; choices start unchecked.
- The website record and revision are rechecked immediately before upload. Conflicts, identity mismatches, unsupported workflows and uncertain acknowledgments never clear a queued operation.

## 0.4.13

- Pending Changes compares each queued snapshot with the authenticated website record side by side.
- Upload rechecks the website and sends only the selected eligible operation. Stale revisions, ID conflicts, and website-only workflows cannot be forced.
- Delete removes only one local queue entry after a private backup. The review hold stays active until the queue is empty and future automatic uploads are explicitly enabled.

## 0.4.12

- Connections are checked automatically. A configured website shows one non-blocking alert per outage; local-only mode never syncs or shows connection warnings.
- Background sync continues every minute and after edits while connected. Existing pending snapshots are held for review at upgrade; downloads can continue.
- Pending Changes lists queued operations and their saved snapshots. Enabling uploads from a held queue requires explicit confirmation and writes a private local database backup first.

# AssetForge 0.4.11 Beta — Automatic and silent sync

- Auto-connect with saved AssetForge token at startup; sync immediately after connection.
- Retry connectivity and sync every 60 seconds while open; local changes sync after a 1.8-second debounce.
- Sync checks are asynchronous, coalesced and never overlap. Local queued edits are preserved offline and on server failure.
- No success/progress pop-ups for sync or printing; print success and missing website QR link appear in the Assets page.
- Hard sync/authorization errors may show one modal warning per distinct failure until recovery. Transient network outage is retried silently.
- Current Website connection page shows status, remaining local edits, and retains optional manual Test/Sync.
- No changes to server API/print bridge; no token stored in plaintext.
- The local SQLite database remains at its existing path and is never replaced by the installer.

## QA status

Static and offline mock packaging tests can run in the build environment. Real C++/Qt6 compilation, KDE Wallet and live AssetForge sync require the user's Fedora PC.
