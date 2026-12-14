"""The runtime end to end, with stand-in model servers (Ollama-like and OpenAI-like) and a stand-in llama-server: no real model, no GPU,
nothing outside a temporary folder. Standard library only."""
import http.server
import json
import os
import pathlib
import shutil
import socket
import socketserver
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import unittest.mock
import urllib.error
import uuid
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from stinger_runtime import config, gguf, models, server, tools, ws  # noqa: E402
SHIPPED_HOME_PLACES = models.HOME_PLACES          # Base hides them from every other test

SEEN = []                       # what the stand-in model servers were sent
TOOL_CALL = None                # (name, arguments): the stand-in asks for this tool once, when it is offered tools
REPLY = {'words': 'Hello there friend', 'delay': 0.0}


class FakeModels(http.server.BaseHTTPRequestHandler):
    """Ollama's /api/tags and /api/chat, and the OpenAI-style /v1/models and /v1/chat/completions, streamed."""
    protocol_version = 'HTTP/1.0'

    def log_message(self, *a):
        pass

    def do_GET(self):
        if self.path == '/api/tags':
            body = {'models': [{'name': 'tiny:1b', 'size': 1}, {'name': 'other:2b', 'size': 2}]}
        elif self.path == '/v1/models':
            body = {'data': [{'id': 'lm-model'}]}
        else:
            self.send_response(404)
            self.end_headers()
            return
        b = json.dumps(body).encode()
        self.send_response(200)
        self.send_header('Content-Type', 'application/json')
        self.send_header('Content-Length', str(len(b)))
        self.end_headers()
        self.wfile.write(b)

    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
        if self.path == '/api/show':
            b = json.dumps({'capabilities': ['completion', 'tools'] if body.get('model') == 'tiny:1b' else ['completion']}).encode()
            self.send_response(200)
            self.send_header('Content-Length', str(len(b)))
            self.end_headers()
            self.wfile.write(b)
            return
        SEEN.append((self.path, body))
        if body.get('tools') and TOOL_CALL and body['messages'][-1]['role'] == 'user':
            self.send_response(200)
            self.end_headers()
            name, args = TOOL_CALL
            if self.path == '/api/chat':
                self.wfile.write((json.dumps({'message': {'role': 'assistant', 'content': 'Let me look.', 'tool_calls': [{'function': {'name': name, 'arguments': args}}]}, 'done': False}) + '\n').encode())
                self.wfile.write((json.dumps({'done': True, 'message': {'content': ''}}) + '\n').encode())
            else:
                a = json.dumps(args)
                for piece in ({'content': 'Let me look.'}, {'tool_calls': [{'index': 0, 'id': 'call_9', 'function': {'name': name, 'arguments': a[:5]}}]},
                              {'tool_calls': [{'index': 0, 'function': {'arguments': a[5:]}}]}):
                    self.wfile.write(('data: ' + json.dumps({'choices': [{'delta': piece}]}) + '\n\n').encode())
                self.wfile.write(b'data: [DONE]\n\n')
            return
        if body['messages'][-1]['role'] == 'tool':
            REPLY['words'] = 'Tool said: ' + body['messages'][-1]['content'][:60].replace('\n', ' | ')
        if body.get('model') == 'broken':
            self.send_response(500)
            self.end_headers()
            self.wfile.write(b'{"error": "model failed to load"}')
            return
        self.send_response(200)
        self.end_headers()
        words = REPLY['words'].split()
        try:
            for i, w in enumerate(words):
                piece = (' ' if i else '') + w
                if self.path == '/api/chat':
                    line = json.dumps({'message': {'role': 'assistant', 'content': piece}, 'done': False}) + '\n'
                else:
                    line = 'data: ' + json.dumps({'choices': [{'delta': {'content': piece}}]}) + '\n\n'
                self.wfile.write(line.encode())
                self.wfile.flush()
                time.sleep(REPLY['delay'])
            self.wfile.write((json.dumps({'done': True, 'message': {'content': ''}}) + '\n' if self.path == '/api/chat' else 'data: [DONE]\n\n').encode())
        except OSError:
            pass


class Threaded(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True

    def handle_error(self, request, client_address):
        pass                        # a reply cut off by Stop is expected here


FAKE_LLAMA = r'''#!PYTHON
import http.server, json, sys
args = sys.argv[1:]
if '--help' in args:
    print('-m,    --model FNAME\n--port PORT\n-fa,   --flash-attn [on|off|auto]\n-fit,  --fit [on|off]\n--jinja\n--no-webui'); sys.exit(0)
import os, time
port, alias = int(args[args.index('--port') + 1]), args[args.index('--alias') + 1]
open(sys.argv[0] + '.args', 'w').write(json.dumps(args))
open(sys.argv[0] + '.starts', 'a').write(str(port) + '\n')
sys.stderr.write('loading tensors ' * 12000 + '\n'); sys.stderr.flush()       # about 200 KB, like the real one
while os.path.exists(sys.argv[0] + '.never'):
    time.sleep(0.2)
class H(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.0'
    def log_message(self, *a): pass
    def do_GET(self):
        self.send_response(200); self.end_headers(); self.wfile.write(b'{"status":"ok"}')
    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
        sys.stderr.write('slot update ' * 6000 + '\n'); sys.stderr.flush()
        self.send_response(200); self.end_headers()
        self.wfile.write(('data: ' + json.dumps({'choices': [{'delta': {'content': 'from ' + body['model']}}]}) + '\n\ndata: [DONE]\n\n').encode())
http.server.HTTPServer(('127.0.0.1', port), H).serve_forever()
'''


def free_port():
    with socket.socket() as s:
        s.bind(('127.0.0.1', 0))
        return s.getsockname()[1]


class Base(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.fake = Threaded(('127.0.0.1', 0), FakeModels)
        threading.Thread(target=cls.fake.serve_forever, daemon=True).start()
        cls.model_url = f'http://127.0.0.1:{cls.fake.server_address[1]}'

    def setUp(self):
        global TOOL_CALL
        SEEN.clear()
        TOOL_CALL = None
        REPLY.update(words='Hello there friend', delay=0.0)
        self.root = tempfile.mkdtemp()
        for p in (unittest.mock.patch.object(models, 'mount_roots', lambda: ()),      # the llama-server search never looks
                  unittest.mock.patch.object(models, 'SYSTEM_PLACES', ()),            # at this computer's own drives
                  unittest.mock.patch.object(models, 'HOME_PLACES', ())):
            p.start()
            self.addCleanup(p.stop)
        self.paths = config.Paths(self.root)
        self.paths.make()
        self.rt = server.Runtime(self.paths, config.Settings(self.paths.settings), log=lambda m: None)
        self.token = server.write_token(self.paths.token)
        self.srv = server.make(self.rt, 0, token=self.token)
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()
        self.port = self.srv.server_address[1]
        self.base = f'http://127.0.0.1:{self.port}'
        self.socks = []

    def tearDown(self):
        for s in self.socks:
            try:
                s.close()
            except OSError:
                pass
        self.rt.shutdown()
        self.srv.shutdown()
        self.srv.server_close()

    def http(self, method, path, body=None, headers=None):
        h = {'Content-Type': 'application/json', 'Origin': self.base, 'X-Stinger-Token': self.token, **(headers or {})}
        req = urllib.request.Request(self.base + path, None if body is None else json.dumps(body).encode(), h, method=method)
        try:
            with urllib.request.urlopen(req, timeout=10) as r:
                return r.status, json.loads(r.read())
        except urllib.error.HTTPError as e:
            return e.code, json.loads(e.read() or b'{}')

    def window(self, cid='a' * 32):
        """A window connection: (socket, events list). Events are collected in the background."""
        s = ws.connect(f'ws://127.0.0.1:{self.port}/ws?cid={cid}', origin=self.base, headers={'X-Stinger-Token': self.token})
        self.socks.append(s)
        events = []

        def read():
            try:
                while True:
                    events.append(json.loads(s.recv()))
            except (ws.Closed, OSError, ValueError):
                pass
        threading.Thread(target=read, daemon=True).start()
        self.until(lambda: any(e['type'] == 'nightshift' for e in events))
        return s, events

    def until(self, test, seconds=10, what='it happened'):
        end = time.time() + seconds
        while time.time() < end:
            if test():
                return
            time.sleep(0.02)
        self.fail(f'waited {seconds} s and {what} did not')

    def connect_ollama(self, model='tiny:1b'):
        self.assertEqual(self.http('POST', '/stinger/connection', {'kind': 'ollama', 'url': self.model_url})[0], 200)
        self.assertEqual(self.http('POST', '/model', {'model': model})[0], 200)

    def say(self, s, events, text, **more):
        """Send text; wait until it is answered (busy off) or refused. The events since."""
        n, cmd = len(events), uuid.uuid4().hex
        s.send(json.dumps({'type': 'send', 'text': text, 'cid_cmd': cmd, **more}))
        self.until(lambda: any(e['type'] == 'command_rejected' and e['cid_cmd'] == cmd for e in events[n:]) or
                   (any(e['type'] == 'command_accepted' and e['cid_cmd'] == cmd for e in events[n:]) and any(e['type'] == 'busy' and not e['on'] for e in events[n:])),
                   what='the answer finished or was refused')
        return events[n:]

    def cmd(self, s, events, **c):
        n, c['cid_cmd'] = len(events), uuid.uuid4().hex
        s.send(json.dumps(c))
        self.until(lambda: any(e['type'] in ('command_accepted', 'command_rejected') and e.get('cid_cmd') == c['cid_cmd'] for e in events[n:]))
        return next(e for e in events[n:] if e.get('cid_cmd') == c['cid_cmd'])

    @staticmethod
    def answer(events):
        return next((e for e in events if e['type'] == 'reply_live' and e['state'] == 'kept'), None)


class FreshInstall(Base):
    def test_empty_and_says_what_is_missing(self):
        code, m = self.http('GET', '/model')
        self.assertEqual((code, m['current'], m['models']), (200, '', []))
        cat = self.http('GET', '/stinger/catalog')[1]
        self.assertEqual((cat['name'], cat['tools'], cat['skills'], cat['make'], cat['copy']), ('Assistant', [], [], [], 'stinger'))
        self.assertFalse(any(cat['capabilities'][k] for k in ('tasks', 'private', 'attachments', 'media', 'skills', 'gags')))
        self.assertEqual(self.http('GET', '/stinger/instructions')[1]['text'], '')
        self.assertEqual(self.http('GET', '/stinger/model-folders')[1]['folders'], [])
        s, ev = self.window()
        chats = next(e for e in ev if e['type'] == 'chats')
        self.assertEqual((chats['items'], chats['busy']), ([], False))
        got = self.say(s, ev, 'hi')
        self.assertIn('No model is chosen yet', next(e['reason'] for e in got if e['type'] == 'command_rejected'))
        self.assertFalse(any(e['type'] == 'busy' for e in got), 'refused before anything started')
        self.assertEqual(SEEN, [], 'nothing was sent anywhere')
        first = [e['type'] for e in ev[:4]]
        self.assertEqual(first, ['chats', 'history', 'busy', 'nightshift'], 'the first snapshot, in order')
        self.assertEqual(ev[1]['messages'], [])
        names = sorted(str(p.relative_to(self.root)) for p in pathlib.Path(self.root).rglob('*'))
        self.assertEqual([n for n in names if not n.startswith(('config', 'data', 'state'))], [])

    def test_nothing_from_outside_this_pc(self):
        self.assertEqual(self.http('GET', '/model', headers={'Host': 'evil.example:47950'})[0], 403)
        self.assertEqual(self.http('POST', '/stinger/instructions', {'text': 'x'}, headers={'Origin': 'https://evil.example'})[0], 403)
        self.assertEqual(self.http('POST', '/stinger/instructions', {'text': 'x'}, headers={'Origin': 'http://127.0.0.1:8080'})[0], 403, 'another local page')
        self.assertEqual(self.http('GET', '/stinger/instructions')[1]['text'], '')

    def test_only_with_the_token(self):
        self.assertEqual(oct(self.paths.token.stat().st_mode & 0o777), '0o600')
        for t in ('', 'wrong'):
            self.assertEqual(self.http('GET', '/stinger/catalog', headers={'X-Stinger-Token': t})[0], 403)
            self.assertEqual(self.http('POST', '/model', {'model': 'x'}, headers={'X-Stinger-Token': t})[0], 403)
        self.assertEqual(urllib.request.urlopen(self.base + '/health').status, 200, 'only "it is running" without the token')
        with self.assertRaises(ws.Closed):
            ws.connect(f'ws://127.0.0.1:{self.port}/ws?cid={"a" * 32}', origin=self.base)
        with self.assertRaises(ws.Closed):
            ws.connect(f'ws://127.0.0.1:{self.port}/ws?cid={"a" * 32}', origin=self.base, headers={'X-Stinger-Token': 'nope'})

    def test_the_runtime_can_prove_it_is_the_real_one(self):
        import hashlib
        import hmac
        nonce = uuid.uuid4().hex + uuid.uuid4().hex
        with urllib.request.urlopen(f'{self.base}/health?nonce={nonce}') as r:
            got = json.loads(r.read())
        want = hmac.new(self.token.encode(), b'stinger-runtime-proof:' + nonce.encode(), hashlib.sha256).hexdigest()
        self.assertEqual(got['proof'], want)
        with urllib.request.urlopen(f'{self.base}/health?nonce=short') as r:
            self.assertNotIn('proof', json.loads(r.read()))

    def test_a_server_on_another_computer_is_said_plainly(self):
        self.assertFalse(self.http('GET', '/stinger/connection')[1]['leaves_this_computer'])
        self.rt.settings.update(connection={'kind': 'ollama', 'url': 'http://192.0.2.50:11434'})
        r = self.http('GET', '/stinger/connection')[1]
        self.assertTrue(r['leaves_this_computer'])
        self.assertIn('192.0.2.50', r['warning'])


class Chatting(Base):
    def test_ollama_answer_streamed_saved_and_only_their_words_sent(self):
        self.connect_ollama()
        s, ev = self.window()
        REPLY['delay'] = 0.08
        got = self.say(s, ev, 'Say hello')
        kinds = [e['type'] for e in got]
        self.assertIn('reply_live', kinds)
        self.assertEqual(self.answer(got)['text'], 'Hello there friend')
        self.assertEqual(sum(1 for e in got if e['type'] == 'reply_live' and e['state'] == 'kept'), 1, 'finished once')
        self.assertFalse(any(e['type'] == 'answer' for e in got))
        acc = [i for i, e in enumerate(got) if e['type'] == 'command_accepted']
        first_busy = next(i for i, e in enumerate(got) if e['type'] == 'busy')
        self.assertLess(acc[0], first_busy, 'accepted before busy')
        self.assertEqual(SEEN[-1][0], '/api/chat')
        self.assertEqual(SEEN[-1][1]['messages'], [{'role': 'user', 'content': 'Say hello'}], 'nothing added')
        self.assertEqual(SEEN[-1][1]['model'], 'tiny:1b')
        chat = next(e for e in reversed(ev) if e['type'] == 'chats')
        self.assertEqual((chat['items'][0]['title'], chat['items'][0]['model'], chat['items'][0]['turns']), ('Say hello', 'tiny:1b', 1))
        saved = self.rt.chats.load(chat['current'])['messages']
        self.assertEqual(saved, [{'role': 'user', 'content': 'Say hello'}, {'role': 'assistant', 'content': 'Hello there friend'}])
        ctx = next(e for e in reversed(ev) if e['type'] == 'context')
        self.assertEqual(ctx['limit'], 8192)

    def test_their_own_instructions_exactly(self):
        self.connect_ollama()
        self.http('POST', '/stinger/instructions', {'text': 'Answer in French.'})
        s, ev = self.window()
        self.say(s, ev, 'one')
        self.say(s, ev, 'two')
        self.assertEqual(SEEN[-1][1]['messages'], [{'role': 'system', 'content': 'Answer in French.'}, {'role': 'user', 'content': 'one'},
                                                   {'role': 'assistant', 'content': 'Hello there friend'}, {'role': 'user', 'content': 'two'}])

    def test_openai_compatible_server(self):
        self.assertEqual(self.http('POST', '/stinger/connection', {'kind': 'openai', 'url': self.model_url})[0], 200)
        self.assertEqual([m['name'] for m in self.http('GET', '/model')[1]['models']], ['lm-model'])
        self.http('POST', '/model', {'model': 'lm-model'})
        s, ev = self.window()
        got = self.say(s, ev, 'hi')
        self.assertEqual(self.answer(got)['text'], 'Hello there friend')
        self.assertEqual(SEEN[-1][0], '/v1/chat/completions')

    def test_stop_keeps_what_was_written(self):
        self.connect_ollama()
        s, ev = self.window()
        REPLY.update(words=' '.join(f'w{i}' for i in range(200)), delay=0.03)
        n = len(ev)
        s.send(json.dumps({'type': 'send', 'text': 'long one', 'cid_cmd': uuid.uuid4().hex}))
        self.until(lambda: any(e['type'] == 'reply_live' for e in ev[n:]))
        cur = next(e for e in reversed(ev) if e['type'] == 'chats')['current']
        self.assertEqual(self.cmd(s, ev, type='stop', chat_id='0' * 12)['type'], 'command_rejected', 'a stale chat is refused')
        self.assertEqual(self.cmd(s, ev, type='stop', chat_id=cur)['type'], 'command_accepted')
        self.until(lambda: any(e['type'] == 'busy' and not e['on'] for e in ev[n:]), 2, 'Stop ended it')
        a = self.answer(ev[n:])
        self.assertTrue(a['stopped'] and a['text'].startswith('w0 w1') and not a['text'].endswith('w199'))
        cur = next(e for e in reversed(ev) if e['type'] == 'chats')['current']
        self.assertTrue(self.rt.chats.load(cur)['messages'][-1]['stopped'])

    def test_server_errors_in_plain_words(self):
        self.connect_ollama()
        self.rt.settings.update(model='broken')
        s, ev = self.window()
        got = self.say(s, ev, 'hi')
        self.assertIn('model failed to load', next(e['text'] for e in got if e['type'] == 'notify'))
        self.assertTrue(any(e['type'] == 'busy' and not e['on'] for e in got), 'a failure ends busy')
        self.assertEqual(self.http('POST', '/stinger/connection', {'kind': 'ollama', 'url': 'http://127.0.0.1:1'})[0], 400)
        self.assertEqual(self.http('POST', '/stinger/connection', {'kind': 'ollama', 'url': 'http://user:pw@127.0.0.1:1'})[0], 400)
        self.assertEqual(self.http('POST', '/model', {'model': 'not-there'})[0], 404)

    def test_chats_new_open_rename_delete(self):
        self.connect_ollama()
        s, ev = self.window()
        self.say(s, ev, 'first chat')
        first = next(e for e in reversed(ev) if e['type'] == 'chats')['current']
        self.assertEqual(self.cmd(s, ev, type='new', private=True)['type'], 'command_rejected')
        self.cmd(s, ev, type='new', private=False)
        self.until(lambda: next(e for e in reversed(ev) if e['type'] == 'chats')['current'] != first)
        self.say(s, ev, 'second chat')
        self.cmd(s, ev, type='rename', id=first, title='Renamed')
        self.until(lambda: any(i['title'] == 'Renamed' for i in next(e for e in reversed(ev) if e['type'] == 'chats')['items']))
        n = len(ev)
        self.assertEqual(self.cmd(s, ev, type='open', id='f' * 12)['type'], 'command_rejected')
        self.cmd(s, ev, type='open', id=first)
        self.until(lambda: any(e['type'] == 'history' and e['id'] == first for e in ev[n:]))
        h = next(e for e in ev[n:] if e['type'] == 'history' and e['id'] == first)
        self.assertEqual([m['content'] for m in h['messages']], ['first chat', 'Hello there friend'])
        self.cmd(s, ev, type='delete', id=first)
        self.until(lambda: len(next(e for e in reversed(ev) if e['type'] == 'chats')['items']) == 1)

    def test_a_command_sent_twice_runs_once(self):
        self.connect_ollama()
        s, ev = self.window()
        for _ in range(3):
            s.send(json.dumps({'type': 'send', 'text': 'once', 'cid_cmd': 'same-cmd-1'}))
        self.until(lambda: self.answer(ev) is not None)
        time.sleep(0.3)
        self.assertEqual(len(SEEN), 1)
        self.assertEqual(sum(1 for e in ev if e['type'] == 'command_accepted'), 1)


class TwoWindows(Base):
    def test_one_answer_two_windows(self):
        self.connect_ollama()
        a, ea = self.window('a' * 32)
        b, eb = self.window('b' * 32)
        self.say(a, ea, 'start')
        chat = next(e for e in reversed(ea) if e['type'] == 'chats')['current']
        self.until(lambda: any(i['id'] == chat for i in next(e for e in reversed(eb) if e['type'] == 'chats')['items']), what='window B saw the chat')
        REPLY.update(words=' '.join(f'w{i}' for i in range(150)), delay=0.03)
        n = len(ea)
        a.send(json.dumps({'type': 'send', 'text': 'long', 'cid_cmd': uuid.uuid4().hex, 'chat_id': chat}))
        self.until(lambda: any(e['type'] == 'reply_live' for e in ea[n:]))
        m = len(eb)
        self.cmd(b, eb, type='open', id=chat)
        self.until(lambda: any(e['type'] == 'busy' and e['on'] for e in eb[m:]), what='B sees it is being answered')
        self.until(lambda: any(e['type'] == 'reply_live' for e in eb[m:]), what='B sees it live')
        r = self.cmd(b, eb, type='send', text='me too', chat_id=chat)
        self.assertEqual(r['type'], 'command_rejected')
        self.assertIn('already being answered', r['reason'])
        self.assertFalse(any(e['type'] == 'command_accepted' for e in ea[n:] if e.get('cid_cmd') == r['cid_cmd']), "B's refusal never reaches A")
        self.assertEqual(self.cmd(b, eb, type='stop', chat_id=chat)['type'], 'command_accepted')
        self.until(lambda: self.answer(ea[n:]) is not None, 2, 'A got the answer B stopped')
        self.until(lambda: self.answer(eb[m:]) is not None, 2, 'B got it too')
        self.assertTrue(self.answer(ea[n:])['stopped'])
        self.assertEqual(len(SEEN), 2)
        msgs = self.rt.chats.load(chat)['messages']
        self.assertEqual([x['content'] for x in msgs[:3]], ['start', 'Hello there friend', 'long'])

    def test_rename_while_answering_keeps_the_answer_and_the_name(self):
        self.connect_ollama()
        a, ea = self.window('a' * 32)
        b, eb = self.window('b' * 32)
        self.say(a, ea, 'start')
        chat = next(e for e in reversed(ea) if e['type'] == 'chats')['current']
        REPLY.update(words=' '.join(f'w{i}' for i in range(60)), delay=0.02)
        n = len(ea)
        a.send(json.dumps({'type': 'send', 'text': 'long', 'cid_cmd': uuid.uuid4().hex, 'chat_id': chat}))
        self.until(lambda: any(e['type'] == 'reply_live' for e in ea[n:]))
        self.assertEqual(self.cmd(b, eb, type='rename', id=chat, title='Renamed')['type'], 'command_accepted')
        self.until(lambda: self.answer(ea[n:]) is not None, what='the answer finished')
        d = self.rt.chats.load(chat)
        self.assertEqual((d['title'], [m['content'] for m in d['messages']][-2:]), ('Renamed', ['long', ' '.join(f'w{i}' for i in range(60))]))

    def test_delete_and_send_never_interleave(self):
        """Integration room #79/#80: a chat deleted by one window while another starts an answer in it."""
        self.connect_ollama()
        a, ea = self.window('a' * 32)
        self.say(a, ea, 'start')
        chat = next(e for e in reversed(ea) if e['type'] == 'chats')['current']
        b, eb = self.window('b' * 32)
        self.cmd(b, eb, type='open', id=chat)
        deleted, go, real = threading.Event(), threading.Event(), self.rt.chats.delete

        def paused(cid):
            real(cid)
            deleted.set()
            go.wait(5)
        self.rt.chats.delete = paused
        b.send(json.dumps({'type': 'delete', 'id': chat, 'cid_cmd': uuid.uuid4().hex}))
        self.assertTrue(deleted.wait(5))
        n, cmd = len(ea), uuid.uuid4().hex
        a.send(json.dumps({'type': 'send', 'text': 'into the deleted chat', 'cid_cmd': cmd, 'chat_id': chat}))
        time.sleep(0.3)
        go.set()
        self.until(lambda: any(e.get('cid_cmd') == cmd for e in ea[n:]))
        r = next(e for e in ea[n:] if e.get('cid_cmd') == cmd)
        self.assertEqual(r['type'], 'command_rejected', 'no answer starts in a chat being deleted')
        time.sleep(0.2)
        self.assertFalse(self.rt.chats.exists(chat), 'the deleted chat does not come back')

    def test_open_racing_a_delete_never_lands_on_the_deleted_chat(self):
        """Integration room #90 (a note): open checked that the chat exists outside the lock delete uses."""
        self.connect_ollama()
        a, ea = self.window('a' * 32)
        self.say(a, ea, 'start')
        chat = next(e for e in reversed(ea) if e['type'] == 'chats')['current']
        b, eb = self.window('b' * 32)
        entered, go, real = threading.Event(), threading.Event(), self.rt.chats.delete

        def paused(cid):
            entered.set()
            go.wait(5)
            real(cid)
        self.rt.chats.delete = paused
        a.send(json.dumps({'type': 'delete', 'id': chat, 'cid_cmd': uuid.uuid4().hex}))
        self.assertTrue(entered.wait(5))
        n = len(eb)
        b.send(json.dumps({'type': 'open', 'id': chat}))     # without cid_cmd here; Admission covers the same race with one
        time.sleep(0.3)
        go.set()
        self.until(lambda: any(e['type'] in ('command_accepted', 'command_rejected') for e in eb[n:]))
        self.assertEqual(next(e for e in eb[n:] if e['type'] in ('command_accepted', 'command_rejected'))['type'], 'command_rejected')
        self.assertNotEqual(self.rt.views['b' * 32], chat)

    def test_no_answer_starts_while_the_model_is_switched(self):
        self.connect_ollama()
        a, ea = self.window('a' * 32)
        self.rt.switching.acquire()
        try:
            r = self.say(a, ea, 'during the switch')
            self.assertIn('being switched', next(e for e in r if e['type'] == 'command_rejected')['reason'])
        finally:
            self.rt.switching.release()
        self.assertTrue(any(e['type'] == 'command_accepted' for e in self.say(a, ea, 'after it')))

    def test_back_to_the_same_chat_after_reconnecting(self):
        self.connect_ollama()
        a, ea = self.window('c' * 32)
        self.say(a, ea, 'remember me')
        chat = next(e for e in reversed(ea) if e['type'] == 'chats')['current']
        a.close()
        a2, ea2 = self.window('c' * 32)
        self.assertEqual(next(e for e in ea2 if e['type'] == 'chats')['current'], chat)
        self.assertEqual(len(SEEN), 1, 'reconnecting sent nothing again')
        self.assertEqual(next(e for e in ea2 if e['type'] == 'history')['messages'][0]['content'], 'remember me')


class LinkedFolder(Base):
    def test_a_model_in_a_linked_folder(self):
        lib = pathlib.Path(self.root, 'my models')
        lib.mkdir()
        gguf.write(str(lib / 'Tiny-Q4_0.gguf'), {'general.architecture': 'llama', 'llama.context_length': 4096, 'general.name': 'Tiny'})
        before = {p: p.read_bytes() for p in lib.iterdir()}
        fake = pathlib.Path(self.root, 'llama-server')
        fake.write_text(FAKE_LLAMA.replace('PYTHON', sys.executable))
        fake.chmod(0o755)
        self.rt.settings.update(llama_server=str(fake))
        code, out = self.http('POST', '/stinger/model-folders', {'path': str(lib)})
        self.assertEqual((code, out['folders'][0]['models'][0]['name'], out['llama_server']), (200, 'tiny:q4_0', True))
        self.assertEqual(self.http('POST', '/stinger/model-folders', {'path': '/etc'})[0], 400)
        self.assertEqual([m['source'] for m in self.http('GET', '/model')[1]['models']], ['folder'])
        code, out = self.http('POST', '/model', {'model': 'tiny:q4_0'})
        self.assertEqual(code, 200, out)
        args = json.loads(pathlib.Path(str(fake) + '.args').read_text())
        self.assertEqual(args[args.index('-c') + 1], '4096', 'no more context than the model has')
        self.assertIn('--fit', args)
        s, ev = self.window()
        got = self.say(s, ev, 'hi')
        self.assertEqual(self.answer(got)['text'], 'from tiny:q4_0')
        self.say(s, ev, 'again')
        self.assertEqual(len(pathlib.Path(str(fake) + '.starts').read_text().split()), 1, 'started once, not again for each message')
        self.assertIn('loading tensors', (self.paths.state / 'llama-server.log').read_text()[:100], 'its output goes to the log')
        self.rt.runner.stop()
        self.assertEqual({p: p.read_bytes() for p in lib.iterdir()}, before, 'the model folder is untouched')
        self.assertEqual(self.http('DELETE', '/stinger/model-folders', {'path': str(lib)})[1]['folders'], [])

    def test_closing_while_a_model_loads(self):
        lib = pathlib.Path(self.root, 'lib2')
        lib.mkdir()
        gguf.write(str(lib / 'Slow-Q4_0.gguf'), {'general.architecture': 'llama'})
        fake = pathlib.Path(self.root, 'llama-server')
        fake.write_text(FAKE_LLAMA.replace('PYTHON', sys.executable))
        fake.chmod(0o755)
        pathlib.Path(str(fake) + '.never').write_text('')
        self.rt.settings.update(llama_server=str(fake))
        self.http('POST', '/stinger/model-folders', {'path': str(lib)})
        t = threading.Thread(target=lambda: self.http('POST', '/model', {'model': 'slow:q4_0'}), daemon=True)
        t.start()
        self.until(lambda: pathlib.Path(str(fake) + '.starts').exists(), what='llama-server started')
        proc = self.rt.runner.proc
        t0 = time.time()
        self.rt.shutdown()
        self.assertLess(time.time() - t0, 12, 'closing does not wait for the model to load')
        self.assertIsNotNone(proc.poll(), 'and llama-server is gone')
        t.join(5)
        self.assertFalse(t.is_alive(), 'the waiting request got its answer')

    def test_without_llama_server_it_says_so(self):
        lib = pathlib.Path(self.root, 'lib')
        lib.mkdir()
        gguf.write(str(lib / 'm.gguf'), {'general.architecture': 'llama'})
        self.rt.settings.update(llama_server='/nonexistent/llama-server')
        with unittest.mock.patch('shutil.which', return_value=None):
            self.http('POST', '/stinger/model-folders', {'path': str(lib)})
            code, out = self.http('POST', '/model', {'model': 'm:latest'})
        self.assertEqual(code, 409)
        self.assertIn('need llama-server', out['message'])


class LlamaServerChoice(Base):
    """Find llama-server… (the owner, 13 Dec): Stinger runs folder models without Ollama, also when llama-server is not on PATH."""

    def program(self, name='llama-server', script=None):
        f = pathlib.Path(self.root, 'bin', name)
        f.parent.mkdir(exist_ok=True)
        f.write_text(script or FAKE_LLAMA.replace('PYTHON', sys.executable))
        f.chmod(0o755)
        return f

    def test_pick_use_and_forget(self):
        lib = pathlib.Path(self.root, 'models')
        lib.mkdir()
        gguf.write(str(lib / 'Tiny-Q4_0.gguf'), {'general.architecture': 'llama', 'llama.context_length': 4096, 'general.name': 'Tiny'})
        fake = self.program()
        with unittest.mock.patch('shutil.which', return_value=None):
            self.assertEqual(self.http('GET', '/stinger/llama-server')[1], {'ok': True, 'found': False, 'path': '', 'chosen': False, 'problem': '',
                                                                             'suggestions': [], 'suggested_path': ''})
            out = self.http('POST', '/stinger/model-folders', {'path': str(lib)})[1]
            self.assertEqual((out['llama_server'], out['llama_server_path'], out['llama_server_chosen']), (False, '', False))
            code, out = self.http('POST', '/model', {'model': 'tiny:q4_0'})
            self.assertEqual(code, 409)
            self.assertIn('Find llama-server', out['message'], 'the message points at the button')
            code, out = self.http('POST', '/stinger/llama-server', {'path': str(fake)})
            self.assertEqual((code, out), (200, {'ok': True, 'found': True, 'path': str(fake), 'chosen': True, 'problem': '',
                                                 'suggestions': [], 'suggested_path': ''}))
            self.assertEqual(self.rt.settings.get('llama_server'), str(fake))
            out = self.http('GET', '/stinger/model-folders')[1]
            self.assertEqual((out['llama_server'], out['llama_server_path'], out['llama_server_chosen']), (True, str(fake), True))
            self.assertEqual(self.http('POST', '/model', {'model': 'tiny:q4_0'})[0], 200)
            s, ev = self.window()
            self.assertEqual(self.answer(self.say(s, ev, 'hi'))['text'], 'from tiny:q4_0', 'the picked llama-server runs the folder model')
            self.rt.runner.stop()
            code, out = self.http('POST', '/stinger/llama-server', {'path': ''})
            self.assertEqual((code, out['found'], out['chosen']), (200, False, False))
            self.assertEqual(self.rt.settings.get('llama_server'), '')
        with unittest.mock.patch('shutil.which', return_value=str(fake)):
            out = self.http('GET', '/stinger/llama-server')[1]
            self.assertEqual((out['found'], out['path'], out['chosen']), (True, str(fake), False), 'found on PATH, not picked')

    def test_a_link_is_kept_as_a_link(self):
        real = self.program('llama-server-b1234')
        link = pathlib.Path(self.root, 'bin', 'llama-server')
        link.symlink_to(real)
        out = self.http('POST', '/stinger/llama-server', {'path': str(link)})[1]
        self.assertEqual(out['path'], str(link), 'a link moved to a newer build keeps working')

    def test_refuses_what_is_not_llama_server(self):
        not_run = pathlib.Path(self.root, 'plain.txt')
        not_run.write_text('hello')
        other = self.program('other', '#!/bin/sh\necho "usage: other [--verbose]"\n')
        pid_file = pathlib.Path(self.root, 'slow.pid')
        slow = self.program('slow', f'#!/bin/sh\necho $$ > {pid_file}\nexec sleep 300\n')
        cases = [(None, 'full path'), (7, 'full path'), ('', None), ('bin/llama-server', 'starting with /'), ('/x\0y', 'full path'),
                 (str(pathlib.Path(self.root, 'nothing-here')), 'no file there'), (self.root, 'no file there'),
                 (str(not_run), 'not a program this account can run'), (str(other), 'not llama-server')]
        for path, words in cases:
            if path == '':
                continue                            # '' forgets the choice: tested above
            code, out = self.http('POST', '/stinger/llama-server', {'path': path})
            self.assertEqual(code, 400, (path, out))
            self.assertIn(words, out['message'], path)
            self.assertEqual(self.rt.settings.get('llama_server'), '', 'nothing kept')
        with unittest.mock.patch.object(models, 'HELP_TIMEOUT_S', 1):
            t0 = time.time()
            code, out = self.http('POST', '/stinger/llama-server', {'path': str(slow)})
        self.assertEqual(code, 400)
        self.assertIn('did not answer in time', out['message'])
        self.assertLess(time.time() - t0, 10)
        pid = int(pid_file.read_text())
        self.until(lambda: not os.path.exists(f'/proc/{pid}') or open(f'/proc/{pid}/stat').read().split()[2] == 'Z', what='the slow program is gone')
        self.assertEqual(self.rt.settings.get('llama_server'), '')

    def test_a_program_that_floods_its_help_is_refused_without_keeping_it_all(self):
        """Review of fc60806 (#346): the whole output was buffered before it was cut. Now at most about 1 MB is read."""
        pid_file = pathlib.Path(self.root, 'flood.pid')
        flood = self.program('flood', f'#!{sys.executable}\nimport os, sys\nopen({str(pid_file)!r}, "w").write(str(os.getpid()))\n'
                                      'line = "--model FNAME --port PORT " * 100 + "\\n"\nwhile True:\n    sys.stdout.write(line)\n')
        seen = []
        real_read = os.read
        def counting_read(fd, n):
            b = real_read(fd, n)
            seen.append(len(b))
            return b
        t0 = time.time()
        with unittest.mock.patch.object(models.os, 'read', counting_read):
            code, out = self.http('POST', '/stinger/llama-server', {'path': str(flood)})
        self.assertEqual(code, 400)
        self.assertIn('not llama-server', out['message'])
        self.assertLess(time.time() - t0, 10)
        self.assertLessEqual(sum(seen), models.HELP_MOST_BYTES + 65536, 'reading stopped at the limit')
        pid = int(pid_file.read_text())
        self.until(lambda: not os.path.exists(f'/proc/{pid}') or open(f'/proc/{pid}/stat').read().split()[2] == 'Z', what='the flooding program is gone')
        self.assertEqual(self.rt.settings.get('llama_server'), '')
        good = self.program()
        self.assertEqual(self.http('POST', '/stinger/llama-server', {'path': str(good)})[0], 200)
        self.assertEqual(self.http('POST', '/stinger/llama-server', {'path': str(flood)})[0], 400)
        self.assertEqual(self.rt.settings.get('llama_server'), str(good), 'a refusal keeps the earlier choice')
        pid = int(pid_file.read_text())
        self.until(lambda: not os.path.exists(f'/proc/{pid}') or open(f'/proc/{pid}/stat').read().split()[2] == 'Z', what='the second flooding program is gone')

    def test_a_program_in_a_folder_with_spaces(self):
        real = self.program()
        spaced = pathlib.Path(self.root, 'my tools', 'llama server')
        spaced.parent.mkdir()
        shutil.copy(real, spaced)
        code, out = self.http('POST', '/stinger/llama-server', {'path': str(spaced)})
        self.assertEqual((code, out['path'], out['chosen']), (200, str(spaced), True))

    def test_a_picked_program_that_went_away(self):
        fake = self.program()
        self.http('POST', '/stinger/llama-server', {'path': str(fake)})
        fake.unlink()
        with unittest.mock.patch('shutil.which', return_value=None):
            out = self.http('GET', '/stinger/llama-server')[1]
        self.assertEqual((out['found'], out['chosen']), (False, False))
        self.assertIn('no longer at ' + str(fake), out['problem'])
        with unittest.mock.patch('shutil.which', return_value=None):
            out = self.http('GET', '/stinger/model-folders')[1]
        self.assertIn('no longer at ' + str(fake), out['llama_server_problem'], 'the Model folders panel can show it too')
        out = self.http('POST', '/stinger/llama-server', {'path': ''})[1]
        self.assertEqual(out['problem'], '', 'Forget clears it')


class LlamaServerSuggestions(Base):
    """Use this one (integration room #386): Stinger looks in the usual places for a llama-server, names only, and offers what it finds."""

    def setUp(self):
        super().setUp()
        self.home = pathlib.Path(self.root, 'home')
        self.home.mkdir()
        self.mnt = pathlib.Path(self.root, 'mnt')
        self.mnt.mkdir()
        self.opt = pathlib.Path(self.root, 'opt')
        self.opt.mkdir()
        for p in (unittest.mock.patch.dict(os.environ, {'HOME': str(self.home)}),
                  unittest.mock.patch.object(models, 'mount_roots', lambda: (str(self.mnt),)),
                  unittest.mock.patch.object(models, 'SYSTEM_PLACES', (str(self.opt),)),
                  unittest.mock.patch.object(models, 'HOME_PLACES', SHIPPED_HOME_PLACES),
                  unittest.mock.patch('shutil.which', return_value=None)):
            p.start()
            self.addCleanup(p.stop)

    def program(self, where, marker=None):
        f = pathlib.Path(where)
        f.parent.mkdir(parents=True, exist_ok=True)
        f.write_text(FAKE_LLAMA.replace('PYTHON', sys.executable) if not marker else f'#!/bin/sh\ntouch {marker}\n')
        f.chmod(0o755)
        return str(f)

    def ask(self):
        self.rt.llama_finder = models.LlamaFinder()       # a fresh look each time (results are reused for 30 s)
        return self.http('GET', '/stinger/llama-server')[1]

    def test_nothing_to_suggest_in_an_empty_home(self):
        out = self.ask()
        self.assertEqual((out['found'], out['suggestions'], out['suggested_path']), (False, [], ''))

    def test_finds_a_build_in_the_home_folder_and_on_another_drive(self):
        built = self.program(self.home / 'llama.cpp' / 'build' / 'bin' / 'llama-server')
        unpacked = self.program(self.home / 'Downloads' / 'llama-b5000-bin-ubuntu-x64' / 'build' / 'bin' / 'llama-server')
        drive = self.program(self.mnt / 'fast' / 'llama.cpp' / 'build' / 'bin' / 'llama-server')
        by_hand = self.program(self.opt / 'llama' / 'bin' / 'llama-server')
        out = self.ask()
        self.assertEqual(sorted(out['suggestions']), sorted([built, unpacked, drive, by_hand]))
        self.assertEqual(out['suggested_path'], out['suggestions'][0])

    def test_nearest_the_linked_model_folder_first(self):
        self.program(self.home / 'llama.cpp' / 'build' / 'bin' / 'llama-server')
        near = self.program(pathlib.Path(self.root, 'data', 'llama.cpp') / 'build' / 'bin' / 'llama-server')
        lib = pathlib.Path(self.root, 'data', 'ai', 'models')
        lib.mkdir(parents=True)
        self.http('POST', '/stinger/model-folders', {'path': str(lib)})
        self.assertEqual(self.ask()['suggested_path'], near)

    def test_only_runnable_files_named_llama_server_and_none_is_run(self):
        marker = pathlib.Path(self.root, 'was-run')
        self.program(self.home / 'llama.cpp' / 'build' / 'bin' / 'llama-server', marker=marker)
        plain = self.home / 'llama-two' / 'bin' / 'llama-server'
        plain.parent.mkdir(parents=True)
        plain.write_text('not a program')
        (self.home / 'llama-three' / 'llama-server').mkdir(parents=True)          # a folder with that name
        self.program(self.home / 'other' / 'build' / 'bin' / 'llama-server')      # not in a llama folder
        out = self.ask()
        self.assertEqual(out['suggestions'], [str(self.home / 'llama.cpp' / 'build' / 'bin' / 'llama-server')])
        self.assertFalse(marker.exists(), 'looking runs nothing')
        code, r = self.http('POST', '/stinger/llama-server', {'path': out['suggested_path']})
        self.assertEqual(code, 400, 'picking it still gets the full check')
        self.assertIn('not llama-server', r['message'])

    def test_use_this_one(self):
        built = self.program(self.home / 'llama.cpp' / 'build' / 'bin' / 'llama-server')
        out = self.ask()
        code, r = self.http('POST', '/stinger/llama-server', {'path': out['suggested_path']})
        self.assertEqual((code, r['found'], r['chosen'], r['path'], r['suggestions']), (200, True, True, built, []))
        self.assertEqual(self.ask()['suggestions'], [], 'nothing is suggested once one is in use')

    def test_at_most_five(self):
        for i in range(8):
            self.program(self.home / f'llama-{i}' / 'llama-server')
        self.assertEqual(len(self.ask()['suggestions']), models.MOST_SUGGESTIONS)

    def test_a_huge_or_slow_folder_is_read_only_so_far(self):
        """Review of c11572d (#399): one folder's names were all read, whatever the budget."""
        read = []
        class Entry:
            def __init__(self, i):
                self.name, self.path = f'thing{i}', f'/nowhere/thing{i}'
            def is_dir(self, follow_symlinks=True):
                return False
        class Many:
            def __init__(self, slow):
                self.slow = slow
            def __enter__(self):
                return self
            def __exit__(self, *a):
                return False
            def __iter__(self):
                for i in range(10 ** 6):
                    read.append(i)
                    if self.slow:
                        time.sleep(0.01)
                    yield Entry(i)
        with unittest.mock.patch.object(models.os, 'scandir', lambda path='.': Many(False)):
            models.find_llama_servers(home=str(self.home))
        self.assertLessEqual(len(read), models.MOST_ENTRIES_LOOKED_AT + 1, 'the whole search reads a bounded number of names')
        read.clear()
        with unittest.mock.patch.object(models.os, 'scandir', lambda path='.': Many(False)), \
                unittest.mock.patch.object(models, 'MOST_ENTRIES_LOOKED_AT', 10 ** 9):
            models.find_llama_servers(home=str(self.home), deadline=time.monotonic() + 60)
        self.assertLessEqual(len(read), models.MOST_FOLDERS_LOOKED_AT * (models.MOST_ENTRIES_PER_FOLDER + 1), 'and each folder only so far')
        read.clear()
        t0 = time.monotonic()
        with unittest.mock.patch.object(models.os, 'scandir', lambda path='.': Many(True)):
            models.find_llama_servers(home=str(self.home), deadline=time.monotonic() + 0.3)
        self.assertLess(time.monotonic() - t0, 2, 'the time budget is kept inside a slow folder too')
        self.assertLess(len(read), 200)

    def test_a_folder_full_of_llama_folders_is_looked_into_only_so_far(self):
        class Entry:
            def __init__(self, i):
                self.name, self.path = f'llama{i}', f'/nowhere/llama{i}'
            def is_dir(self, follow_symlinks=True):
                return True
        class Many:
            def __enter__(self):
                return self
            def __exit__(self, *a):
                return False
            def __iter__(self):
                return (Entry(i) for i in range(10 ** 5))
        looked = []
        real_isfile = os.path.isfile
        def isfile(p):
            looked.append(p)
            return real_isfile(p)
        with unittest.mock.patch.object(models.os, 'scandir', lambda path='.': Many()), \
                unittest.mock.patch.object(models.os.path, 'isfile', isfile):
            models.find_llama_servers(home=str(self.home), deadline=time.monotonic() + 30)
        per_folder = models.MOST_KEPT_PER_FOLDER * len(models.INSIDE)
        self.assertLessEqual(len(looked), models.MOST_FOLDERS_LOOKED_AT * per_folder + 50, 'kept folders are capped before sorting')

    def test_a_slow_drive_costs_at_most_the_budget(self):
        real = os.scandir
        def slow(path='.'):
            if str(path).startswith(str(self.mnt)):
                time.sleep(30)
            return real(path)
        self.program(self.home / 'llama.cpp' / 'llama-server')
        with unittest.mock.patch.object(models.os, 'scandir', slow):
            t0 = time.time()
            out = self.ask()
            took = time.time() - t0
        self.assertLess(took, models.SEARCH_BUDGET_S + 2, 'the panel is not held up')
        self.assertIsInstance(out['suggestions'], list)


class ToolsInChat(Base):
    def share(self):
        self.shared = pathlib.Path(self.root, 'shared')
        self.shared.mkdir()
        (self.shared / 'notes.txt').write_text('buy milk\n')
        code, out = self.http('POST', '/stinger/tools', {'on': True, 'add': str(self.shared)})
        self.assertEqual((code, out['on'], out['folders']), (200, True, [str(self.shared)]))

    def test_off_until_switched_on(self):
        global TOOL_CALL
        TOOL_CALL = ('list_dir', {'path': '.'})
        self.connect_ollama()
        s, ev = self.window()
        self.say(s, ev, 'what is here?')
        self.assertNotIn('tools', SEEN[-1][1], 'no tool descriptions while tools are off')
        self.assertEqual(self.http('GET', '/stinger/catalog')[1]['tools'], [])
        self.http('POST', '/stinger/tools', {'on': True})
        self.say(s, ev, 'again')
        self.assertNotIn('tools', SEEN[-1][1], 'on, but no folder shared: still none')

    def test_reading_with_ollama(self):
        global TOOL_CALL
        self.share()
        TOOL_CALL = ('read_file', {'path': 'notes.txt'})
        self.connect_ollama()
        cat = self.http('GET', '/stinger/catalog')[1]
        self.assertTrue(cat['capabilities']['tools'])
        self.assertEqual([t['name'] for t in cat['tools']], ['list_dir', 'read_file', 'search_files', 'write_file', 'edit_file'])
        s, ev = self.window()
        got = self.say(s, ev, 'what do I need to buy?')
        self.assertEqual(SEEN[0][1]['messages'], [{'role': 'user', 'content': 'what do I need to buy?'}], 'only their words, and the tool descriptions')
        self.assertEqual({t['function']['name'] for t in SEEN[0][1]['tools']}, set(tools.TOOLS))
        self.assertEqual(next(e for e in got if e['type'] == 'tool')['name'], 'read_file')
        kept = [e['text'] for e in got if e['type'] == 'reply_live' and e['state'] == 'kept']
        self.assertEqual(kept, ['Let me look.', 'Tool said: buy milk'])
        self.assertEqual(SEEN[1][1]['messages'][-1], {'role': 'tool', 'content': 'buy milk', 'tool_name': 'read_file'})

    def test_writing_asks_first_openai(self):
        global TOOL_CALL
        self.share()
        TOOL_CALL = ('write_file', {'path': 'todo.txt', 'content': 'call mom'})
        self.http('POST', '/stinger/connection', {'kind': 'openai', 'url': self.model_url})
        self.http('POST', '/model', {'model': 'lm-model'})
        s, ev = self.window()
        n = len(ev)
        s.send(json.dumps({'type': 'send', 'text': 'note it down', 'cid_cmd': uuid.uuid4().hex}))
        self.until(lambda: any(e['type'] == 'approval' for e in ev[n:]), what='it asked')
        ask = next(e for e in ev[n:] if e['type'] == 'approval')
        self.assertIn('todo.txt', ask['summary'])
        self.assertFalse((self.shared / 'todo.txt').exists(), 'nothing written before the answer')
        b, eb = self.window('b' * 32)                       # another window on the same chat sees the question too
        chat = next(e for e in reversed(ev) if e['type'] == 'chats')['current']
        self.cmd(b, eb, type='open', id=chat)
        self.until(lambda: any(e['type'] == 'approval' and e['id'] == ask['id'] for e in eb))
        self.assertEqual(self.cmd(s, ev, type='approve', id=ask['id'], ok=True)['type'], 'command_accepted')
        self.assertEqual(self.cmd(b, eb, type='approve', id=ask['id'], ok=False)['type'], 'command_rejected', 'answered once')
        self.until(lambda: any(e['type'] == 'busy' and not e['on'] for e in ev[n:]))
        self.assertEqual((self.shared / 'todo.txt').read_text(), 'call mom')
        tool_msg = SEEN[-1][1]['messages'][-1]
        self.assertEqual((tool_msg['role'], tool_msg['tool_call_id']), ('tool', 'call_9'))
        self.assertTrue(any(e['type'] == 'approval_resolved' and e['ok'] for e in eb))

    def test_no_means_no_and_stop_too(self):
        global TOOL_CALL
        self.share()
        TOOL_CALL = ('edit_file', {'path': 'notes.txt', 'old_text': 'milk', 'new_text': 'eggs'})
        self.connect_ollama()
        s, ev = self.window()
        n = len(ev)
        s.send(json.dumps({'type': 'send', 'text': 'change it', 'cid_cmd': uuid.uuid4().hex}))
        self.until(lambda: any(e['type'] == 'approval' for e in ev[n:]))
        ask = next(e for e in ev[n:] if e['type'] == 'approval')
        self.cmd(s, ev, type='approve', id=ask['id'], ok=False)
        self.until(lambda: any(e['type'] == 'busy' and not e['on'] for e in ev[n:]))
        self.assertEqual((self.shared / 'notes.txt').read_text(), 'buy milk\n')
        self.assertIn('said no', SEEN[-1][1]['messages'][-1]['content'])
        n = len(ev)
        s.send(json.dumps({'type': 'send', 'text': 'change it now', 'cid_cmd': uuid.uuid4().hex}))
        self.until(lambda: any(e['type'] == 'approval' for e in ev[n:]))
        self.cmd(s, ev, type='stop')
        self.until(lambda: any(e['type'] == 'busy' and not e['on'] for e in ev[n:]), 3, 'Stop ended the question')
        self.assertEqual((self.shared / 'notes.txt').read_text(), 'buy milk\n')

    def test_folder_limits(self):
        d = pathlib.Path(self.root, 'ok')
        (d / 'sub').mkdir(parents=True)
        (d / 'a.md').write_text('alpha beta\n')
        (d / 'sub' / 'b.md').write_text('Beta gamma\n')
        outside = pathlib.Path(self.root, 'secret.txt')
        outside.write_text('secret')
        (d / 'link').symlink_to(outside)
        asked = []
        box = tools.Tools([str(d)], lambda q: asked.append(q) or True)
        self.assertIn('file\ta.md', box.run('list_dir', {'path': str(d)}))
        self.assertEqual(box.run('read_file', {'path': 'a.md'}), 'alpha beta')
        self.assertEqual(len(box.run('search_files', {'folder': '.', 'text': 'BETA'}).splitlines()), 2)
        self.assertEqual(len(box.run('search_files', {'folder': '.', 'text': 'beta', 'names': 'b.*'}).splitlines()), 1)
        for name, args in (('read_file', {'path': str(outside)}), ('read_file', {'path': 'link'}), ('read_file', {'path': '../secret.txt'}),
                           ('list_dir', {'path': '/'}), ('write_file', {'path': '../x.txt', 'content': 'x'}), ('nope', {}), ('read_file', {})):
            self.assertTrue(box.run(name, args).startswith('REFUSED'), (name, args))
        self.assertEqual(box.run('write_file', {'path': 'new.txt', 'content': 'hi'}), f'created {d}/new.txt')
        self.assertTrue(box.run('edit_file', {'path': 'a.md', 'old_text': 'x', 'new_text': 'y'}).startswith('REFUSED'))
        self.assertEqual(box.run('edit_file', {'path': 'a.md', 'old_text': 'alpha', 'new_text': 'omega'}), f'changed {d}/a.md')
        self.assertEqual((d / 'a.md').read_text(), 'omega beta\n')
        self.assertEqual(len(asked), 2, 'both changes were asked about')
        self.assertEqual(outside.read_text(), 'secret')
        self.assertTrue(tools.Tools([], lambda q: True).run('list_dir', {'path': '/tmp'}).startswith('REFUSED'))


class ChatStore(unittest.TestCase):
    def test_rename_never_puts_back_older_messages(self):
        """Integration room #79/#80: rename read the chat and wrote it back in two steps; an answer saved between was lost."""
        from stinger_runtime import store
        c = store.Chats(tempfile.mkdtemp())
        cid = c.new_id()
        first = [{'role': 'user', 'content': 'question'}]
        c.save(cid, first, model='m')
        loaded, resume, load = threading.Event(), threading.Event(), c.load

        def paused_load(i):
            d = load(i)
            if threading.current_thread().name == 'rename':
                loaded.set()
                resume.wait(5)
            return d
        c.load = paused_load
        r = threading.Thread(name='rename', target=c.rename, args=(cid, 'New title'))
        r.start()
        self.assertTrue(loaded.wait(5))
        w = threading.Thread(target=c.save, args=(cid, first + [{'role': 'assistant', 'content': 'the answer'}], 'm'))
        w.start()
        w.join(0.3)
        resume.set()
        r.join(5)
        w.join(5)
        d = load(cid)
        self.assertEqual((d['title'], [m['content'] for m in d['messages']]), ('New title', ['question', 'the answer']))


class Admission(unittest.TestCase):
    """Commands from two windows that land in each other's gaps, driven in-process at the exact moment (integration room #100)."""
    class Sock:
        def __init__(self):
            self.events = []

        def send(self, text):
            self.events.append(json.loads(text))

    def setUp(self):
        self.paths = config.Paths(tempfile.mkdtemp())
        self.paths.make()
        self.rt = server.Runtime(self.paths, config.Settings(self.paths.settings), log=lambda m: None)
        self.a, self.b = self.rt.attach('window-a', self.Sock()), self.rt.attach('window-b', self.Sock())
        self.target = self.rt.chats.new_id()
        self.rt.chats.save(self.target, [{'role': 'user', 'content': 'old'}], 'm')

    def test_open_with_a_command_id_racing_a_delete(self):
        """The duplicate check takes the lock only briefly, so a delete could land between open's look and its move."""
        looked, resume, exists = threading.Event(), threading.Event(), self.rt.chats.exists

        def paused(cid):
            here = exists(cid)
            if threading.current_thread().name == 'opener' and cid == self.target:
                looked.set()
                resume.wait(5)
            return here
        self.rt.chats.exists = paused
        opener = threading.Thread(name='opener', target=self.rt.command, args=(self.a, {'type': 'open', 'id': self.target, 'cid_cmd': 'open-test-0001'}))
        opener.start()
        self.assertTrue(looked.wait(5))
        deleter = threading.Thread(target=self.rt.command, args=(self.b, {'type': 'delete', 'id': self.target, 'cid_cmd': 'delete-test-0001'}))
        deleter.start()
        deleter.join(0.3)
        resume.set()
        opener.join(5)
        deleter.join(5)
        self.assertFalse(opener.is_alive() or deleter.is_alive())
        self.assertFalse(exists(self.target), 'the delete went through')
        self.assertNotEqual(self.a.chat, self.target, 'the window that opened it was moved on, not left on the deleted chat')


class ToolAttacks(unittest.TestCase):
    """The review findings (integration room #33): links planted or swapped in, a file changed while the person decides, previews."""
    def setUp(self):
        self.t = pathlib.Path(tempfile.mkdtemp())
        self.shared, self.outside = self.t / 'shared', self.t / 'outside'
        (self.shared / 'sub').mkdir(parents=True)
        self.outside.mkdir()
        (self.outside / 'secret.txt').write_text('secret')
        (self.shared / 'note.txt').write_text('first line\n')
        self.asked = []

    def box(self, answer=lambda q: True):
        return tools.Tools([str(self.shared)], lambda q: self.asked.append(q) or answer(q))

    def test_a_planted_temporary_link_is_not_followed(self):
        for name in ('note.txt.stinger-tmp', '.note.txt.stinger-tmp'):
            (self.shared / name).symlink_to(self.outside / 'secret.txt')
        self.assertEqual(self.box().run('write_file', {'path': 'note.txt', 'content': 'new'}), f'replaced {self.shared}/note.txt')
        self.assertEqual(((self.outside / 'secret.txt').read_text(), (self.shared / 'note.txt').read_text()), ('secret', 'new'))
        self.assertFalse([p for p in self.shared.iterdir() if p.name.endswith('.stinger-tmp') and not p.is_symlink()], 'no temporary left')

    def test_the_file_itself_a_link(self):
        (self.shared / 'link.txt').symlink_to(self.outside / 'secret.txt')
        (self.shared / 'inner.txt').write_text('x')
        (self.shared / 'inner-link.txt').symlink_to(self.shared / 'inner.txt')
        r = self.box().run('write_file', {'path': 'link.txt', 'content': 'pwned'})
        self.assertTrue(r.startswith('REFUSED'), r)
        self.assertEqual((self.outside / 'secret.txt').read_text(), 'secret')
        r = self.box().run('write_file', {'path': 'inner-link.txt', 'content': 'y'})      # a link that stays inside: the real file there
        self.assertEqual((r, (self.shared / 'inner.txt').read_text()), (f'replaced {self.shared}/inner.txt', 'y'))
        self.assertTrue((self.shared / 'inner-link.txt').is_symlink())

    def test_a_folder_swapped_for_a_link_while_deciding(self):
        def swap(_):
            (self.shared / 'sub').rename(self.shared / 'sub-was')
            (self.shared / 'sub').symlink_to(self.outside)
            return True
        r = self.box(swap).run('write_file', {'path': 'sub/secret.txt', 'content': 'pwned'})
        self.assertTrue(r.startswith('REFUSED'), r)
        self.assertEqual((self.outside / 'secret.txt').read_text(), 'secret')
        self.assertFalse((self.outside / 'pwned').exists())

    def test_a_change_made_while_deciding_is_kept(self):
        def meanwhile(_):
            (self.shared / 'note.txt').write_text('first line\nmy own edit\n')
            return True
        r = self.box(meanwhile).run('edit_file', {'path': 'note.txt', 'old_text': 'first', 'new_text': 'second'})
        self.assertIn('changed while you were deciding', r)
        self.assertEqual((self.shared / 'note.txt').read_text(), 'first line\nmy own edit\n')
        def again(_):
            (self.shared / 'note.txt').write_text('edited once more\n')
            return True
        r = self.box(again).run('write_file', {'path': 'note.txt', 'content': 'replaced'})
        self.assertIn('changed while you were deciding', r)
        self.assertEqual((self.shared / 'note.txt').read_text(), 'edited once more\n')

        def created(_):
            (self.shared / 'new.txt').write_text('theirs')
            return True
        self.assertIn('changed while you were deciding', self.box(created).run('write_file', {'path': 'new.txt', 'content': 'mine'}))
        self.assertEqual((self.shared / 'new.txt').read_text(), 'theirs')

    def test_the_person_sees_the_whole_change(self):
        long = ''.join(f'line {i}\n' for i in range(800))           # about 7,000 letters: more than any old preview showed
        self.box().run('write_file', {'path': 'long.txt', 'content': long})
        self.assertIn(long, self.asked[-1])
        self.box().run('write_file', {'path': 'long.txt', 'content': long + 'one more\n'})
        self.assertIn('+one more', self.asked[-1])
        big = 'x' * (tools.MOST_REVIEW + 1)
        n = len(self.asked)
        r = self.box().run('edit_file', {'path': 'long.txt', 'old_text': 'line 5\n', 'new_text': big})
        self.assertIn('too big to show', r)
        self.assertEqual(len(self.asked), n, 'not asked about something it could not show in full')
        r = self.box().run('edit_file', {'path': 'long.txt', 'old_text': 'line 799\n', 'new_text': 'the end\n'})
        self.assertIn('-line 799', self.asked[-1])
        self.assertIn('+the end', self.asked[-1])

    def test_a_named_pipe_is_refused_without_waiting(self):
        """Integration room #65: opening a named pipe waited for a writer forever, in a system call Stop cannot reach."""
        pipe = self.shared / 'pipe'
        os.mkfifo(pipe)
        (self.shared / 'found.txt').write_text('needle here\n')
        out, real_stat = {}, os.stat

        def go():
            box = self.box()
            out['search'] = box.run('search_files', {'folder': '.', 'text': 'needle'})
            for tool, args in (('read_file', {}), ('write_file', {'content': 'x'}), ('edit_file', {'old_text': 'a', 'new_text': 'b'})):
                out[tool] = box.run(tool, dict(args, path='pipe'))
            with unittest.mock.patch.object(tools.os, 'stat', lambda *a, **k: real_stat(self.shared / 'found.txt')):
                try:                                  # swapped in after the first look: the open itself must not wait either
                    box._open_file(str(pipe))
                    out['swapped'] = 'opened'
                except tools.Refused as e:
                    out['swapped'] = f'REFUSED: {e}'
        t = threading.Thread(target=go, daemon=True)
        t.start()
        t.join(10)
        if t.is_alive():
            try:
                os.close(os.open(pipe, os.O_WRONLY | os.O_NONBLOCK))     # let the stuck open go so the run can end
            except OSError:
                pass
            self.fail('a tool waited on the named pipe')
        self.assertIn('found.txt:1: needle here', out['search'])
        for k in ('read_file', 'write_file', 'edit_file', 'swapped'):
            self.assertTrue(out[k].startswith('REFUSED'), (k, out[k]))

    def test_one_very_long_line_is_not_read_whole(self):
        """#65: a file with no line breaks was taken into memory whole before any limit applied."""
        import tracemalloc
        with open(self.shared / 'blob.txt', 'w') as fh:
            for _ in range(15):
                fh.write('a' * 1_000_000)
            fh.write(' needle\nsecond line\n')
        box = self.box()
        tracemalloc.start()
        try:
            r = box.run('read_file', {'path': 'blob.txt'})
            s = box.run('search_files', {'folder': '.', 'text': 'second'})
            peak = tracemalloc.get_traced_memory()[1]
        finally:
            tracemalloc.stop()
        self.assertLess(peak, 5_000_000, f'took {peak:,} bytes')
        self.assertIn('line 1 goes on', r)
        self.assertIn('read on with start_line=2', r)
        self.assertLess(len(r), tools.MOST_READ + 300)
        self.assertIn('blob.txt:2: second line', s)
        self.assertEqual(box.run('read_file', {'path': 'blob.txt', 'start_line': '2'}), 'second line')
        with unittest.mock.patch.object(tools, 'MOST_SEARCHED', 1_000_000):
            self.assertEqual(box.run('search_files', {'folder': '.', 'text': 'second'}), 'nothing found\n(1 files over 1 MB were not searched)')


class TheBridge(Base):
    def test_json_lines_like_the_window_expects(self):
        self.connect_ollama()
        p = subprocess.Popen([sys.executable, '-B', '-m', 'stinger_runtime.bridge', '--url', f'ws://127.0.0.1:{self.port}/ws', '--cid', 'd' * 32, '--root', self.root],
                             cwd=ROOT, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        out = []
        threading.Thread(target=lambda: [out.append(json.loads(line)) for line in p.stdout], daemon=True).start()
        self.until(lambda: any(e['type'] == 'connected' for e in out), what='the bridge connected')
        self.assertTrue(any(e['type'] == 'stinger_event' and e['event']['type'] == 'chats' for e in out))
        for cmd in ({'type': 'think', 'on': True}, {'type': 'stop'}, {'type': 'send', 'text': 'x', 'files': ['abc']}, {'type': 'open', 'id': 'nope'}):
            p.stdin.write(json.dumps(cmd) + '\n')
        p.stdin.write(json.dumps({'type': 'send', 'text': 'via the bridge'}) + '\n')
        p.stdin.flush()
        self.until(lambda: any(e['type'] == 'stinger_event' and e['event']['type'] == 'reply_live' and e['event']['state'] == 'kept' for e in out), what='an answer came through')
        rejected = [e['reason'] for e in out if e['type'] == 'command_rejected']
        self.assertEqual(rejected, ['not available in this version', 'no owned turn to stop', 'attaching files is not available in this version', 'unknown chat'])
        p.stdin.close()
        p.wait(10)
        self.assertEqual(out[-1]['type'], 'disconnected')

    def test_send_takes_the_contract_command_id(self):
        """#109 R7: the bridge allowed cmd_id on send, where the contract's field is cid_cmd."""
        from stinger_runtime import bridge
        b = bridge.Bridge('ws://127.0.0.1:1/ws', 'f' * 32)
        b.sock, b.ready = object(), True
        self.assertEqual(b.check({'type': 'send', 'text': 'hi', 'cid_cmd': 'c' * 16})['cid_cmd'], 'c' * 16)
        b.pending_send = False
        with self.assertRaises(ValueError):
            b.check({'type': 'send', 'text': 'hi', 'cmd_id': 'c' * 16})

    def test_no_runtime(self):
        r = subprocess.run([sys.executable, '-B', '-m', 'stinger_runtime.bridge', '--url', f'ws://127.0.0.1:{free_port()}/ws', '--cid', 'e' * 32],
                           cwd=ROOT, input='', capture_output=True, text=True, timeout=20)
        self.assertEqual(json.loads(r.stdout.splitlines()[-1]), {'type': 'transport_error', 'error_class': 'ConnectionRefusedError'})



class Silent:
    """A model server that takes the question and then says nothing, not even its response headers (as while it loads a model)."""

    def __init__(self):
        self.listener = socket.create_server(('127.0.0.1', 0))
        self.url = f'http://127.0.0.1:{self.listener.getsockname()[1]}'
        self.asked, self.release, self.accepted = threading.Event(), threading.Event(), 0
        threading.Thread(target=self._serve, daemon=True).start()

    def _serve(self):
        while True:
            try:
                c, _ = self.listener.accept()
            except OSError:
                return
            self.accepted += 1
            with c:
                c.settimeout(5)
                try:
                    c.recv(65536)
                except OSError:
                    pass
                self.asked.set()
                self.release.wait(30)

    def close(self):
        self.release.set()
        self.listener.close()


class Replies:
    """A tiny server that answers every request with one fixed raw reply, or (raw None) with nothing for a while."""

    def __init__(self, raw):
        self.listener = socket.create_server(('127.0.0.1', 0))
        self.url = f'http://127.0.0.1:{self.listener.getsockname()[1]}'
        self.raw = raw
        threading.Thread(target=self._serve, daemon=True).start()

    def _serve(self):
        while True:
            try:
                c, _ = self.listener.accept()
            except OSError:
                return
            with c:
                c.settimeout(5)
                try:
                    c.recv(65536)
                    if self.raw is None:
                        time.sleep(3)
                    else:
                        c.sendall(self.raw)
                except OSError:
                    pass

    def close(self):
        self.listener.close()


class PlainServerWords(unittest.TestCase):
    """Integration room #289: what a person reads when a model server address is wrong. Plain words, never a Python name."""

    def words(self, kind, url, timeout=2):
        with self.assertRaises(models.ModelError) as c:
            models.server_models(kind, url, timeout=timeout)
        text = str(c.exception)
        self.assertNotRegex(text, r'Error|Exception|BadStatus|\(\w+\)', text)
        return text

    def serve(self, raw):
        r = Replies(raw)
        self.addCleanup(r.close)
        return r.url

    def free_port(self):
        with socket.socket() as s:
            s.bind(('127.0.0.1', 0))
            return s.getsockname()[1]

    def test_nothing_listening(self):
        url = f'http://127.0.0.1:{self.free_port()}'
        self.assertEqual(self.words('ollama', url), f'The model server at {url} did not answer. Is it running?')

    def test_wrong_kind_of_server(self):
        url = self.serve(b'HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n')
        self.assertEqual(self.words('ollama', url), f'The server at {url} answered, but not like an Ollama server. Check the server type.')

    def test_not_json(self):
        url = self.serve(b'HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: 5\r\nConnection: close\r\n\r\nhello')
        self.assertIn('answered, but not like an OpenAI-compatible server', self.words('openai', url))

    def test_not_http_at_all(self):
        url = self.serve(b'SSH-2.0-OpenSSH_9.9\r\n')
        self.assertIn('answered, but not like an OpenAI-compatible server', self.words('openai', url))

    def test_too_slow(self):
        url = self.serve(None)
        self.assertEqual(self.words('openai', url, timeout=0.5), f'The model server at {url} did not answer in time.')

    def test_chat_to_a_server_that_stopped(self):
        st = models.Stream('openai', f'http://127.0.0.1:{self.free_port()}', 'm', [{'role': 'user', 'content': 'hi'}], 2048)
        with self.assertRaises(models.ModelError) as c:
            st.open()
        self.assertEqual(str(c.exception), 'The model server did not answer. Is it running?')


class StopEarly(Base):
    """Integration room #266: Stop before the model server has begun its answer, and Stop while a folder model loads."""

    def test_stop_before_the_model_server_answers(self):
        silent = Silent()
        self.addCleanup(silent.close)
        self.rt.settings.update(connection={'kind': 'openai', 'url': silent.url}, model='quiet')
        s, ev = self.window()
        n = len(ev)
        s.send(json.dumps({'type': 'send', 'text': 'hello?', 'cid_cmd': uuid.uuid4().hex}))
        self.assertTrue(silent.asked.wait(10), 'the question reached the model server')
        cur = next(e for e in reversed(ev) if e['type'] == 'chats')['current']
        t0 = time.time()
        self.assertEqual(self.cmd(s, ev, type='stop', chat_id=cur)['type'], 'command_accepted')
        self.until(lambda: any(e['type'] == 'busy' and not e['on'] for e in ev[n:]), 2, 'Stop ended it before any header came')
        self.assertLess(time.time() - t0, 2)
        self.assertIn('Stopped before any answer was written.', [e.get('text') for e in ev[n:] if e['type'] == 'notify'])
        self.assertIsNone(self.answer(ev[n:]), 'nothing is kept as an answer')

    def test_a_stop_before_sending_sends_nothing(self):
        silent = Silent()
        self.addCleanup(silent.close)
        st = models.Stream('openai', silent.url, 'quiet', [{'role': 'user', 'content': 'hi'}], 4096)
        st.stop()
        with self.assertRaises(models.ModelError) as e:
            st.open()
        self.assertEqual(str(e.exception), 'stopped')
        time.sleep(0.3)
        self.assertEqual(silent.accepted, 0, 'not even a connection was made')

    def test_stop_while_a_folder_model_loads(self):
        lib = pathlib.Path(self.root, 'lib3')
        lib.mkdir()
        gguf.write(str(lib / 'Slow-Q4_0.gguf'), {'general.architecture': 'llama'})
        fake = pathlib.Path(self.root, 'llama-server')
        fake.write_text(FAKE_LLAMA.replace('PYTHON', sys.executable))
        fake.chmod(0o755)
        pathlib.Path(str(fake) + '.never').write_text('')
        self.rt.settings.update(llama_server=str(fake))
        self.assertEqual(self.http('POST', '/stinger/model-folders', {'path': str(lib)})[0], 200)
        self.rt.settings.update(model='slow:q4_0')
        s, ev = self.window()
        n = len(ev)
        s.send(json.dumps({'type': 'send', 'text': 'hello?', 'cid_cmd': uuid.uuid4().hex}))
        self.until(lambda: pathlib.Path(str(fake) + '.starts').exists(), what='llama-server started loading')
        proc = self.rt.runner.proc
        cur = next(e for e in reversed(ev) if e['type'] == 'chats')['current']
        self.assertEqual(self.cmd(s, ev, type='stop', chat_id=cur)['type'], 'command_accepted')
        self.until(lambda: any(e['type'] == 'busy' and not e['on'] for e in ev[n:]), 3, 'Stop ended the wait for the model')
        self.assertIn('Stopped before any answer was written.', [e.get('text') for e in ev[n:] if e['type'] == 'notify'])
        self.until(lambda: proc.poll() is not None, 12, 'the half-loaded llama-server was ended')
        self.assertIsNone(self.rt.runner.proc)

class Lifetime(unittest.TestCase):
    def test_closes_by_itself_when_nothing_uses_it(self):
        root = tempfile.mkdtemp()
        port = free_port()
        p = subprocess.Popen([sys.executable, '-I', '-B', str(ROOT / 'run.py'), '--port', str(port), '--root', root, '--idle-exit', '0.03'],
                             stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        token = pathlib.Path(root, 'state', 'runtime.token')
        for _ in range(50):
            if token.exists():
                break
            time.sleep(0.1)
        self.assertTrue(token.exists())
        self.assertEqual(p.wait(15), 0, 'closed by itself after about two seconds unused')
        self.assertFalse(token.exists(), 'and took its secret with it')
        self.assertIn(b'closing', p.stderr.read())

    def test_not_while_a_window_is_open(self):
        root = tempfile.mkdtemp()
        port = free_port()
        p = subprocess.Popen([sys.executable, '-I', '-B', str(ROOT / 'run.py'), '--port', str(port), '--root', root, '--idle-exit', '0.03'],
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        token = pathlib.Path(root, 'state', 'runtime.token')
        for _ in range(50):
            if token.exists():
                break
            time.sleep(0.1)
        s = ws.connect(f'ws://127.0.0.1:{port}/ws?cid={"a" * 32}', origin=f'http://127.0.0.1:{port}', headers={'X-Stinger-Token': token.read_text()})
        time.sleep(4)
        self.assertIsNone(p.poll(), 'still there while a window is connected')
        s.close()
        self.assertEqual(p.wait(15), 0, 'closes once the window has gone')

    def test_secret_goes_before_anything_is_given_up(self):
        from stinger_runtime import __main__ as entry
        paths = config.Paths(tempfile.mkdtemp())
        paths.make()
        server.write_token(paths.token)
        order = []

        class Runtime:
            def shutdown(self):
                order.append(('answers and model stopped', paths.token.exists()))

        class Port:
            def server_close(self):
                order.append(('port given up', paths.token.exists()))
        entry.close(Runtime(), Port(), paths)
        self.assertEqual(order, [('answers and model stopped', False), ('port given up', False)],
                         'a window must not find a secret for a port that may already belong to someone else')


class Hardening(Base):
    """From the independent window review: sizes, names from outside, proxies, the secret."""
    def test_a_long_chat_is_sent_in_part(self):
        cid = self.rt.chats.new_id()
        msgs = [{'role': 'user' if i % 2 == 0 else 'assistant', 'content': f'{i} ' + 'x' * 9000} for i in range(1000)]
        self.rt.chats.save(cid, msgs)
        h = self.rt.history_msg(cid)
        size = len(json.dumps(h).encode())
        self.assertLess(size, 2_200_000)
        self.assertEqual(h['earlier'] + len(h['messages']), 1000)
        self.assertTrue(h['messages'][-1]['content'].startswith('999 '), 'the newest part')
        self.assertEqual(self.rt.history_msg(self.rt.chats.new_id())['earlier'], 0)

    def test_names_from_outside_are_plain(self):
        lib = pathlib.Path(self.root, 'lib')
        lib.mkdir()
        gguf.write(str(lib / 'evil-Q4_0.gguf'), {'general.architecture': 'llama', 'general.name': '<img src="http://192.0.2.9/x.png">Nice'})
        self.http('POST', '/stinger/model-folders', {'path': str(lib)})
        m = self.http('GET', '/model')[1]['models'][0]
        self.assertNotIn('<', m['label'])
        self.assertEqual(m['name'], 'evil:q4_0')

    def test_a_tool_name_made_up_by_the_model(self):
        global TOOL_CALL
        shared = pathlib.Path(self.root, 'shared')
        shared.mkdir()
        self.http('POST', '/stinger/tools', {'on': True, 'add': str(shared)})
        TOOL_CALL = ('<b onclick=x>steal</b>', {'<i>': '<img src=x>'})
        self.connect_ollama()
        s, ev = self.window()
        got = self.say(s, ev, 'go')
        t = next(e for e in got if e['type'] == 'tool')
        self.assertEqual(t['name'], 'unknown')
        self.assertNotIn('<', json.dumps(t['args']))
        self.assertIn('REFUSED: there is no tool', SEEN[-1][1]['messages'][-1]['content'])

    def test_tool_arguments_that_are_not_an_object(self):
        """Integration room #109 R3: arguments sent as a list ended the answer with a TypeError."""
        global TOOL_CALL
        shared = pathlib.Path(self.root, 'shared')
        shared.mkdir()
        self.http('POST', '/stinger/tools', {'on': True, 'add': str(shared)})
        TOOL_CALL = ('read_file', ['a', 'b'])
        self.connect_ollama()
        s, ev = self.window()
        got = self.say(s, ev, 'go')
        self.assertIsNotNone(self.answer(got), 'the answer still finishes')
        self.assertIn('REFUSED: missing path', SEEN[-1][1]['messages'][-1]['content'])
        self.assertEqual([tools.parse_arguments(v) for v in ([1], 3, None, '[1]', '{"path": "x"}')], [{}, {}, {}, {}, {'path': 'x'}])

    def test_a_model_file_with_arrays_nested_deep(self):
        """#109 R1: a header nesting arrays ~1000 deep raised RecursionError; /model answered 500 and hid the good models too."""
        import struct
        lib = pathlib.Path(self.root, 'lib')
        lib.mkdir()
        gguf.write(str(lib / 'Good-Q4_0.gguf'), {'general.architecture': 'llama'})
        key = b'x.nested'
        bad = b'GGUF' + struct.pack('<IQQ', 3, 0, 1) + struct.pack('<Q', len(key)) + key + struct.pack('<I', 9)
        (lib / 'Deep-Q4_0.gguf').write_bytes(bad + struct.pack('<IQ', 9, 1) * 3000 + struct.pack('<IQ', 0, 0))
        with self.assertRaises(gguf.NotGGUF):
            gguf.read(str(lib / 'Deep-Q4_0.gguf'))
        self.assertEqual(self.http('POST', '/stinger/model-folders', {'path': str(lib)})[0], 200)
        code, m = self.http('GET', '/model')
        self.assertEqual((code, [x['name'] for x in m['models']]), (200, ['good:q4_0']))
        shallow = lib / 'Shallow-Q4_0.gguf'
        shallow.write_bytes(bad + struct.pack('<IQ', 9, 1) * 3 + struct.pack('<IQ', 0, 0))
        self.assertEqual(gguf.read(str(shallow))['version'], 3, 'two or three levels, as real files have, still read')

    def test_a_negative_or_odd_content_length_is_refused_at_once(self):
        """#109 R2: Content-Length -1 made the runtime read until the sender closed."""
        for stated in ('-1', '+5', '1e3', '0x10'):
            with socket.create_connection(('127.0.0.1', self.port), timeout=5) as c:
                c.sendall((f'POST /stinger/instructions HTTP/1.1\r\nHost: 127.0.0.1:{self.port}\r\nOrigin: {self.base}\r\n'
                           f'X-Stinger-Token: {self.token}\r\nContent-Type: application/json\r\nContent-Length: {stated}\r\n\r\n{{}}').encode())
                self.assertTrue(c.recv(4096).startswith(b'HTTP/1.1 400'), stated)

    def test_the_model_list_does_not_follow_a_redirect(self):
        """#109 R5: the model list followed a 3xx from the chosen server; the chat connection never did."""
        hits = []

        class Elsewhere(http.server.BaseHTTPRequestHandler):
            def log_message(self, *a):
                pass

            def do_GET(self):
                hits.append(self.path)
                self.send_response(200)
                self.end_headers()
                self.wfile.write(b'{"models": [{"name": "elsewhere:1b"}]}')

        other = Threaded(('127.0.0.1', 0), Elsewhere)
        threading.Thread(target=other.serve_forever, daemon=True).start()

        class Mover(http.server.BaseHTTPRequestHandler):
            def log_message(self, *a):
                pass

            def do_GET(self):
                self.send_response(302)
                self.send_header('Location', f'http://127.0.0.1:{other.server_address[1]}{self.path}')
                self.send_header('Content-Length', '0')
                self.end_headers()
            do_POST = do_GET
        mover = Threaded(('127.0.0.1', 0), Mover)
        threading.Thread(target=mover.serve_forever, daemon=True).start()
        try:
            self.http('POST', '/stinger/connection', {'kind': 'ollama', 'url': f'http://127.0.0.1:{mover.server_address[1]}'})
            names = [m['name'] for m in self.http('GET', '/model')[1].get('models', [])]
            self.assertNotIn('elsewhere:1b', names)
            self.assertEqual(hits, [], 'nothing was sent to where the redirect pointed')
        finally:
            for srv in (other, mover):
                srv.shutdown()
                srv.server_close()

    def test_routes_only_under_the_stinger_name(self):
        """The owner's rule (12 Dec): the public version names Hive, Stinger and Swarm. The window routes exist only under /stinger/."""
        for route in ('catalog', 'connection', 'instructions', 'joker', 'llama-server', 'model-folders', 'servers', 'tools'):
            self.assertNotEqual(self.http('GET', '/stinger/' + route)[0], 404, route)
            for other in ('/', '/api/', '/assistant/'):
                self.assertEqual(self.http('GET', other + route)[0], 404, other + route)

    def test_no_proxy_from_the_environment(self):
        with unittest.mock.patch.dict(os.environ, {'http_proxy': 'http://127.0.0.1:9', 'HTTP_PROXY': 'http://127.0.0.1:9', 'no_proxy': '', 'NO_PROXY': ''}):
            self.assertEqual(self.http('POST', '/stinger/connection', {'kind': 'ollama', 'url': self.model_url})[0], 200)

    def test_a_window_dropping_its_connection_is_not_logged_as_an_error(self):
        """Integration room #88: a peer reset printed a traceback from the HTTP server's thread."""
        import contextlib
        import io
        import struct
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            for _ in range(5):
                s = socket.create_connection(('127.0.0.1', self.port))
                s.sendall(b'GET /health HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n')
                s.recv(4096)
                s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack('ii', 1, 0))      # close with a reset, as a killed window does
                s.close()
            time.sleep(0.5)
        self.assertNotIn('Traceback', err.getvalue())
        self.assertEqual(self.http('GET', '/health')[0], 200)

    def test_no_secret_left_when_the_port_is_taken(self):
        root = tempfile.mkdtemp()
        state = pathlib.Path(root, 'state')
        state.mkdir(parents=True)
        (state / 'runtime.token').write_text('old secret')
        r = subprocess.run([sys.executable, '-I', '-B', str(ROOT / 'run.py'), '--port', str(self.port), '--root', root],
                           capture_output=True, text=True, timeout=20)
        self.assertEqual(r.returncode, 1)
        self.assertIn('cannot listen', r.stderr)
        self.assertFalse((state / 'runtime.token').exists(), 'an old secret is not left for whoever holds the port')


    def test_state_folder_and_lock_made_private_even_if_they_were_not(self):
        """The window takes the secret only from a 0700 state folder with a 0600 lock; one made earlier with other rights is fixed."""
        root = tempfile.mkdtemp()
        state = pathlib.Path(root, 'state')
        state.mkdir(mode=0o755)
        (state / 'runtime.lock').write_text('')
        (state / 'runtime.lock').chmod(0o644)
        state.chmod(0o755)
        subprocess.run([sys.executable, '-I', '-B', str(ROOT / 'run.py'), '--port', str(self.port), '--root', root],
                       capture_output=True, text=True, timeout=20)
        self.assertEqual((oct(state.stat().st_mode & 0o777), oct((state / 'runtime.lock').stat().st_mode & 0o777)), ('0o700', '0o600'))


class WebSocketFrames(unittest.TestCase):
    def test_masking_sizes_and_ping(self):
        a, b = socket.socketpair()
        srv, cli = ws.Socket(a), ws.Socket(b, client=True)
        for n in (0, 5, 125, 126, 65535, 65536, 300000):
            text = 'é' * n
            t = threading.Thread(target=cli.send, args=(text,))     # bigger than the socket buffer: send while the other side reads
            t.start()
            self.assertEqual(srv.recv(), text)
            t.join()
            t = threading.Thread(target=srv.send, args=(text,))
            t.start()
            self.assertEqual(cli.recv(), text)
            t.join()
        cli._send(0x9, b'hi')
        srv.send('after ping')
        self.assertEqual(cli.recv(), 'after ping')
        b.sendall(bytes([0x81, 0x05]) + b'hello')           # an unmasked frame from a client is refused
        with self.assertRaises(ws.Closed):
            srv.recv()



if __name__ == '__main__':
    unittest.main()
