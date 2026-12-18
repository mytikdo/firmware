"""Loopback-only HTTP adapter for the real C++ setup service, not a fake UI API."""
import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import secrets
import subprocess
import threading

ROOT=Path(__file__).resolve().parents[1]
CSP="default-src 'self'; script-src 'self'; style-src 'self'; img-src 'self' data:; connect-src 'self'; base-uri 'none'; frame-ancestors 'none'; form-action 'self'"

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--port',type=int,default=8787)
    parser.add_argument('--state',type=Path,default=ROOT/'.dev/web-state.bin')
    args=parser.parse_args();args.state.parent.mkdir(parents=True,exist_ok=True)
    backend=subprocess.Popen([str(ROOT/'.dev/bin/web-backend'),str(args.state.resolve()),secrets.token_hex(16)],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True,bufsize=1)
    lock=threading.Lock()
    origin=f'http://127.0.0.1:{args.port}'
    class Handler(BaseHTTPRequestHandler):
        def log_message(self,*_): pass
        def send(self,code,data,mime='application/json; charset=utf-8'):
            if isinstance(data,dict):data=json.dumps(data,ensure_ascii=False,separators=(',',':')).encode()
            self.send_response(code);self.send_header('Content-Type',mime);self.send_header('Content-Length',str(len(data)))
            self.send_header('Cache-Control','no-store');self.send_header('X-Content-Type-Options','nosniff')
            self.send_header('Content-Security-Policy',CSP);self.send_header('X-Frame-Options','DENY');self.end_headers();self.wfile.write(data)
        def do_GET(self): self.handle_request()
        def do_POST(self): self.handle_request()
        def handle_request(self):
            if self.headers.get('Host')!=f'127.0.0.1:{args.port}' or self.headers.get('Origin',origin)!=origin:
                self.send(403,{'ok':False,'error':'Bitte die lokale Vorschau direkt öffnen.'});return
            if self.path.startswith('/api/'):
                try:
                    size=int(self.headers.get('Content-Length','0'))
                    if size<0 or size>8192:raise ValueError()
                    if self.command=='POST' and not self.headers.get('Content-Type','').startswith('application/x-www-form-urlencoded'):
                        self.send(415,{'ok':False,'error':'Ungültiges Eingabeformat.'});return
                    body=self.rfile.read(size).decode('utf-8')
                    token=self.headers.get('X-FlipDo-Token','')
                    if any(c in self.path+token+body for c in '\r\n\t'):raise ValueError()
                    with lock:
                        backend.stdin.write(f'{self.command}\t{self.path}\t{token}\t{body}\n');backend.stdin.flush()
                        result=json.loads(backend.stdout.readline())
                    if self.path=='/api/state':result['data']['mode']='simulator'
                    self.send(result['code'],result['data'])
                except (ValueError,BrokenPipeError):self.send(400,{'ok':False,'error':'Die Eingaben konnten nicht verarbeitet werden.'})
                return
            assets={'/':('index.html','text/html; charset=utf-8'),'/app.js':('app.js','application/javascript; charset=utf-8'),'/style.css':('style.css','text/css; charset=utf-8')}
            preview_assets={'/display':('display.html','text/html; charset=utf-8'),'/display.css':('display.css','text/css; charset=utf-8'),'/display-app.mjs':('display-app.mjs','application/javascript; charset=utf-8'),'/display-model.mjs':('display-model.mjs','application/javascript; charset=utf-8')}
            if self.command=='GET' and self.path in preview_assets and (ROOT/'preview').is_dir():
                name,mime=preview_assets[self.path];self.send(200,(ROOT/'preview'/name).read_bytes(),mime);return
            if self.command!='GET' or self.path not in assets:self.send(404,{'ok':False,'error':'Nicht gefunden.'});return
            name,mime=assets[self.path];self.send(200,(ROOT/'web'/name).read_bytes(),mime)
    server=ThreadingHTTPServer(('127.0.0.1',args.port),Handler)
    print(f'TikDo Rechner-Vorschau: {origin}',flush=True)
    print(f'Zustand nur auf diesem Rechner: {args.state}',flush=True)
    try:server.serve_forever()
    except KeyboardInterrupt:pass
    finally:server.server_close();backend.stdin.close();backend.wait(timeout=5)

if __name__=='__main__':main()
