"""Talking to the person's model: a model server they chose (Ollama, or OpenAI-compatible: llama-server, LM Studio, vLLM), or a model
file in a folder they linked, run with llama-server.

Only their messages (and their own instructions, if any) are sent; nothing is added. Model files are only read.
"""
import http.client
import json
import os
import re
import select
import shutil
import signal
import socket
import subprocess
import threading
import time
import urllib.error
import urllib.parse
import urllib.request

from . import gguf

KINDS = ('ollama', 'openai')
LOOK = [('ollama', 'http://127.0.0.1:11434'), ('openai', 'http://127.0.0.1:1234'), ('openai', 'http://127.0.0.1:8080'),
        ('openai', 'http://127.0.0.1:8000')]      # Ollama, LM Studio, llama-server, vLLM: only looked at when asked


class ModelError(Exception):
    """What went wrong, in words for the person."""


def check_url(url):
    u = urllib.parse.urlsplit(str(url or '').strip())
    if u.scheme not in ('http', 'https') or not u.hostname or u.username or u.password or u.query or u.fragment:
        raise ModelError('Give the server as http://host:port, without a name, password or anything after it.')
    return f'{u.scheme}://{u.netloc}{u.path.rstrip("/")}'


class _NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args):
        return None                                     # a 3xx is an answer, not an address to go on to


OPEN = urllib.request.build_opener(urllib.request.ProxyHandler({}), _NoRedirect).open   # never through a proxy, never redirected


def plain(text, most=200):
    """A name from outside (a model file's header, a server's model list) as plain text for the window: no markup, no control letters."""
    return ''.join(c for c in str(text or '') if c.isprintable() and c not in '<>&"\'')[:most].strip()


def _get(url, timeout=5):
    with OPEN(urllib.request.Request(url, headers={'Accept': 'application/json'}), timeout=timeout) as r:
        return json.loads(r.read(4 << 20))


KINDS = {'ollama': 'an Ollama server', 'openai': 'an OpenAI-compatible server'}


def no_answer(where, e):
    """Plain words for a server that could not be reached: the window shows these, so no Python names."""
    reason = getattr(e, 'reason', e)
    if isinstance(e, TimeoutError) or isinstance(reason, TimeoutError):
        return f'{where} did not answer in time.'
    return f'{where} did not answer. Is it running?'


def server_models(kind, url, timeout=5):
    """The models a server has: [{name, size}]. ModelError if it does not answer like that kind of server."""
    unlike = f'The server at {url} answered, but not like {KINDS.get(kind, "a model server")}. Check the server type.'
    try:
        if kind == 'ollama':
            return [{'name': m['name'], 'size': m.get('size')} for m in _get(url + '/api/tags', timeout).get('models', []) if m.get('name')]
        d = _get(url + '/v1/models', timeout)
        return [{'name': m['id'], 'size': None} for m in d.get('data', []) if isinstance(m, dict) and m.get('id')]
    except urllib.error.HTTPError:
        raise ModelError(unlike) from None
    except (urllib.error.URLError, OSError) as e:
        raise ModelError(no_answer(f'The model server at {url}', e)) from None
    except (ValueError, AttributeError, TypeError, http.client.HTTPException):
        raise ModelError(unlike) from None


def supports_tools(kind, url, model, timeout=5):
    """Whether a server's model can use tools: Ollama says so in /api/show; an OpenAI-compatible server is taken at its word."""
    if kind != 'ollama':
        return True
    try:
        req = urllib.request.Request(url + '/api/show', json.dumps({'model': model}).encode(), {'Content-Type': 'application/json'})
        with OPEN(req, timeout=timeout) as r:
            return 'tools' in (json.loads(r.read(4 << 20)).get('capabilities') or [])
    except (urllib.error.URLError, OSError, ValueError):
        return False


def look_for_servers():
    """Model servers running on this PC right now (loopback only; only when the person asks)."""
    found = []
    for kind, url in LOOK:
        try:
            found.append({'kind': kind, 'url': url, 'models': [m['name'] for m in server_models(kind, url, timeout=1.5)]})
        except ModelError:
            pass
    return found


class Stream:
    """One streamed answer. open() sends the question; iterate for ('text' | 'thinking', piece). stop() from another thread
    ends it at once at any point: while connecting, while the model server has not started its answer yet, or while it writes."""

    CONNECT = 15            # seconds to reach the model server; the answer itself may take up to READ between two pieces
    READ = 600

    def __init__(self, kind, url, model, messages, context, tools=None):
        """Nothing is sent yet, so a Stop that comes before open() is never missed."""
        self.kind, self.stopped, self.calls = kind, False, {}
        self.sock, self.resp, self._lock = None, None, threading.Lock()
        u = urllib.parse.urlsplit(url)
        self._path = u.path.rstrip('/') + ('/api/chat' if kind == 'ollama' else '/v1/chat/completions')
        if kind == 'ollama':
            body = {'model': model, 'messages': messages, 'stream': True, 'options': {'num_ctx': int(context)}}
        else:
            body = {'model': model, 'messages': messages, 'stream': True}
        if tools:
            body['tools'] = tools
        self._body = json.dumps(body)
        cls = http.client.HTTPSConnection if u.scheme == 'https' else http.client.HTTPConnection
        self.conn = cls(u.hostname, u.port or (443 if u.scheme == 'https' else 80), timeout=self.CONNECT)

    def open(self):
        try:
            if self.stopped:
                raise OSError('stopped')
            self.conn.connect()
            with self._lock:                    # from here stop() can always reach the socket, or open() sees that it came
                self.sock = self.conn.sock      # kept: for an HTTP/1.0 answer http.client hands the socket to the response
                stopped = self.stopped
            if stopped:
                raise OSError('stopped')
            self.sock.settimeout(self.READ)
            self.conn.request('POST', self._path, self._body, {'Content-Type': 'application/json', 'Accept': 'application/x-ndjson, text/event-stream'})
            self.resp = self.conn.getresponse()     # a model server may load the model before it answers: stop() ends this wait too
        except (OSError, http.client.HTTPException) as e:
            self.close()
            if self.stopped:
                raise ModelError('stopped') from None
            raise ModelError(no_answer('The model server', e)) from None
        if self.resp.status != 200:
            raw = self.resp.read(65536)
            self.close()
            try:
                d = json.loads(raw)
                why = d.get('error')
                why = why.get('message') if isinstance(why, dict) else why
            except (ValueError, AttributeError):
                why = raw.decode('utf-8', 'replace')[:300]
            raise ModelError(f'The model server said: {why or self.resp.status}')
        return self

    def __iter__(self):
        try:
            while not self.stopped:
                line = self.resp.readline(1 << 20)
                if not line:
                    return
                line = line.strip()
                if not line:
                    continue
                if self.kind == 'openai':
                    if not line.startswith(b'data:'):
                        continue
                    line = line[5:].strip()
                    if line == b'[DONE]':
                        return
                try:
                    d = json.loads(line)
                except ValueError:
                    continue
                if d.get('error'):
                    e = d['error']
                    raise ModelError(f'The model server said: {e.get("message") if isinstance(e, dict) else e}')
                if self.kind == 'ollama':
                    m = d.get('message') or {}
                    if m.get('thinking'):
                        yield 'thinking', m['thinking']
                    if m.get('content'):
                        yield 'text', m['content']
                    for c in m.get('tool_calls') or []:
                        f = c.get('function') or {}
                        self.calls[len(self.calls)] = {'id': '', 'name': f.get('name', ''), 'arguments': f.get('arguments') or {}}
                    if d.get('done'):
                        self.usage = d.get('prompt_eval_count')
                        return
                else:
                    for c in d.get('choices') or []:
                        delta = c.get('delta') or {}
                        if delta.get('reasoning_content'):
                            yield 'thinking', delta['reasoning_content']
                        if delta.get('content'):
                            yield 'text', delta['content']
                        for tc in delta.get('tool_calls') or []:
                            slot = self.calls.setdefault(tc.get('index', len(self.calls)), {'id': '', 'name': '', 'arguments': ''})
                            f = tc.get('function') or {}
                            slot['id'] = tc.get('id') or slot['id']
                            slot['name'] += f.get('name') or ''
                            slot['arguments'] += f.get('arguments') or ''
        except (OSError, http.client.HTTPException, ValueError) as e:
            if self.stopped:
                return
            raise ModelError(f'The connection to the model server broke ({type(e).__name__}).') from None
        finally:
            self.close()

    def tool_calls(self):
        """The tools the model asked for in this answer: [{id, name, arguments: dict}]."""
        from .tools import parse_arguments
        return [{'id': c['id'] or f'call_{i}', 'name': c['name'], 'arguments': parse_arguments(c['arguments'])}
                for i, c in sorted(self.calls.items()) if c['name']]

    def stop(self):
        with self._lock:
            self.stopped = True
            sock = self.sock
        if sock is not None:
            try:
                sock.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass

    def close(self):
        try:
            self.conn.close()
        except Exception:  # noqa: BLE001
            pass


# ---- linked folders ----------------------------------------------------------------------------------------------------------------

DEPTH, MOST_FOLDERS = 4, 20
SHARD = re.compile(r'^(?P<base>.+)-(?P<no>\d{5})-of-(?P<of>\d{5})\.gguf$', re.I)
QUANT = re.compile(r'[-_.]((?:ud-)?i?q\d(?:_[a-z0-9]+)*|f16|bf16|f32)$', re.I)
NOT_MODELS = ('adapter', 'mmproj', 'vocab', 'imatrix')
NOT_HERE = ('/proc', '/sys', '/dev', '/run', '/boot', '/etc')


def slug(text):
    return re.sub(r'[^a-z0-9._-]+', '-', text.lower()).strip('-._') or 'model'


def check_folder(path):
    if not isinstance(path, str) or not path.strip() or len(path) > 4096 or '\0' in path:
        raise ModelError('Give the folder as a full path.')
    path = os.path.expanduser(path.strip())
    if not os.path.isabs(path):
        raise ModelError('Give the folder as a full path, starting with /.')
    real = os.path.realpath(path)
    if not os.path.isdir(real):
        raise ModelError('There is no folder there.')
    if real == '/' or any(real == n or real.startswith(n + '/') for n in NOT_HERE):
        raise ModelError('Pick the folder your models are in, not a system folder.')
    if not os.access(real, os.R_OK | os.X_OK):
        raise ModelError('That folder cannot be read.')
    return real


class Folders:
    """Every GGUF chat model in the linked folders, from each file's own header (read-only), rescanned at most every few seconds."""
    RESCAN_S = 15

    def __init__(self):
        self.lock = threading.Lock()
        self._meta = {}
        self._scanned = (0.0, (), [], {})

    def _header(self, path):
        try:
            st = os.stat(path)
        except OSError as e:
            return {'skip': f'cannot read it ({e.strerror})'}
        key = f'{path}|{st.st_size}|{int(st.st_mtime)}'
        if key not in self._meta:
            try:
                self._meta[key] = gguf.read(path)
            except (OSError, gguf.NotGGUF, ValueError, UnicodeDecodeError, RecursionError) as e:
                self._meta[key] = {'skip': str(e) if not isinstance(e, RecursionError) else 'its header is nested too deep'}
        return self._meta[key]

    def models(self, folders, fresh=False):
        with self.lock:
            when, seen, models, _ = self._scanned
            if not fresh and tuple(folders) == seen and time.time() - when < self.RESCAN_S:
                return models
            models, problems, names = [], {}, set()
            for f in folders:
                found, why = self._scan(f, names)
                models += found
                problems[f] = why
            self._scanned = (time.time(), tuple(folders), models, problems)
            return models

    def problems(self):
        return self._scanned[3]

    def _scan(self, folder, names):
        if not os.path.isdir(folder):
            return [], ['the folder is not there now (unplugged or moved?)']
        files, top = {}, folder.rstrip('/').count('/')
        for root, dirs, fnames in os.walk(folder, followlinks=False):
            dirs[:] = sorted(d for d in dirs if not d.startswith('.')) if root.count('/') - top < DEPTH else []
            g = sorted(n for n in fnames if n.lower().endswith('.gguf') and not n.startswith('.'))
            if g:
                files[root] = g
        found, why = [], []
        for root, fnames in sorted(files.items()):
            groups, mmproj = {}, []
            for n in fnames:
                path = os.path.join(root, n)
                if 'mmproj' in n.lower():
                    mmproj.append(path)
                    continue
                m = SHARD.match(n)
                if m:
                    groups.setdefault(m['base'], {})[int(m['no'])] = (path, int(m['of']))
                else:
                    groups[n[:-5]] = {1: (path, 1)}
            here = []
            for base, parts in sorted(groups.items()):
                of = next(iter(parts.values()))[1]
                if sorted(parts) != list(range(1, of + 1)):
                    why.append(f'{base}: only {len(parts)} of its {of} parts are there')
                    continue
                shards = [parts[i][0] for i in range(1, of + 1)]
                head = self._header(shards[0])
                if 'skip' in head:
                    why.append(f'{os.path.basename(shards[0])}: {head["skip"]}')
                    continue
                keys = head['keys']
                if head['tensors'] == 0 or str(keys.get('general.type', 'model')).lower() in NOT_MODELS or keys.get('general.architecture') == 'clip':
                    continue
                here.append((base, shards, keys, gguf.context_length(head)))
            for base, shards, keys, ctx in here:
                q = QUANT.search(base)
                stem, tag = (base[:q.start()], q.group(1).lower()) if q else (base, 'latest')
                name, n = f'{slug(stem)}:{slug(tag)}', 2
                while name in names:
                    name, n = f'{slug(stem)}-{n}:{slug(tag)}', n + 1
                names.add(name)
                template = str(keys.get('tokenizer.chat_template', ''))
                caps = ['completion'] + (['tools'] if 'tools' in template else []) + (['thinking'] if 'think' in template else [])
                extra = []
                if len(here) == 1 and len(mmproj) == 1:
                    extra, caps = ['--mmproj', mmproj[0]], caps + ['vision']
                found.append({'name': name, 'folder': folder, 'shards': shards, 'title': plain(keys.get('general.name')) or name,
                              'family': plain(keys.get('general.architecture'), 40), 'parameter_size': plain(keys.get('general.size_label'), 40),
                              'quantization': tag.upper() if q else '', 'capabilities': caps, 'ctx_max': ctx, 'extra': extra,
                              'size': sum(os.path.getsize(p) for p in shards if os.path.isfile(p))})
        return found, why


def find_llama_server(configured=''):
    for c in (configured, shutil.which('llama-server') or ''):
        if c and os.path.isfile(c) and os.access(c, os.X_OK):
            return c
    return None


# Where a llama-server someone built or unpacked usually is (Use this one, integration room #386). Only names are looked at;
# nothing is run until the person picks a suggestion, which then gets the full check below.
SEARCH_BUDGET_S = 2.0
MOST_SUGGESTIONS = 5
MOST_FOLDERS_LOOKED_AT = 400
MOST_ENTRIES_LOOKED_AT = 20000      # all folders together, and
MOST_ENTRIES_PER_FOLDER = 5000      # at most this many names read from any one folder (review #399/#400)
MOST_KEPT_PER_FOLDER = 100          # and at most this many of its folders looked into
SYSTEM_PLACES = ('/usr/local/bin', '/opt')
HOME_PLACES = ('', 'src', 'code', 'git', 'projects', 'Projects', 'Downloads', 'opt', 'Applications')
INSIDE = ('build/bin/llama-server', 'bin/llama-server', 'llama-server', 'build/bin/Release/llama-server')


def mount_roots():
    try:
        import pwd
        user = pwd.getpwuid(os.getuid()).pw_name
    except (ImportError, KeyError):
        user = ''
    return ('/mnt', '/media') + ((f'/run/media/{user}',) if user else ())


def find_llama_servers(linked=(), home=None, deadline=None):
    """Up to MOST_SUGGESTIONS runnable files named llama-server in the usual places, nearest the linked model folders first.
    Names only, one folder level at a time, within the time budget and a cap on folders listed."""
    home = home or os.path.expanduser('~')
    deadline = deadline or time.monotonic() + SEARCH_BUDGET_S
    out, seen, listed, entries = [], set(), [0], [0]

    def over():
        return (len(out) >= MOST_SUGGESTIONS or time.monotonic() > deadline or listed[0] >= MOST_FOLDERS_LOOKED_AT
                or entries[0] >= MOST_ENTRIES_LOOKED_AT)

    def children(folder, llama_only):
        if over():
            return []
        listed[0] += 1
        found = []
        try:
            with os.scandir(folder) as it:
                for n, e in enumerate(it):
                    entries[0] += 1
                    if n >= MOST_ENTRIES_PER_FOLDER or (n % 64 == 0 and over()) or entries[0] >= MOST_ENTRIES_LOOKED_AT:
                        break                       # a huge or slow folder is read only so far
                    if e.name.startswith('.') or (llama_only and not e.name.lower().startswith('llama')):
                        continue
                    try:
                        if e.is_dir(follow_symlinks=True):
                            found.append(e.path)
                    except OSError:
                        pass
                    if len(found) >= MOST_KEPT_PER_FOLDER:
                        break
        except OSError:
            pass
        return sorted(found)

    def offer(path):
        if over():
            return
        try:
            real = os.path.realpath(path)
            if real not in seen and os.path.isfile(real) and os.access(real, os.X_OK):
                seen.add(real)
                out.append(os.path.abspath(path))
        except OSError:
            pass

    def llama_folders_in(folder):
        for d in children(folder, True):
            for inner in INSIDE:
                offer(os.path.join(d, inner))

    for f in linked:                                        # 1. beside the person's own model folders
        up = os.path.dirname(os.path.abspath(f))
        for _ in range(4):
            if up in ('/', ''):
                break
            llama_folders_in(up)
            up = os.path.dirname(up)
    for place in HOME_PLACES:                               # 2. a llama.cpp built or unpacked in the home folder
        llama_folders_in(os.path.join(home, place) if place else home)
    for p in (os.path.join(home, '.local/bin/llama-server'), os.path.join(home, 'bin/llama-server')):
        offer(p)
    for place in SYSTEM_PLACES:                             # 3. installed by hand
        offer(os.path.join(place, 'llama-server'))
        llama_folders_in(place)
        for d in children(place, False):
            offer(os.path.join(d, 'bin/llama-server'))
    for root in mount_roots():                              # 4. on another drive
        llama_folders_in(root)
        for d in children(root, False):
            llama_folders_in(d)
    return out


class LlamaFinder:
    """The search, run beside the request: a slow or stuck drive costs the panel at most the budget, and only one search runs
    at a time. A result is reused for 30 seconds."""

    def __init__(self):
        self.lock = threading.Lock()
        self.thread, self.key, self.result, self.when = None, None, [], 0.0

    def _run(self, key, linked, home):
        found = find_llama_servers(linked, home)
        with self.lock:
            self.key, self.result, self.when = key, found, time.monotonic()

    def suggestions(self, linked=(), home=None):
        key = (tuple(linked), home)
        with self.lock:
            if self.key == key and time.monotonic() - self.when < 30:
                return list(self.result)
            if not (self.thread and self.thread.is_alive()):
                self.thread = threading.Thread(target=self._run, args=(key, tuple(linked), home), daemon=True)
                self.thread.start()
            t = self.thread
        t.join(SEARCH_BUDGET_S + 0.5)
        with self.lock:
            return list(self.result) if self.key == key else []


HELP_TIMEOUT_S = 20
HELP_MOST_BYTES = 1 << 20       # llama-server's --help is about 64 KB; more than this is not llama-server


def _help_text(path):
    """What `path --help` prints, read as it arrives: at most HELP_MOST_BYTES (None when there is more) and at most
    HELP_TIMEOUT_S seconds. Whatever it started is ended afterwards (its whole process group)."""
    try:
        p = subprocess.Popen([path, '--help'], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             start_new_session=True)
    except OSError:
        raise ModelError('That file could not be started. Pick llama-server from llama.cpp.') from None
    out, deadline, slow = bytearray(), time.monotonic() + HELP_TIMEOUT_S, False
    try:
        fd = p.stdout.fileno()
        while len(out) <= HELP_MOST_BYTES:
            left = deadline - time.monotonic()
            if left <= 0 or not select.select([fd], [], [], left)[0]:
                slow = True
                break
            chunk = os.read(fd, 65536)
            if not chunk:
                break
            out += chunk
    finally:
        try:
            os.killpg(p.pid, signal.SIGKILL)        # still a child (not yet waited for), so this group is still its own
        except OSError:
            pass
        p.stdout.close()
        p.wait()
    if slow:
        raise ModelError('That program did not answer in time. Pick llama-server from llama.cpp.')
    return None if len(out) > HELP_MOST_BYTES else out.decode('utf-8', 'replace')


def check_llama_server(path):
    """The llama-server program the person picked (Find llama-server…): a full path to a file this account can run,
    whose --help lists --model and --port. Returns the path to keep (absolute, links not resolved, so a link that is
    later pointed at a newer build keeps working)."""
    if not isinstance(path, str) or not path.strip() or len(path) > 4096 or '\0' in path:
        raise ModelError('Give llama-server as a full path.')
    path = os.path.expanduser(path.strip())
    if not os.path.isabs(path):
        raise ModelError('Give llama-server as a full path, starting with /.')
    path = os.path.abspath(path)
    if not os.path.isfile(path):
        raise ModelError('There is no file there.')
    if not os.access(path, os.X_OK):
        raise ModelError('That file is not a program this account can run.')
    out = _help_text(path)
    if out is None:
        raise ModelError('That program is not llama-server. Pick the llama-server file from llama.cpp (often in llama.cpp/build/bin).')
    if not re.search(r'(^|\s)--model\b', out) or not re.search(r'(^|\s)--port\b', out):
        raise ModelError('That program is not llama-server. Pick the llama-server file from llama.cpp (often in llama.cpp/build/bin).')
    return path


class Runner:
    """One linked-folder model at a time, served by llama-server as a child of the runtime on a free loopback port.

    Its output goes to a log file in the state folder (never an unread pipe: llama-server writes a lot, and a full pipe would stop it).
    """

    def __init__(self, log=None):
        self.lock = threading.RLock()
        self.proc, self.model, self.url, self.ctx, self.last_used = None, None, None, 0, 0.0
        self.log, self.closing = log, False
        self._flags = {}

    def _supports(self, binary):
        if binary not in self._flags:
            try:
                h = _help_text(binary) or ''               # the same bounded read as Find llama-server… (review #350)
            except ModelError:
                h = ''
            self._flags[binary] = h
        return self._flags[binary]

    def ensure(self, model, binary, context, timeout=240, cancelled=None):
        """Start llama-server for this model (stopping another), or keep the one running. Returns its base URL."""
        ctx = min(int(context), int(model.get('ctx_max') or context))     # never more than the model itself can take
        with self.lock:
            if self.proc and self.proc.poll() is None and self.model == model['name'] and self.ctx >= ctx:
                self.last_used = time.time()
                return self.url
            self.stop()
            if self.closing:
                raise ModelError('The runtime is closing.')
            if not binary:
                raise ModelError('Linked model folders need llama-server (from llama.cpp). Install it, or pick it with Find llama-server… in Model folders.')
            with socket.socket() as s:
                s.bind(('127.0.0.1', 0))
                port = s.getsockname()[1]
            helptext = self._supports(binary)
            argv = [binary, '-m', model['shards'][0], '--host', '127.0.0.1', '--port', str(port), '-c', str(ctx), '--alias', model['name']]
            argv += ['--jinja'] if '--jinja' in helptext else []
            argv += ['--no-webui'] if '--no-webui' in helptext else []
            argv += ['-fa', 'auto'] if '--flash-attn [on|off|auto]' in helptext else []
            argv += ['--fit', 'on'] if '--fit [on|off]' in helptext else ['-ngl', '999']
            argv += model.get('extra', [])
            if self.log:
                fd = os.open(self.log, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
                out = os.fdopen(fd, 'wb')
            else:
                out = open(os.devnull, 'wb')
            with out:
                self.proc = subprocess.Popen(argv, stdin=subprocess.DEVNULL, stdout=out, stderr=subprocess.STDOUT,
                                             start_new_session=True, close_fds=True)
            self.model, self.url, self.ctx = model['name'], f'http://127.0.0.1:{port}', ctx
            deadline = time.time() + timeout
            while time.time() < deadline and not self.closing:
                if cancelled and cancelled():           # Stop while it loads: no answer is wanted any more
                    self.stop()
                    raise ModelError('stopped')
                if self.proc.poll() is not None:
                    self.proc = None
                    raise ModelError('llama-server stopped while loading: ' + ' | '.join(self._last_lines())[-500:])
                try:
                    with OPEN(self.url + '/health', timeout=2) as r:
                        if r.status == 200:
                            self.last_used = time.time()
                            return self.url
                except (urllib.error.URLError, OSError):
                    pass
                time.sleep(0.3)
            self.stop()
            if self.closing:
                raise ModelError('The runtime is closing.')
            raise ModelError(f'The model did not finish loading in {timeout} seconds.')

    def _last_lines(self, n=6):
        try:
            with open(self.log, 'rb') as f:
                f.seek(0, os.SEEK_END)
                f.seek(max(0, f.tell() - 8192))
                return f.read().decode('utf-8', 'replace').strip().splitlines()[-n:]
        except (OSError, TypeError):
            return []

    def close(self):
        """For the runtime's exit: end llama-server now, even while another thread is waiting for it to load."""
        self.closing = True
        p = self.proc
        if p and p.poll() is None:
            p.terminate()
            try:
                p.wait(10)
            except subprocess.TimeoutExpired:
                p.kill()
        if self.lock.acquire(timeout=15):
            try:
                self.stop()
            finally:
                self.lock.release()

    def stop(self):
        with self.lock:
            p, self.proc, self.model, self.url = self.proc, None, None, None
            if p and p.poll() is None:
                p.terminate()
                try:
                    p.wait(10)
                except subprocess.TimeoutExpired:
                    p.kill()
                    p.wait(5)

    def idle_check(self, minutes):
        with self.lock:
            if self.proc and minutes and time.time() - self.last_used > minutes * 60:
                self.stop()
