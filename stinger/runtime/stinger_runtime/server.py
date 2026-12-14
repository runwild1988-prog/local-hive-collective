"""The runtime: chats kept on this PC, answered by the person's own model, shown in any number of Stinger windows at once.

HTTP and WebSocket on one loopback port (standard library only). Windows connect to /ws?cid=<their connection id>; every window sees
the same chats; one answer at a time per chat; a window that opens a chat being answered sees it live and can stop it.

What the model is sent: the person's own instructions (only if they wrote some) and the conversation. Nothing else is added.
"""
import hmac
import http.server
import json
import os
import re
import socketserver
import sys
import threading
import time
import urllib.parse

from . import VERSION, models, store, tools, ws

CID = re.compile(r'[a-z0-9]{16,40}')
LOOPBACK = ('127.0.0.1', 'localhost', '::1', '[::1]')
EVERY = 0.2                     # seconds between live updates of an answer
NOT_HERE = {
    'pictures': 'Making pictures and videos is not part of this version.',
    'voice': 'Reading aloud and voices are not part of this version.',
    'web': 'Web search is not part of this version.',
    'jobs': 'Background jobs are not part of this version.',
    'private': 'Private chats are not part of this version.',
    'files': 'Attaching files is not part of this version.',
}


def _json(obj):
    return json.dumps(obj, ensure_ascii=False)


class Connection:
    """One window connection (one WebSocket)."""

    def __init__(self, rt, cid, sock):
        self.rt, self.cid, self.ws, self.alive = rt, cid, sock, True

    @property
    def chat(self):
        return self.rt.views.get(self.cid)

    def send(self, event):
        if not self.alive:
            return
        try:
            self.ws.send(_json(event))
        except (OSError, ws.Closed):
            self.alive = False


class Turn:
    """One answer being written for one chat: the model's reply, and the tools it uses on the way (when the person switched tools on)."""
    MAX_STEPS = 12

    def __init__(self, rt, chat_id, text):
        self.rt, self.chat_id, self.text = rt, chat_id, text
        self.started, self.live, self.thinking = time.time(), '', ''
        self.stream, self.stop_asked, self.pending = None, False, None

    def elapsed(self):
        return round(time.time() - self.started, 1)

    def stop(self):
        self.stop_asked = True
        s = self.stream
        if s is not None:
            s.stop()

    def _step(self, kind, url, model, sent, context, schemas):
        """One call to the model: its text (shown live) and the tools it asked for."""
        rt, cid = self.rt, self.chat_id
        self.live, last = '', 0.0
        self.stream = models.Stream(kind, url, model, sent, context, schemas)     # nothing sent yet, and stop() can reach it
        if self.stop_asked:
            self.stream.stop()
        self.stream.open()
        for what, piece in self.stream:
            if self.stop_asked:
                break
            if what == 'text':
                self.live += piece
            else:
                self.thinking += piece
            if time.time() - last >= EVERY:
                last = time.time()
                if what == 'thinking':
                    rt.to_viewers(cid, {'type': 'thought_live', 'text': self.thinking[-20000:]})
                if self.live:
                    rt.to_viewers(cid, {'type': 'reply_live', 'state': 'writing', 'text': self.live})
            rt.runner_touch()
        return self.live.strip(), ([] if self.stop_asked else self.stream.tool_calls())

    def run(self):
        rt, cid = self.rt, self.chat_id
        try:
            try:
                chat = rt.chats.load(cid)
            except ValueError:
                chat = {'messages': [], 'model': None}
            messages = chat['messages'] + [{'role': 'user', 'content': self.text}]
            settings = rt.settings.load()
            rt.chats.save(cid, messages, settings['model'] or None)
            rt.broadcast_chats()
            rt.to_viewers(cid, rt.history_msg(cid))            # every window on this chat shows the question, from the runtime's copy
            rt.to_viewers(cid, {'type': 'busy', 'on': True, 'elapsed': 0})
            kind, url, model = rt.backend(settings, cancelled=lambda: self.stop_asked)
            sent = ([{'role': 'system', 'content': settings['instructions']}] if settings['instructions'].strip() else []) + \
                   [{'role': m['role'], 'content': m['content']} for m in messages if m.get('role') in ('user', 'assistant') and isinstance(m.get('content'), str)]
            box = rt.tools_for(settings, kind, url, model, lambda summary: rt.ask(self, summary))
            schemas = tools.schemas() if box else None
            if self.stop_asked:
                raise models.ModelError('stopped')
            answer = ''
            for step in range(self.MAX_STEPS):
                answer, calls = self._step(kind, url, model, sent, settings['context'], schemas)
                if not calls or self.stop_asked:
                    break
                if answer:                                      # what it said before using a tool stays in the chat
                    messages.append({'role': 'assistant', 'content': answer})
                    rt.chats.save(cid, messages, model)
                    rt.to_viewers(cid, {'type': 'reply_live', 'state': 'kept', 'text': answer})
                if kind == 'ollama':
                    sent.append({'role': 'assistant', 'content': answer, 'tool_calls': [{'function': {'name': c['name'], 'arguments': c['arguments']}} for c in calls]})
                else:
                    sent.append({'role': 'assistant', 'content': answer or None, 'tool_calls': [
                        {'id': c['id'], 'type': 'function', 'function': {'name': c['name'], 'arguments': json.dumps(c['arguments'])}} for c in calls]})
                for c in calls:
                    if self.stop_asked:
                        result = 'REFUSED: the person pressed Stop'
                    else:
                        rt.to_viewers(cid, {'type': 'tool', 'name': c['name'] if c['name'] in tools.TOOLS else 'unknown',
                                            'args': {models.plain(k, 40): models.plain(v, 160) for k, v in c['arguments'].items()}})
                        result = box.run(c['name'], c['arguments'])
                    sent.append({'role': 'tool', 'content': result[:60000], **({'tool_name': c['name']} if kind == 'ollama' else {'tool_call_id': c['id']})})
                answer = ''
                if self.stop_asked:
                    break
            else:
                answer = (answer + '\n\n' if answer else '') + f'(Stopped after {self.MAX_STEPS} steps with tools.)'
            if self.stop_asked and not answer:
                rt.to_viewers(cid, {'type': 'reply_live', 'state': 'dropped', 'text': ''})
                rt.to_viewers(cid, {'type': 'notify', 'text': 'Stopped.'})
            else:
                if not answer:
                    answer = '(The model gave an empty answer.)'
                messages.append({'role': 'assistant', 'content': answer, **({'stopped': True} if self.stop_asked else {})})
                rt.chats.save(cid, messages, model)
                # the one way an answer is finished (contract): the live reply is kept as it is, once
                rt.to_viewers(cid, {'type': 'reply_live', 'state': 'kept', 'text': answer, 'seconds': self.elapsed(), 'stopped': self.stop_asked})
        except models.ModelError as e:
            if str(e) == 'stopped':
                rt.to_viewers(cid, {'type': 'notify', 'text': 'Stopped before any answer was written.'})
            else:
                rt.to_viewers(cid, {'type': 'reply_live', 'state': 'dropped', 'text': ''})
                rt.to_viewers(cid, {'type': 'notify', 'text': str(e)})
        except Exception as e:  # noqa: BLE001 - one broken answer must not take the runtime down
            rt.log(f'turn failed: {type(e).__name__}: {e}')
            rt.to_viewers(cid, {'type': 'notify', 'text': f'Something went wrong while answering ({type(e).__name__}).'})
        finally:
            with rt.lock:
                rt.turns.pop(cid, None)
            rt.to_viewers(cid, {'type': 'busy', 'on': False})
            rt.to_viewers(cid, rt.context_msg(cid))
            rt.broadcast_chats()


class Runtime:
    def __init__(self, paths, settings, log=print):
        self.paths, self.settings, self.log = paths, settings, log
        self.chats = store.Chats(paths.chats)
        self.folders, self.runner = models.Folders(), models.Runner(log=paths.state / 'llama-server.log')
        self.llama_finder = models.LlamaFinder()
        self.lock = threading.RLock()
        self.conns, self.views, self.turns, self.joker, self.done_cmds = set(), {}, {}, {}, {}
        self.switching = threading.Lock()
        self.approvals, self.next_approval, self.tool_support = {}, 0, {}
        self.last_active = time.time()

    def idle_for(self):
        """Seconds with no window connected, no answer being written and no model loaded (0 while any of them)."""
        if self.conns or self.turns or (self.runner.proc and self.runner.proc.poll() is None):
            self.last_active = time.time()
            return 0.0
        return time.time() - self.last_active

    # ---- tools ----
    def tools_for(self, s, kind, url, model, ask):
        """A Tools box for this answer, or None: only when the person switched tools on, shared a folder, and the model can use tools."""
        if not s['tools_on'] or not s['tool_folders']:
            return None
        fm = next((m for m in self.folders.models(s['folders']) if m['name'] == model), None)
        if fm is not None:
            able = 'tools' in fm['capabilities']
        else:
            key = (kind, url, model)
            if key not in self.tool_support:
                self.tool_support[key] = models.supports_tools(kind, url, model)
            able = self.tool_support[key]
        return tools.Tools(s['tool_folders'], ask) if able else None

    def ask(self, turn, summary):
        """Ask the person (every window on that chat) and wait for the first answer; Stop or ten minutes mean no."""
        with self.lock:
            self.next_approval += 1
            n = self.next_approval
            a = self.approvals[n] = {'event': threading.Event(), 'ok': False, 'chat': turn.chat_id}
        turn.pending = {'type': 'approval', 'id': n, 'summary': summary, 'text': summary}
        self.to_viewers(turn.chat_id, turn.pending)
        end = time.time() + 600
        while not a['event'].wait(0.25):
            if turn.stop_asked or time.time() > end:
                break
        with self.lock:
            self.approvals.pop(n, None)
        turn.pending = None
        self.to_viewers(turn.chat_id, {'type': 'approval_resolved', 'id': n, 'ok': a['ok']})
        return a['ok']

    # ---- what each window is shown ----
    def chats_msg(self, conn):
        cur = self.views.get(conn.cid) or ''
        return {'type': 'chats', 'current': cur, 'items': self.chats.list(), 'project': '', 'projects': [], 'private': False,
                'think': False, 'auto': False, 'busy': cur in self.turns, 'gpu_wait': None, 'model': self.settings.get('model') or None}

    def context_msg(self, chat_id):
        s = self.settings.load()
        try:
            msgs = self.chats.load(chat_id)['messages']
        except ValueError:
            msgs = []
        chars = len(s['instructions']) + sum(len(m.get('content') or '') for m in msgs)
        tokens, limit = int(chars / 3.5), int(s['context'])
        return {'type': 'context', 'pct': min(100, round(100 * tokens / limit, 1)) if limit else 0, 'tokens': tokens, 'limit': limit}

    HISTORY_BYTES, HISTORY_MESSAGES = 2_000_000, 400      # what a window is sent of one chat: the newest part, well under its 8 MiB limit

    def history_msg(self, chat_id):
        """The chat as the window shows it: its newest messages, up to HISTORY_MESSAGES and about HISTORY_BYTES. 'earlier' says how many
        older ones were left out (they stay in the chat and are still sent to the model)."""
        try:
            d = self.chats.load(chat_id)
        except ValueError:
            d = {'title': '', 'messages': []}
        rows = [{'role': m['role'], 'content': m.get('content', '')} for m in d['messages'] if m.get('role') in ('user', 'assistant')]
        keep, size = [], 0
        for m in reversed(rows[-self.HISTORY_MESSAGES:]):
            size += len(m['content'].encode()) + 40
            if size > self.HISTORY_BYTES and keep:
                break
            keep.append(m)
        keep.reverse()
        return {'type': 'history', 'id': chat_id, 'title': d.get('title', ''), 'messages': keep, 'earlier': len(rows) - len(keep)}

    def to_viewers(self, chat_id, event):
        with self.lock:
            targets = [c for c in self.conns if c.chat == chat_id]
        for c in targets:
            c.send(event)

    def broadcast_chats(self):
        with self.lock:
            targets = list(self.conns)
        for c in targets:
            c.send(self.chats_msg(c))

    def show_chat(self, conn, context=True):
        """Everything about the chat this window has open: history, whether it is being answered (and what is written so far), context."""
        cid = conn.chat
        conn.send(self.history_msg(cid))
        t = self.turns.get(cid)
        conn.send({'type': 'busy', 'on': bool(t), 'elapsed': t.elapsed() if t else 0})
        if context:
            if t and t.live:
                conn.send({'type': 'reply_live', 'state': 'writing', 'text': t.live})
            if t and t.pending:
                conn.send(t.pending)
            conn.send(self.context_msg(cid))

    # ---- the model ----
    def backend(self, s=None, cancelled=None):
        """(kind, url, model) to send this answer to. ModelError says what is missing, in plain words."""
        s = s or self.settings.load()
        name = s['model']
        if not name:
            raise models.ModelError('No model is chosen yet. Pick one under Chat model: connect a model server, or link the folder your model is in.')
        fm = next((m for m in self.folders.models(s['folders']) if m['name'] == name), None)
        if fm:
            return 'openai', self.runner.ensure(fm, models.find_llama_server(s['llama_server']), s['context'], cancelled=cancelled), name
        c = s['connection']
        if not c:
            raise models.ModelError(f'{name} is not in a linked folder, and no model server is connected.')
        return c['kind'], c['url'], name

    def runner_touch(self):
        self.runner.last_used = time.time()

    def model_list(self):
        s = self.settings.load()
        out = []
        if s['connection']:
            try:
                for m in models.server_models(s['connection']['kind'], s['connection']['url'], timeout=3):
                    if models.plain(m['name'], 300) != m['name']:
                        continue                            # a name with markup or control letters is not offered
                    out.append({'name': m['name'], 'label': m['name'], 'loaded': False, 'usual': m['name'] == s['model'], 'problem': '', 'source': 'server'})
            except models.ModelError as e:
                out.append({'name': None, 'label': '', 'loaded': False, 'usual': False, 'problem': str(e), 'source': 'server'})
        for m in self.folders.models(s['folders']):
            out.append({'name': m['name'], 'label': m['title'] if m['title'] != m['name'] else m['name'], 'loaded': self.runner.model == m['name'],
                        'usual': m['name'] == s['model'], 'problem': '', 'source': 'folder'})
        return out

    def model_state(self):
        return {'current': self.settings.get('model'), 'busy': bool(self.turns), 'switching': self.switching.locked(),
                'models': [m for m in self.model_list() if m['name']]}

    def switch_model(self, name):
        listed = {m['name']: m for m in self.model_list() if m['name']}
        if name not in listed:
            return 404, 'That model is not here. Connect its server or link its folder first.'
        if not self.switching.acquire(blocking=False):
            return 409, 'Already switching models.'
        try:
            with self.lock:                                 # no answer can start from here on: send checks switching under this lock
                answering = bool(self.turns)
            if answering:
                return 409, 'An answer is still being written. Switch when it is done, or press Stop first.'
            s = self.settings.load()
            fm = next((m for m in self.folders.models(s['folders']) if m['name'] == name), None)
            if fm:
                try:
                    self.runner.ensure(fm, models.find_llama_server(s['llama_server']), s['context'])
                except models.ModelError as e:
                    return 409, f'{name} could not start: {e} The previous model is still in use.'
            self.settings.update(model=name)
            return 200, f'Now using {listed[name]["label"]}.'
        finally:
            self.switching.release()

    def folders_view(self, fresh=True):
        s = self.settings.load()
        found = self.folders.models(s['folders'], fresh=fresh)
        probs = self.folders.problems()
        return {'folders': [{'path': f, 'here': os.path.isdir(f), 'problems': probs.get(f, []),
                             'models': [{k: m[k] for k in ('name', 'title', 'size', 'family', 'parameter_size', 'quantization', 'capabilities', 'ctx_max')}
                                        for m in found if m['folder'] == f]} for f in s['folders']],
                **self._llama_fields(s)}

    def llama_view(self, s=None):
        """Which llama-server runs folder models: the one the person picked, else the one on PATH."""
        s = s or self.settings.load()
        chosen = s['llama_server']
        used = models.find_llama_server(chosen)
        return {'found': bool(used), 'path': used or '', 'chosen': bool(chosen) and used == chosen,
                'problem': f'The llama-server picked before is no longer at {chosen}.' if chosen and used != chosen else ''}

    def llama_answer(self):
        """GET /stinger/llama-server: the view, plus suggestions when none is found (looked for, never run, never picked by itself)."""
        s = self.settings.load()
        v = self.llama_view(s)
        found = [] if v['found'] else self.llama_finder.suggestions(s['folders'])
        return {**v, 'suggestions': found, 'suggested_path': found[0] if found else ''}

    def _llama_fields(self, s):
        v = self.llama_view(s)
        return {'llama_server': v['found'], 'llama_server_path': v['path'], 'llama_server_chosen': v['chosen'], 'llama_server_problem': v['problem']}

    # ---- commands from a window ----
    def ready_to_answer(self):
        """None, or why a message cannot be answered now (before it is accepted, so the window keeps the draft)."""
        st = self.settings.load()
        if not st['model']:
            return 'No model is chosen yet. Pick one under Chat model: connect a model server, or link the folder your model is in.'
        if not st['connection'] and not any(m['name'] == st['model'] for m in self.folders.models(st['folders'])):
            return f'{st["model"]} is not in a linked folder, and no model server is connected.'
        return None

    def command(self, conn, msg):
        kind, cmd = msg.get('type'), msg.get('cid_cmd')

        def no(reason):
            conn.send({'type': 'command_rejected', 'reason': reason, 'cid_cmd': cmd})

        def yes():
            conn.send({'type': 'command_accepted', 'cid_cmd': cmd})
        if cmd is not None:
            if not isinstance(cmd, str) or not 8 <= len(cmd) <= 64:
                return no('cid_cmd must be 8 to 64 characters')
            with self.lock:
                seen = self.done_cmds.setdefault(conn.cid, [])
                if cmd in seen:
                    return                                  # already done once; never twice
                seen.append(cmd)
                del seen[:-500]
        chat = conn.chat
        if kind in ('send', 'stop') and 'chat_id' in msg and msg['chat_id'] != chat:
            return no('this window is showing another chat now')
        if kind == 'send':
            text = msg.get('text')
            if not isinstance(text, str) or not text.strip() or len(text) > 20000:
                return no('text must contain 1–20000 characters')
            if msg.get('files'):
                return no(NOT_HERE['files'])
            why = self.ready_to_answer()
            if why:
                return no(why)
            with self.lock:                                 # decided together with delete and a model switch, never in between
                why = ('the model is being switched; send again in a moment' if self.switching.locked() else
                       'this chat is already being answered; wait for it, or press Stop' if chat in self.turns else
                       'this window is showing another chat now' if conn.chat != chat else None)
                if not why:
                    t = self.turns[chat] = Turn(self, chat, text.strip())
            if why:
                return no(why)
            yes()
            threading.Thread(target=t.run, daemon=True, name=f'turn-{chat}').start()
        elif kind == 'stop':
            t = self.turns.get(chat)
            if not t:
                return no('nothing is being answered in this chat')
            yes()
            t.stop()
        elif kind == 'approve':
            n, ok = msg.get('id'), msg.get('ok')
            if type(n) is not int or type(ok) is not bool:
                return no('approve needs an id and ok: true or false')
            with self.lock:
                a = self.approvals.get(n)
                if not a or a['chat'] != chat or a['event'].is_set():
                    return no('that question was already answered or is not for this chat')
                a['ok'] = ok
                a['event'].set()
            yes()
        elif kind == 'new':
            if msg.get('private'):
                return no(NOT_HERE['private'])
            with self.lock:
                self.views[conn.cid] = self.chats.new_id()
            yes()
            conn.send(self.chats_msg(conn))
            self.show_chat(conn)
        elif kind == 'open':
            target = msg.get('id')
            with self.lock:                                 # with delete's check-and-move, so a window never lands on a deleted chat
                here = self.chats.exists(target)
                if here:
                    self.views[conn.cid] = target
            if not here:
                return no('that chat is not here any more')
            yes()
            conn.send(self.chats_msg(conn))
            self.show_chat(conn)
        elif kind == 'rename':
            try:
                self.chats.rename(msg.get('id'), msg.get('title'))
            except ValueError as e:
                return no(f'could not rename it: {e}')
            yes()
            self.broadcast_chats()
        elif kind == 'delete':
            target = msg.get('id')
            with self.lock:                                 # checked, deleted and every window moved on in one step, so no answer starts in it
                why = ('that chat is not here any more' if not self.chats.exists(target) else
                       'that chat is being answered; stop it first' if target in self.turns else None)
                if not why:
                    self.chats.delete(target)
                    viewers = [c for c in self.conns if c.chat == target]
                    for c in viewers:
                        self.views[c.cid] = self.chats.new_id()
            if why:
                return no(why)
            yes()
            self.broadcast_chats()
            for c in viewers:
                self.show_chat(c)
        else:
            no('not available in this version')

    def attach(self, cid, sock):
        conn = Connection(self, cid, sock)
        with self.lock:
            if cid not in self.views or (not self.chats.exists(self.views[cid]) and self.views[cid] not in self.turns):
                self.views.setdefault(cid, self.chats.new_id())
            self.conns.add(conn)
        conn.send(self.chats_msg(conn))
        self.show_chat(conn, context=False)                     # first snapshot: chats, history, busy, then the end marker
        conn.send({'type': 'nightshift', 'on': False})          # the end of the first snapshot (contract); no job is implied
        t = self.turns.get(conn.chat)
        if t and t.live:
            conn.send({'type': 'reply_live', 'state': 'writing', 'text': t.live})
        if t and t.pending:
            conn.send(t.pending)
        conn.send(self.context_msg(conn.chat))
        return conn

    def detach(self, conn):
        conn.alive = False
        with self.lock:
            self.conns.discard(conn)
        self.last_active = time.time()

    def shutdown(self):
        for t in list(self.turns.values()):
            t.stop()
        self.runner.close()


# ---- HTTP -----------------------------------------------------------------------------------------------------------------------------

class Handler(http.server.BaseHTTPRequestHandler):
    rt = None
    protocol_version = 'HTTP/1.1'
    server_version = 'stinger-runtime'

    def log_message(self, fmt, *args):
        pass

    def _local(self):
        """Loopback Host; an Origin, if sent, must be this runtime's own (http://127.0.0.1:PORT), not another local page."""
        host = (self.headers.get('Host') or '').rsplit(':', 1)[0]
        origin = self.headers.get('Origin')
        if host not in LOOPBACK:
            return False
        if not origin:
            return True
        o = urllib.parse.urlsplit(origin)
        return o.scheme == 'http' and o.hostname in LOOPBACK and o.port == self.server.server_address[1]

    def _token_ok(self):
        """The secret from runtime.token, as X-Stinger-Token: other people's programs on a shared computer cannot use this port."""
        want = getattr(self.server, 'token', None)
        if want is None:
            return True
        return hmac.compare_digest(self.headers.get('X-Stinger-Token', '').encode(), want.encode())

    def _send(self, code, obj=None, raw=None, ctype='application/json'):
        body = raw if raw is not None else _json(obj).encode()
        self.send_response(code)
        self.send_header('Content-Type', ctype)
        self.send_header('Content-Length', str(len(body)))
        self.send_header('Cache-Control', 'no-store')
        self.end_headers()
        self.wfile.write(body)

    def _body(self):
        stated = self.headers.get('Content-Length') or '0'
        if not (stated.isascii() and stated.isdigit()):
            raise ValueError('Bad request.')              # a negative or odd length would read until the sender closes
        n = int(stated)
        if n > 1 << 20:
            raise ValueError('That is too long.')
        raw = self.rfile.read(n) if n else b''
        d = json.loads(raw or b'{}')
        if not isinstance(d, dict):
            raise ValueError('Bad request.')
        return d

    def do_GET(self):
        self._route('GET')

    def do_POST(self):
        self._route('POST')

    def do_DELETE(self):
        self._route('DELETE')

    def _route(self, method):
        if not self._local():
            return self._send(403, {'ok': False, 'message': 'Only programs on this PC may use the runtime.'})
        u = urllib.parse.urlsplit(self.path)
        q = dict(urllib.parse.parse_qsl(u.query))
        rt = self.rt
        rt.last_active = time.time()
        if u.path == '/health' and method == 'GET':
            out = {'ok': True, 'version': VERSION}                          # only says it is running
            nonce, token = q.get('nonce', ''), getattr(self.server, 'token', None)
            if token and re.fullmatch(r'[0-9a-f]{32,128}', nonce):
                out['proof'] = proof(token, nonce)          # only the real runtime knows the secret: lets a window check before it sends anything
            return self._send(200, out)
        if not self._token_ok():
            return self._send(403, {'ok': False, 'message': 'The runtime token is missing or wrong (runtime.token in its state folder).'})
        try:
            body = self._body() if method in ('POST', 'DELETE') else {}
        except (ValueError, UnicodeDecodeError) as e:
            return self._send(400, {'ok': False, 'message': str(e) if isinstance(e, ValueError) and str(e).endswith('.') else 'Bad request.'})
        try:
            if u.path == '/ws' and method == 'GET':
                return self._websocket(q.get('cid', ''))
            if u.path == '/model':
                if method == 'GET':
                    return self._send(200, rt.model_state())
                name = body.get('model')
                if not isinstance(name, str):
                    return self._send(400, {'error': 'say which model'})
                code, text = rt.switch_model(name)
                return self._send(code, {'ok': code == 200, 'message': text, 'current': rt.settings.get('model')})
            if u.path == '/stinger/catalog' and method == 'GET':
                return self._send(200, self._catalog())
            if u.path == '/stinger/joker':
                cid = body.get('cid') if method == 'POST' else q.get('cid', '')
                if method == 'POST':
                    if type(body.get('on')) is not bool:
                        return self._send(400, {'ok': False, 'message': 'Say on: true or on: false.'})
                    if CID.fullmatch(str(cid or '')):
                        rt.joker[cid] = body['on']
                on = rt.joker.get(cid, False) if cid else None
                return self._send(200, {'ok': True, 'on': on, 'personality': False, 'tools': [], 'rule': '', 'voices': []})
            if u.path == '/stinger/model-folders':
                if method != 'GET':
                    path = body.get('path')
                    s = rt.settings.load()
                    if method == 'POST':
                        real = models.check_folder(path)
                        if real not in s['folders']:
                            if len(s['folders']) >= models.MOST_FOLDERS:
                                raise models.ModelError(f'At most {models.MOST_FOLDERS} folders can be linked.')
                            rt.settings.update(folders=s['folders'] + [real])
                    else:
                        keep = [f for f in s['folders'] if f not in (path, os.path.realpath(str(path or '')))]
                        if keep == s['folders']:
                            raise models.ModelError('That folder is not linked.')
                        rt.settings.update(folders=keep)
                return self._send(200, {'ok': True, **rt.folders_view()})
            if u.path == '/stinger/llama-server':
                if method == 'POST':
                    path = body.get('path')
                    rt.settings.update(llama_server='' if path == '' else models.check_llama_server(path))
                return self._send(200, {'ok': True, **rt.llama_answer()})
            if u.path == '/stinger/connection':
                if method == 'POST':
                    kind = body.get('kind')
                    if kind is None:
                        rt.settings.update(connection=None)
                    else:
                        if kind not in models.KINDS:
                            raise models.ModelError('Pick ollama or openai.')
                        url = models.check_url(body.get('url'))
                        models.server_models(kind, url)            # it must answer before it is kept
                        rt.settings.update(connection={'kind': kind, 'url': url})
                s = rt.settings.load()
                c = s['connection']
                away = bool(c) and urllib.parse.urlsplit(c['url']).hostname not in LOOPBACK
                return self._send(200, {'ok': True, 'connection': c, 'model': s['model'], 'context': s['context'], 'leaves_this_computer': away,
                                        **({'warning': f'Messages go to {urllib.parse.urlsplit(c["url"]).hostname}, another computer.'} if away else {})})
            if u.path == '/stinger/tools':
                if method == 'POST':
                    s = rt.settings.load()
                    on, add, drop = body.get('on'), body.get('add'), body.get('remove')
                    if on is not None and type(on) is not bool:
                        raise models.ModelError('Say on: true or on: false.')
                    folders = list(s['tool_folders'])
                    if add is not None:
                        real = models.check_folder(add)
                        if real not in folders:
                            if len(folders) >= 20:
                                raise models.ModelError('At most 20 folders can be shared with tools.')
                            folders.append(real)
                    if drop is not None:
                        keep = [f for f in folders if f not in (drop, os.path.realpath(str(drop)))]
                        if keep == folders:
                            raise models.ModelError('That folder is not shared with tools.')
                        folders = keep
                    rt.settings.update(tools_on=s['tools_on'] if on is None else on, tool_folders=folders)
                s = rt.settings.load()
                return self._send(200, {'ok': True, 'on': s['tools_on'], 'folders': s['tool_folders'], 'tools': tools.catalog()})
            if u.path == '/stinger/servers' and method == 'GET':
                return self._send(200, {'ok': True, 'servers': models.look_for_servers()})
            if u.path == '/stinger/instructions':
                if method == 'POST':
                    text = body.get('text')
                    if not isinstance(text, str) or len(text) > 50000:
                        raise models.ModelError('Instructions are text, up to 50,000 letters.')
                    rt.settings.update(instructions=text)
                return self._send(200, {'ok': True, 'text': rt.settings.get('instructions')})
            return self._send(404, {'ok': False, 'message': 'Not available in this version.'})
        except models.ModelError as e:
            return self._send(400, {'ok': False, 'message': str(e), 'error': str(e)})
        except Exception as e:  # noqa: BLE001
            rt.log(f'{u.path}: {type(e).__name__}: {e}')
            return self._send(500, {'ok': False, 'message': f'Something went wrong ({type(e).__name__}).'})

    def _catalog(self):
        s = self.rt.settings.load()
        caps = {k: False for k in ('tasks', 'private', 'attachments', 'dictation', 'read_aloud', 'media', 'settings', 'workspace', 'skills',
                                   'writing', 'session', 'projects', 'gags', 'soundboard')}
        caps.update(model_folders=True, connection=True, instructions=True, tools=bool(s['tools_on'] and s['tool_folders']))
        return {'copy': 'stinger', 'name': s['name'] or 'Assistant', 'version': VERSION,
                'model': {'name': s['model'], 'label': s['model'] or 'No model chosen', 'context': s['context'], 'sees_pictures': False, 'thinks': False},
                'tools': tools.catalog() if caps['tools'] else [], 'skills': [], 'make': [], 'capabilities': caps, 'unavailable': NOT_HERE}

    def _websocket(self, cid):
        if not CID.fullmatch(cid) or self.headers.get('Upgrade', '').lower() != 'websocket' or not self.headers.get('Sec-WebSocket-Key'):
            return self._send(400, {'ok': False, 'message': 'A WebSocket with ?cid= is needed here.'})
        self.send_response(101)
        self.send_header('Upgrade', 'websocket')
        self.send_header('Connection', 'Upgrade')
        self.send_header('Sec-WebSocket-Accept', ws.accept_key(self.headers['Sec-WebSocket-Key']))
        self.end_headers()
        self.wfile.flush()
        sock = ws.Socket(self.connection, rfile=self.rfile)
        conn = self.rt.attach(cid, sock)
        try:
            while True:
                try:
                    msg = json.loads(sock.recv())
                except ValueError:
                    conn.send({'type': 'notify', 'text': 'That message could not be read.'})
                    continue
                if isinstance(msg, dict):
                    self.rt.command(conn, msg)
        except (ws.Closed, OSError):
            pass
        finally:
            self.rt.detach(conn)
            self.close_connection = True


class Server(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    allow_reuse_address = True

    def handle_error(self, request, client_address):
        """A window that went away mid-connection is normal, not an error worth a traceback in the log."""
        if isinstance(sys.exc_info()[1], (ConnectionResetError, BrokenPipeError, ConnectionAbortedError, TimeoutError)):
            return
        super().handle_error(request, client_address)


def make(rt, port=47950, host='127.0.0.1', token=None):
    srv = Server((host, port), type('RuntimeHandler', (Handler,), {'rt': rt}))
    srv.token = token
    return srv


def proof(token, nonce):
    """HMAC-SHA256 of the window's random nonce under the runtime's secret (see GET /health?nonce=)."""
    return hmac.new(token.encode(), b'stinger-runtime-proof:' + nonce.encode(), 'sha256').hexdigest()


def write_token(path):
    """A new random secret for this start, readable only by this person."""
    import os as _os
    import secrets
    token = secrets.token_urlsafe(32)
    tmp = str(path) + '.tmp'
    fd = _os.open(tmp, _os.O_WRONLY | _os.O_CREAT | _os.O_TRUNC, 0o600)
    with _os.fdopen(fd, 'w') as f:
        f.write(token)
    _os.replace(tmp, path)
    return token
