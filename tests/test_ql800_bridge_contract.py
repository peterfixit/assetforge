#!/usr/bin/env python3
"""Check actual compiled Qt raster output against the website bridge's parser.

Read-only. No service calls or physical print jobs. Requires built AssetForge.
"""
import base64
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[1]
exe=Path(sys.argv[1]) if len(sys.argv)>1 else ROOT/'build/assetforge'
spec=importlib.util.spec_from_file_location('website_bridge_reference',ROOT/'tests/reference_label_bridge_v1_1.py')
ref=importlib.util.module_from_spec(spec)
spec.loader.exec_module(ref)
for stock,profile,pins in [('continuous-62','62-black-red',696),('continuous-29','29-black',306)]:
    env=dict(os.environ,QT_QPA_PLATFORM='offscreen')
    result=subprocess.run([str(exe),'--qa-ql800-payload',stock],capture_output=True,text=True,timeout=30,env=env)
    assert result.returncode==0,(stock,result.stderr)
    payload=json.loads(result.stdout)
    assert payload['profile']==profile
    assert payload['width_pixels']==pins
    assert 150<=payload['rows']<750, 'Default auto-fit must be substantially shorter than 75 mm'
    pitch=(pins+7)//8
    assert len(base64.b64decode(payload['black'],validate=True))==pitch*payload['rows']
    assert ('red' in payload)==(pins==696)
    assert sum(base64.b64decode(payload['black']))>0
    if pins==696:
        assert sum(base64.b64decode(payload['red']))>0,'Asset tag is expected red on DK-22251'
    # v1.1 bridge is the wire-format reference. Actual calibrated v2 applies
    # the saved mirror setting on the server before sending Brother raster.
    raw,got_profile,got_rows=ref.build_raster(payload)
    assert got_profile==profile and got_rows==payload['rows']
    assert raw.endswith(b'\x1a')
    assert b'\x1b\x69\x41\x01' in raw # cut each label
    assert b'\x1b\x69\x4b'+(b'\x09' if pins==696 else b'\x08') in raw
    print('PASS',stock,'pins',pins,'rows',got_rows,'bytes',len(raw),'Brother native cut commands')
print('PASS: actual Qt-generated bitplanes are compatible with the working AssetForge website bridge')
