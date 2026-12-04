#!/usr/bin/env python3
"""Static source integration regression where Qt6 isn't installed in the build environment.
Does not substitute for ctest, AppImage smoke, or real website tests.
"""
from pathlib import Path
import re, sqlite3, tempfile
root=Path(__file__).resolve().parents[1]
store=(root/'src/store.cpp').read_text()
ui=(root/'src/window.cpp').read_text()
contract=(root/'docs/website-api-contract.md').read_text()
assert 'categoryOptions() const' in store
assert 'nextAssetTag() const' in store
assert 'data.remove("purchase_invoice")' not in store # remote object is sanitised
assert 'remote.remove("purchase_invoice")' in store
assert 'remote.remove("purchase_invoice_name")' in store
for k in ('registration','description','purchase_date','purchase_invoice','purchase_invoice_name'):
    assert k in store
for k in ('Category (select or type new)','Purchase date','Next service date','Registration','Purchase invoice'):
    assert k in ui
assert 'setCalendarPopup(true)' in ui
assert 'purchase_invoice' in contract
# Execute the actual CREATE TABLE statement from the client source in a Python SQLite sandbox.
match=re.search(r'"(CREATE TABLE IF NOT EXISTS assets [^"]+)"',store)
assert match,'Asset SQL missing'
with tempfile.TemporaryDirectory() as d:
    db=sqlite3.connect(f'{d}/test.sqlite')
    db.execute(match.group(1))
    db.execute("INSERT INTO assets(id,asset_tag,name,created_utc,updated_utc) VALUES(?,?,?,?,?)",('1','AssetForge-000001','Test','a','a'))
    fields={row[1] for row in db.execute('PRAGMA table_info(assets)')}
    assert {'registration','description','purchase_date','purchase_invoice','purchase_invoice_name'}<=fields
    assert db.execute('SELECT name FROM assets WHERE id=?',('1',)).fetchone()[0]=='Test'
    db.close()
print('PASS: additive schema, field wiring, optional calendars, local-only invoice sync')
