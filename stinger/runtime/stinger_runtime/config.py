"""Where things are kept (the XDG folders of the person running it), and the few settings there are.

A fresh install has an empty settings file: no model, no server, no instructions, no name. Nothing in here points anywhere until the
person chooses it.
"""
import json
import os
import pathlib
import threading


def _xdg(var, fallback):
    v = os.environ.get(var)
    return pathlib.Path(v) if v and os.path.isabs(v) else pathlib.Path.home() / fallback


class Paths:
    def __init__(self, root=None):
        """root: one folder for everything (tests, or a portable copy); otherwise the XDG folders."""
        if root:
            root = pathlib.Path(root)
            self.config, self.data, self.state = root / 'config', root / 'data', root / 'state'
        else:
            self.config = _xdg('XDG_CONFIG_HOME', '.config') / 'stinger'
            self.data = _xdg('XDG_DATA_HOME', '.local/share') / 'stinger'
            self.state = _xdg('XDG_STATE_HOME', '.local/state') / 'stinger'
        self.settings = self.config / 'settings.json'
        self.chats = self.data / 'chats'
        self.workspace = self.data / 'workspace'
        self.lock = self.state / 'runtime.lock'
        self.token = self.state / 'runtime.token'          # a new secret each start; only this person can read it

    def make(self):
        for d in (self.config, self.data, self.state, self.chats):
            d.mkdir(parents=True, exist_ok=True, mode=0o700)
        self.state.chmod(0o700)     # the window takes the secret only from a folder no one else can enter, even one made before


DEFAULTS = {
    'connection': None,         # {"kind": "ollama" | "openai", "url": "http://..."}: a model server the person chose
    'model': '',                # the model in use; '' until one is picked
    'context': 8192,            # tokens of conversation the model is given
    'folders': [],              # linked model folders (real paths), read-only
    'llama_server': '',         # path to llama-server, if not on PATH (for linked folders)
    'instructions': '',         # the person's own instructions for their assistant; sent as written, nothing added
    'name': '',                 # what the window calls the assistant; never sent to the model
    'keep_loaded_minutes': 10,  # a folder model is unloaded after this long unused
    'tools_on': False,          # tools are off until the person switches them on
    'tool_folders': [],         # the only folders tools may look in or write to (real paths)
}


class Settings:
    def __init__(self, path):
        self.path = pathlib.Path(path)
        self.lock = threading.RLock()

    def load(self):
        with self.lock:
            try:
                d = json.loads(self.path.read_text())
                if not isinstance(d, dict):
                    d = {}
            except (OSError, ValueError):
                d = {}
            return {**DEFAULTS, **{k: v for k, v in d.items() if k in DEFAULTS}}

    def get(self, key):
        return self.load()[key]

    def update(self, **changes):
        with self.lock:
            d = self.load()
            d.update({k: v for k, v in changes.items() if k in DEFAULTS})
            self.path.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
            tmp = self.path.with_name(self.path.name + '.tmp')
            tmp.write_text(json.dumps(d, indent=1, ensure_ascii=False))
            os.chmod(tmp, 0o600)
            tmp.replace(self.path)
            return d
