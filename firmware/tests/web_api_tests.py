"""Real loopback HTTP + native C++ service, isolated from the user's saved tasks."""
from contextlib import contextmanager
import json
from pathlib import Path
import signal
import socket
import subprocess
import sys
import tempfile
import time
from urllib.error import HTTPError, URLError
from urllib.parse import urlencode
from urllib.request import Request, urlopen

ROOT = Path(__file__).resolve().parents[1]
checks = 0


def check(value, description):
    global checks
    checks += 1
    assert value, description


@contextmanager
def server(state):
    with socket.socket() as sock:
        sock.bind(('127.0.0.1', 0))
        port = sock.getsockname()[1]
    proc = subprocess.Popen([sys.executable, str(ROOT/'scripts/web_preview.py'), '--port', str(port), '--state', str(state)], stdout=subprocess.DEVNULL)
    base = f'http://127.0.0.1:{port}'
    try:
        for _ in range(100):
            if proc.poll() is not None:
                raise RuntimeError('Preview server exited')
            try:
                with urlopen(base+'/api/state', timeout=2):
                    break
            except (URLError, TimeoutError):
                time.sleep(.05)
        else:
            raise RuntimeError('Preview server did not start')
        yield base
    finally:
        proc.send_signal(signal.SIGINT)
        proc.wait(timeout=5)


def request(base, path, data=None, token='', headers=None):
    head = {'X-FlipDo-Token': token}
    if data is not None:
        head['Content-Type'] = 'application/x-www-form-urlencoded'
    head.update(headers or {})
    body = data.encode() if isinstance(data, str) else urlencode(data).encode() if data is not None else None
    req = Request(base+path, data=body, headers=head)
    try:
        response = urlopen(req, timeout=3)
    except HTTPError as error:
        response = error
    with response:
        raw = response.read()
        result = json.loads(raw) if response.headers['Content-Type'].startswith('application/json') else raw
        return response.status, result, response.headers


def main():
    with tempfile.TemporaryDirectory(prefix='flipdo-http-') as tmp:
        state = Path(tmp)/'state.bin'
        with server(state) as base:
            code, initial, _ = request(base, '/api/state')
            check(code == 200 and initial['mode'] == 'simulator', 'initial state')
            token = initial['token']
            for path in ('/', '/app.js', '/style.css', '/display', '/display.css', '/display-app.mjs', '/display-model.mjs'):
                code, content, headers = request(base, path)
                if path.startswith('/display') and not (ROOT/'preview').is_dir():
                    check(code == 404, 'no desktop preview in firmware snapshot')
                    continue
                check(code == 200 and len(content) > 100 and "script-src 'self'" in headers['Content-Security-Policy'], path)
            check(request(base, '/api/state', headers={'Host':'attacker.invalid'})[0] == 403, 'host guard')
            check(request(base, '/api/touch', {}, token, {'Origin':'https://attacker.invalid'})[0] == 403, 'origin guard')
            check(request(base, '/api/touch', {}, 'wrong')[0] == 403, 'token guard')
            check(request(base, '/api/touch', '{}', token, {'Content-Type':'application/json'})[0] == 415, 'content type')
            check(request(base, '/api/touch', 'a=1&a=2', token)[0] == 400, 'duplicate fields')
            check(request(base, '/api/touch', 'a='+'x'*8192, token)[0] == 400, 'oversized body')
            f = dict(revision=initial['state']['revision'], timezone='Europe/Berlin', utc='2026-11-15T08:00:00Z', restartPeriods='0', requestId='http-save')
            for i in range(6):
                for key, value in dict(enabled='1' if i == 0 else '0', name='Hasen füttern', repeat='daily', time='06:00', days='127', anchor='2026-11-15').items():
                    f[f't{i}_{key}'] = value
            code, preview, _ = request(base, '/api/preview', f, token)
            check(code == 200 and preview['state']['tasks'][0]['name'] == 'Hasen füttern' and not state.exists(), 'preview never writes')
            code, saved, _ = request(base, '/api/save', f, token)
            check(code == 200 and saved['saved'] and len(state.read_bytes()) == 488, 'save durable format')
            stamp = state.stat().st_mtime_ns
            check(request(base, '/api/save', f, token)[1] == saved and state.stat().st_mtime_ns == stamp, 'lost acknowledgement retry')
            persisted = state.read_bytes()
            check(request(base, '/api/training/start', {}, token)[0] == 200, 'training start')
            request(base, '/api/sim-button', {'long':'0'}, token)
            check(request(base, '/api/state')[1]['trainingDone'], 'training short')
            request(base, '/api/sim-button', {'long':'1'}, token)
            check(not request(base, '/api/state')[1]['trainingDone'] and state.read_bytes() == persisted, 'training long isolated')
            check(request(base, '/api/network')[1]['state'] == 'offline', 'network starts offline')
            check(request(base, '/api/network/connect', {'ssid':'Demo Zuhause','password':'flipdo-demo'}, 'wrong')[0] == 403, 'network mutation token')
            request(base, '/api/network/scan', {}, token)
            network = request(base, '/api/network')[1]
            check(len(network['networks']) == 2 and not network['scanning'], 'async demo scan')
            check(request(base, '/api/network/connect', {'ssid':'Demo Zuhause','password':'flipdo-demo'}, token)[0] == 200, 'connection accepted')
            network = request(base, '/api/network')[1]
            check(network['configured'] and network['state'] == 'connected' and network['lastSyncUtc'] > 0, 'demo connection and fresh time')
            check('flipdo-demo' not in json.dumps(network), 'password never reflected')
            check(request(base, '/api/finish', {}, token)[0] == 200 and request(base, '/api/state')[0] == 410, 'finish')
            check(request(base, '/api/network')[0] == 410, 'network API unavailable after finish')
        with server(state) as base:
            code, recovered, _ = request(base, '/api/state')
            check(code == 200 and recovered['state']['tasks'][0]['name'] == 'Hasen füttern' and not recovered['state']['clockValid'], 'restart restores tasks, not stale clock')
            check(request(base, '/api/touch', {}, token)[0] == 403, 'old token after restart')
            token = recovered['token']
            request(base, '/api/network/connect', {'ssid':'Demo ohne Internet','password':'flipdo-demo'}, token)
            network = request(base, '/api/network')[1]
            check(network['state'] == 'connected' and network['lastSyncUtc'] == 0 and not request(base, '/api/state')[1]['state']['clockValid'], 'no internet means no invented time')
            check(request(base, '/api/network/forget', {}, token)[1]['state'] == 'offline', 'explicit offline choice')
    print(f'{checks} HTTP integration checks passed')


if __name__ == '__main__':
    main()
