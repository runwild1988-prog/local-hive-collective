"""The window's link to the runtime: JSON lines on stdin/stdout, a WebSocket to the runtime.

  python3 -m stinger_runtime.bridge --url ws://127.0.0.1:47950/ws --cid <16-40 lowercase letters/digits>

Out (one JSON object per line): {"type": "connected", ...} once the first snapshot has arrived; {"type": "stinger_event", "event": {...}} for
everything the runtime says; {"type": "command_rejected", "reason"}; and at the end {"type": "disconnected", ...} or
{"type": "transport_error", "error_class"}. In: one command per line (send, stop, new, open, rename, delete); each is checked here first,
like the window's earlier helper did, and never sent twice. Standard library only.
"""
import argparse
import json
import re
import sys
import threading
import urllib.parse

from . import ws

SUPPORTED = ('send', 'stop', 'new', 'open', 'rename', 'delete', 'approve')
LATER = ('think', 'auto', 'compact', 'project', 'project_new', 'gpu_go', 'lock')


class Bridge:
    def __init__(self, url, cid, out=None, token=None):
        u = urllib.parse.urlsplit(url)
        if u.scheme != 'ws' or u.hostname != '127.0.0.1' or not u.port or u.path != '/ws' or u.query or u.fragment or u.username:
            raise ValueError('requires ws://127.0.0.1:PORT/ws')
        if not re.fullmatch('[a-z0-9]{16,40}', cid):
            raise ValueError('invalid connection ID')
        self.url, self.origin = f'{url}?cid={cid}', f'http://127.0.0.1:{u.port}'
        self.out = out or sys.stdout
        self.token = token
        self.out_lock = threading.Lock()
        self.sock, self.ready, self.busy, self.pending_send, self.chats = None, False, False, False, set()

    def emit(self, event):
        with self.out_lock:
            self.out.write(json.dumps(event) + '\n')
            self.out.flush()

    def observe(self, e):
        kind = e.get('type')
        if kind == 'chats':
            self.ready = True
            if type(e.get('busy')) is bool:
                self.busy = e['busy']
            self.chats = {i['id'] for i in e.get('items', []) if isinstance(i, dict) and isinstance(i.get('id'), str)}
        elif kind == 'busy':
            if type(e.get('on')) is not bool:
                raise ValueError('malformed busy event')
            self.busy, self.pending_send = e['on'], False
        elif kind == 'notify' and self.pending_send:
            self.pending_send = False       # a send the runtime said no to

    def check(self, m):
        """The command as it will be sent, or ValueError with the reason (as the earlier helper gave them)."""
        if not self.sock or not self.ready:
            raise ValueError('not connected and synchronized')
        if not isinstance(m, dict):
            raise ValueError('command must be an object')
        kind = m.get('type')
        if kind in LATER:
            raise ValueError('not available in this version')
        if kind not in SUPPORTED:
            raise ValueError('unsupported command')
        if kind == 'send':
            if set(m) - {'type', 'text', 'files', 'cid_cmd'}:
                raise ValueError('unknown send fields')
            if m.get('files'):
                raise ValueError('attaching files is not available in this version')
            text = m.get('text')
            if not isinstance(text, str) or not text.strip() or len(text) > 20000:
                raise ValueError('text must contain 1–20000 characters')
            if self.busy or self.pending_send:
                raise ValueError('a turn is running or awaiting acknowledgement')
            self.pending_send = True
        elif kind in ('new', 'open'):
            if self.busy or self.pending_send:
                raise ValueError('wait for the current turn')
            if kind == 'new' and m.get('private'):
                raise ValueError('private chats are not available in this version')
            if kind == 'open' and m.get('id') not in self.chats:
                raise ValueError('unknown chat')
            m = {'type': kind} if kind == 'new' else {'type': 'open', 'id': m['id']}
        elif kind in ('rename', 'delete'):
            if self.busy or self.pending_send:
                raise ValueError('public idle chat required')
            if m.get('id') not in self.chats:
                raise ValueError('unknown chat')
            if kind == 'rename' and (not isinstance(m.get('title'), str) or not m['title'].strip() or len(m['title']) > 200):
                raise ValueError('title must contain 1–200 characters')
        elif kind == 'approve':
            if set(m) - {'type', 'id', 'ok', 'cid_cmd'} or type(m.get('id')) is not int or type(m.get('ok')) is not bool:
                raise ValueError('approval must have an id and ok')
        elif kind == 'stop':
            if not (self.busy or self.pending_send):
                raise ValueError('no owned turn to stop')
            m = {'type': 'stop'}
        return m

    def run(self, lines):
        try:
            self.sock = ws.connect(self.url, origin=self.origin, headers={'X-Stinger-Token': self.token} if self.token else None)
            while True:                                         # the first snapshot, up to its end marker
                e = json.loads(self.sock.recv())
                self.observe(e)
                self.emit({'type': 'stinger_event', 'event': e})
                if e.get('type') == 'nightshift':
                    break
            if not self.ready:
                raise ValueError('missing initial chat snapshot')
            self.emit({'type': 'connected', 'durable_replay': False, 'idempotent_send': False, 'private': False, 'busy': self.busy})

            def commands():
                for line in lines:
                    if not line.strip():
                        continue
                    try:
                        m = self.check(json.loads(line))
                    except ValueError as e:
                        self.emit({'type': 'command_rejected', 'reason': str(e)})
                        continue
                    try:
                        self.sock.send(json.dumps(m))
                    except (OSError, ws.Closed):
                        return
                try:
                    self.sock.close()                           # the window closed its side: done
                except OSError:
                    pass
            threading.Thread(target=commands, daemon=True).start()
            try:
                while True:
                    e = json.loads(self.sock.recv())
                    if e.get('type') == 'command_accepted':
                        continue                                # the earlier helper's lines had none: busy and history say it
                    if e.get('type') == 'command_rejected':
                        self.pending_send = False
                        self.emit({'type': 'command_rejected', 'reason': e.get('reason', '')})
                        continue
                    self.observe(e)
                    self.emit({'type': 'stinger_event', 'event': e})
            except (ws.Closed, OSError):
                pass
        finally:
            uncertain = self.busy or self.pending_send
            self.ready = False
            self.emit({'type': 'disconnected', 'outcome_uncertain': uncertain, 'resend_automatically': False})


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--url', default='ws://127.0.0.1:47950/ws')
    p.add_argument('--cid', required=True)
    p.add_argument('--token-file', help='the runtime token (default: runtime.token in the runtime state folder, or under --root)')
    p.add_argument('--root', help='the runtime was started with this --root')
    a = p.parse_args(argv)
    from . import config
    path = a.token_file or config.Paths(a.root).token
    try:
        with open(path) as f:
            token = f.read().strip()
    except OSError:
        token = None
    try:
        Bridge(a.url, a.cid, token=token).run(sys.stdin)
    except Exception as e:  # noqa: BLE001 - never echo what the runtime said into diagnostics
        print(json.dumps({'type': 'transport_error', 'error_class': type(e).__name__}), flush=True)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
