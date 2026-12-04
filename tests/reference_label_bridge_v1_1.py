#!/usr/bin/env python3
"""AssetForge QL-800 loopback-only RAW raster bridge, no Python packages required.

The website https://assets.example.org creates black (and optional red) 300 DPI
bitplanes from its live label preview, and posts one label per request.
All print requests are restricted to the exact website Origin and local socket.
"""
import argparse
import base64
import binascii
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import threading

ORIGIN = 'https://assets.example.org'
PROFILES = {
    '62-black-red': {'width': 62, 'pins': 696, 'left': 12, 'right': 12, 'colour': True},
    '29-black': {'width': 29, 'pins': 306, 'left': 408, 'right': 6, 'colour': False},
}
DPI = 300
PRINT_LOCK = threading.Lock()


def build_raster(data):
    profile = data.get('profile')
    if profile not in PROFILES:
        raise ValueError('Unknown roll profile')
    p = PROFILES[profile]
    rows = data.get('rows')
    if type(rows) is not int or not 150 <= rows <= 11811:
        raise ValueError('Continuous tape must be between 12.7 and 1000 mm')
    if data.get('width_pixels') != p['pins']:
        raise ValueError('Printed width does not match selected roll')
    pitch = (p['pins']+7)//8
    expected = pitch*rows
    def read_plane(name):
        value=data.get(name, '')
        if not isinstance(value, str):
            raise ValueError(f'Invalid {name} bitplane')
        try:
            result=base64.b64decode(value,validate=True)
        except (binascii.Error, ValueError) as e:
            raise ValueError(f'Invalid base64 {name}') from e
        if len(result)!=expected:
            raise ValueError(f'Invalid {name} size: expected {expected} bytes')
        return result
    black=read_plane('black')
    red=read_plane('red') if p['colour'] else None
    if not p['colour'] and data.get('red'):
        raise ValueError('29 mm black stock does not support red printing')
    if not any(black):
        raise ValueError('Black layer is blank')
    stream=bytearray(b'\0'*400)
    stream+=b'\x1b\x40'                     # initialize
    stream+=b'\x1b\x69\x61\x01'             # raster mode
    stream+=b'\x1b\x69\x7a'+bytes((0x86,0x0A,p['width'],0))
    stream+=struct.pack('<I',rows)+b'\0\0'
    stream+=b'\x1b\x69\x4d\x40'             # auto-cut on
    stream+=b'\x1b\x69\x41\x01'             # cut every label
    stream+=b'\x1b\x69\x4b'+(b'\x09' if p['colour'] else b'\x08')
    stream+=b'\x1b\x69\x64\x23\x00'        # 35-dot margin
    stream+=b'\x4d\x00'                     # uncompressed
    extra = pitch*8-p['pins']
    for y in range(rows):
        def raster_line(plane):
            bits = int.from_bytes(plane[y*pitch:(y+1)*pitch], 'big') >> extra
            full=bits << p['right']
            return full.to_bytes(90,'big')
        b=raster_line(black)
        if p['colour']:
            stream+=b'\x77\x01\x5a'+b
            stream+=b'\x77\x02\x5a'+raster_line(red)
        else:
            stream+=b'\x67\x00\x5a'+b
    stream+=b'\x1a'                          # print, feed, cut
    return bytes(stream),profile,rows


class Handler(BaseHTTPRequestHandler):
    server_version='AssetForge-LabelBridge/1.0'
    def log_message(self, fmt, *args):
        sys.stderr.write('AssetForge label bridge: %s\n' % (fmt % args))
    def cors(self):
        self.send_header('Access-Control-Allow-Origin',ORIGIN)
        self.send_header('Vary','Origin')
        self.send_header('Access-Control-Allow-Methods','GET, POST, OPTIONS')
        self.send_header('Access-Control-Allow-Headers','Content-Type')
        self.send_header('Access-Control-Allow-Private-Network','true')
        self.send_header('Cache-Control','no-store')
    def reply(self,status,data):
        payload=json.dumps(data,ensure_ascii=False).encode('utf-8')
        self.send_response(status)
        self.cors()
        self.send_header('Content-Type','application/json; charset=utf-8')
        self.send_header('Content-Length',str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)
    def allowed(self):
        if self.headers.get('Origin') != ORIGIN:
            self.reply(403,{'error':'Only assets.example.org may use the local print bridge'})
            return False
        port=self.server.server_port
        if self.headers.get('Host') not in (f'127.0.0.1:{port}',f'localhost:{port}'):
            self.reply(403,{'error':'Invalid local host'})
            return False
        return True
    def do_OPTIONS(self):
        if not self.allowed(): return
        self.send_response(204);self.cors();self.send_header('Content-Length','0');self.end_headers()
    def do_GET(self):
        if not self.allowed():return
        if self.path != '/health':
            self.reply(404,{'error':'Not found'});return
        self.reply(200,{'ok':True,'version':'1.0','printer':self.server.printer,'profiles':list(PROFILES)})
    def do_POST(self):
        if not self.allowed():return
        if self.path != '/print':
            self.reply(404,{'error':'Not found'});return
        if self.headers.get('Content-Type','').split(';')[0].strip() != 'application/json':
            self.reply(415,{'error':'JSON required'});return
        try:
            n=int(self.headers.get('Content-Length','0'))
            if n <= 0 or n > 4_000_000:
                raise ValueError('Print job too large or empty')
            obj=json.loads(self.rfile.read(n))
            if not isinstance(obj,dict):
                raise ValueError('Print request must be a JSON object')
            raw,profile,rows=build_raster(obj)
            if not PRINT_LOCK.acquire(blocking=False):
                self.reply(409,{'error':'Another label is being submitted. Retry.'});return
            try:
                with tempfile.NamedTemporaryFile(prefix='assetforge-label-',suffix='.qlraw',delete=False) as temp:
                    temp.write(raw); path=temp.name
                try:
                    result=subprocess.run(['lp','-d',self.server.printer,'-o','raw','-t',f'AssetForge {profile} cut per label',path],capture_output=True,text=True,timeout=20)
                finally:
                    os.unlink(path)
                if result.returncode:
                    self.reply(503,{'error':f'CUPS rejected job: {result.stderr.strip()[:300]}'})
                else:
                    self.reply(200,{'ok':True,'job':result.stdout.strip(),'profile':profile,'rows':rows})
            finally:
                PRINT_LOCK.release()
        except (ValueError,TypeError,json.JSONDecodeError) as e:
            self.reply(400,{'error':str(e)})
        except (OSError,subprocess.TimeoutExpired) as e:
            self.reply(503,{'error':'Could not submit to CUPS: '+str(e)})


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--printer',default='QL-800')
    ap.add_argument('--port',type=int,default=18769)
    args=ap.parse_args()
    if not shutil.which('lp'):
        sys.exit('Missing lp command: Fedora: sudo dnf install cups')
    server=ThreadingHTTPServer(('127.0.0.1',args.port),Handler)
    server.printer=args.printer
    print(f'AssetForge label bridge on http://127.0.0.1:{args.port} -> {args.printer}',flush=True)
    server.serve_forever()
if __name__=='__main__':
    main()
