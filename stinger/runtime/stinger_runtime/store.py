"""Chats on disk: one JSON file each, in the person's own data folder. Written whole and replaced, so a crash never leaves half a file."""
import datetime
import json
import os
import pathlib
import re
import secrets
import threading

ID = re.compile(r'[0-9a-f]{12}')


def now():
    return datetime.datetime.now().astimezone().isoformat(timespec='seconds')


class Chats:
    def __init__(self, folder):
        self.folder = pathlib.Path(folder)
        self.lock = threading.RLock()

    def _path(self, cid):
        if not isinstance(cid, str) or not ID.fullmatch(cid):
            raise ValueError('unknown chat')
        return self.folder / f'{cid}.json'

    def new_id(self):
        while True:
            cid = secrets.token_hex(6)
            if not self._path(cid).exists():
                return cid

    def exists(self, cid):
        try:
            return self._path(cid).is_file()
        except ValueError:
            return False

    def list(self):
        rows = []
        with self.lock:
            for f in self.folder.glob('*.json'):
                if not ID.fullmatch(f.stem):
                    continue
                try:
                    d = json.loads(f.read_text(encoding='utf-8'))
                except (OSError, ValueError):
                    continue
                rows.append({'id': f.stem, 'title': d.get('title') or 'Chat', 'updated': d.get('updated', ''), 'model': d.get('model') or None,
                             'turns': sum(1 for m in d.get('messages', []) if m.get('role') == 'user')})
        return sorted(rows, key=lambda r: r['updated'], reverse=True)

    def load(self, cid):
        with self.lock:
            try:
                d = json.loads(self._path(cid).read_text(encoding='utf-8'))
            except FileNotFoundError:
                raise ValueError('unknown chat') from None
            return {'title': d.get('title') or 'Chat', 'created': d.get('created', ''), 'updated': d.get('updated', ''),
                    'model': d.get('model') or None, 'messages': [m for m in d.get('messages', []) if isinstance(m, dict)]}

    def save(self, cid, messages, model=None, title=None):
        with self.lock:
            p = self._path(cid)
            try:
                old = json.loads(p.read_text(encoding='utf-8'))
            except (OSError, ValueError):
                old = {}
            if not title:
                title = old.get('title')
            if not title:
                first = next((m.get('content', '') for m in messages if m.get('role') == 'user'), '')
                title = re.sub(r'\s+', ' ', first).strip()[:60] or 'Chat'
            data = {'title': title, 'created': old.get('created') or now(), 'updated': now(),
                    'model': model or old.get('model'), 'messages': messages}
            self.folder.mkdir(parents=True, exist_ok=True, mode=0o700)
            tmp = p.with_suffix('.tmp')
            tmp.write_text(json.dumps(data, ensure_ascii=False, indent=1), encoding='utf-8')
            os.chmod(tmp, 0o600)
            tmp.replace(p)
            return title

    def rename(self, cid, title):
        title = re.sub(r'\s+', ' ', str(title or '')).strip()[:80]
        if not title:
            raise ValueError('a title is needed')
        with self.lock:             # one step: an answer saved meanwhile is never put back to the older messages
            d = self.load(cid)
            self.save(cid, d['messages'], d['model'], title)

    def delete(self, cid):
        with self.lock:
            p = self._path(cid)
            if p.exists():
                p.unlink()
