# AssetForge website sync API v1

This describes the desktop protocol for a compatible server. The public desktop release does not install or operate a server.

## Authentication and roles
- Use an authorised authenticated API endpoint over HTTPS. The desktop client sends
  `Authorization: Bearer <short-lived-per-user token>` and optionally stores the token in the OS credential wallet.
- Django must enforce the logged-in employee's role/group permissions per entity and operation.
- Never expose server credentials, database credentials, or admin tokens to desktop clients.
- Tokens, customer information and sensitive documents must never be written to diagnostic logs.
- A dedicated API token or OAuth flow with narrow scopes is preferred; do not reuse an admin session cookie.

## Handshake

`GET /api/assetforge/v1/capabilities/`

```json
{
  "api_version": 1,
  "supports_sync": true,
  "entities": ["asset", "inspection", "fault", "work_order", "service", "release"],
  "server_time": "2026-11-13T00:00:00Z"
}
```

## Manual transactional sync

`POST /api/assetforge/v1/sync/`, `Content-Type: application/json`

```json
{
  "client_id": "stable-client-uuid",
  "cursor": "opaque-server-cursor-or-empty",
  "changes": [
    {
      "outbox_id": "unique-operation-uuid",
      "kind": "asset",
      "id": "asset-uuid",
      "action": "upsert",
      "record": {"id": "asset-uuid", "asset_tag": "FORK-001", "name": "Forklift", "server_rev": "opaque-revision"}
    }
  ]
}
```

Response:

```json
{
  "accepted": ["unique-operation-uuid"],
  "records": [
    {"kind": "asset", "revision": "revision-2", "record": {"id": "asset-uuid", "asset_tag": "FORK-001", "name": "Forklift", "updated_utc": "2026-11-13T00:00:00Z"}}
  ],
  "conflicts": [],
  "cursor": "opaque-next-cursor"
}
```

Server implementation requirements:
1. Authenticate **before** reading or applying any changes; authorise each operation by AssetForge role/group.
2. Make every outbox operation idempotent using `(client_id, outbox_id)` and stable UUID IDs.
3. Use server-side transactions. If any item fails, reject the batch or return an explicit per-operation result. Never acknowledge an operation that was not committed.
4. Enforce optimistic concurrency using the client's `server_rev`: return revision conflicts instead of overwriting server data.
5. Map application fields and workflow rules to real Django asset, fault, prestart, service, work-order and employee records; don't duplicate existing website tables.
6. Preserve isolation rules: critical defects isolate assets; resolved faults never automatically release them; release requires an authorised, auditable action.
7. Return assets before activity records in `records` so client foreign keys resolve.
8. Return only changes authorised for the current identity. Use an opaque cursor robust to pagination and deletion tombstones.
9. Rate-limit, audit and validate data on the server. Never accept a client-asserted staff role or supervisor identity as authoritative.
10. Document attachments are intentionally excluded from general sync until separately designed authenticated binary upload/download and version conflict handling are implemented.

The desktop app currently performs this client handshake and offers an explicit manual
sync action. Until a compatible server adapter is deployed, the app remains fully usable
in standalone mode and displays a connection error instead of touching AssetForge data.

## Implemented scope (0.4.0 beta)

- Versioned authenticated capabilities and sync endpoints are included in the optional Django bridge.
- Full snapshot pull uses the canonical AssetForge `Asset`, `AssetDetail`, `AssetFault`,
  `AssetWorkOrder`, `AssetService`, and `AssetPrestart` models.
- Manager-authorised asset add/edit, new work order and service records, and employee fault
  reporting are synchronised. Critical faults isolate the asset and write an audit event.
- Imported website rows receive stable desktop UUID mappings. Replayed outbox IDs are
  idempotent and mismatched requests with reused IDs are refused.
- Existing records require matching optimistic revisions. Offline mismatches are reported as
  conflicts and retained locally, not silently overwritten.
- Full snapshot sync rechecks website edits each time rather than relying on a change feed.
  This is suited to initial installations; large registers will eventually need pagination.
- Individual fault resolution, prestart checklist submission, release/return-to-service,
  document upload, employee assignment and deletion are not accepted by this version's API.
- The exact schema and live authorised behaviour cannot be established without testing the
  installed AssetForge website. A passing local C++ build does **not** prove website integration.

## AssetForge 0.4.3 form/schema changes

The desktop locally supports `registration`, `description`, `purchase_date`,
`purchase_invoice`, and `purchase_invoice_name`. The invoice is copied into
private local storage and **not** included in JSON synchronisation. `purchase_date`
requires an additive website data model before it can be synced.

The existing AssetForge website API does not automatically gain these capabilities
when the desktop AppImage is updated. The currently deployed website source must
be collected and audited before the website change is applied. The existing
`Asset.category` has fixed model choices, so merely switching its HTML input
from a `<select>` to free text would reject arbitrary custom categories.

For a multi-client environment the website must allocate final asset numbers in
an atomic database transaction; locally suggested AssetForge numbers are provisional.
The existing API rejects duplicate tags and preserves offline records as
conflicts until a server-side reservation/allocation protocol is deployed.
