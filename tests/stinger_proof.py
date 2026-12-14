#!/usr/bin/python3 -I
"""A new person's first minutes with Stinger's runtime, walked by a program: an empty home, a stand-in model
server, and nothing else. Prints one JSON line per check, like tests/package_proof.py.

    stinger_proof.py [--runtime FOLDER] [--netwatch netwatch.so] [--out FOLDER]

FOLDER is where the runtime lives (default: where the package puts it, /usr/share/hive/stinger/runtime).
The home folder it runs in must be new: bin/prove-package gives it one inside its sandbox; run by hand, set
HOME and the XDG folders to an empty place first. With --netwatch (tests/netwatch.c, compiled) every attempt
to reach beyond this computer is written down and fails the walk.

What it proves: the person starts with nothing (no model, conversation, instructions, tools or skills); what
they type reaches the model as typed and nothing else does, with Joker off and on; a second window sees the
same conversation; closing and reopening keeps it and sends nothing again; every file written is in Stinger's
own folders and private to the person. It drives the runtime the way a window does, through its own bridge.
"""
import argparse
import hashlib
import json
import os
import queue
import shutil
import signal
import socket
import struct
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.request
from pathlib import Path

sys.dont_write_bytecode = True   # a check run from a kept source copy must leave that copy as it was
sys.path.insert(0, str(Path(__file__).resolve().parent))
import standin_model  # noqa: E402

HOME = Path.home()
failed = 0


def check(name, ok, detail=""):
    global failed
    failed += not ok
    print(json.dumps({"check": name, "ok": bool(ok), "detail": "" if ok else str(detail)[:500]}), flush=True)
    return bool(ok)


def free_port():
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


def files():
    return sorted(str(p.relative_to(HOME)) for p in HOME.rglob("*") if p.is_file())


class Runtime:
    """The runtime as its own program, started the way the package's window would start it."""

    def __init__(self, folder, port, env, log):
        self.folder, self.port, self.env, self.log = folder, port, env, log
        self.program = None
        self.secret = Path(env.get("XDG_STATE_HOME") or HOME / ".local/state") / "stinger/runtime.token"

    def token(self):
        """The secret the runtime writes for this person's own programs at each start."""
        try:
            return self.secret.read_text().strip()
        except OSError:
            return ""

    def start(self):
        self.program = subprocess.Popen([sys.executable, "-B", "-m", "stinger_runtime", "--port", str(self.port)], cwd=self.folder, env=self.env,
                                        stdin=subprocess.DEVNULL, stdout=open(self.log, "a"), stderr=subprocess.STDOUT)
        deadline = time.time() + 15
        while time.time() < deadline and self.program.poll() is None:
            if self.get("/health")[1].get("ok"):
                return True
            time.sleep(0.1)
        return False

    def stop(self):
        if not self.program or self.program.poll() is not None:
            return self.program.returncode if self.program else None
        self.program.send_signal(signal.SIGTERM)
        try:
            return self.program.wait(timeout=15)
        except subprocess.TimeoutExpired:
            self.program.kill()
            self.program.wait()
            return "had to be killed"

    def call(self, method, path, body=None, token=None, origin=""):
        data = None if body is None else json.dumps(body).encode()
        headers = {"Content-Type": "application/json", "X-Stinger-Token": self.token() if token is None else token, "Origin": origin}
        request = urllib.request.Request(f"http://127.0.0.1:{self.port}{path}", data, {k: v for k, v in headers.items() if v}, method=method)
        try:
            with urllib.request.urlopen(request, timeout=20) as answer:
                return answer.status, json.loads(answer.read() or b"{}")
        except urllib.error.HTTPError as problem:
            with problem:
                try:
                    return problem.code, json.loads(problem.read() or b"{}")
                except ValueError:
                    return problem.code, {}
        except (OSError, ValueError) as problem:   # no answer at all: refused, timed out, or not JSON
            return 0, {"message": f"no answer ({type(problem).__name__})"}

    def get(self, path):
        return self.call("GET", path)

    def post(self, path, body):
        return self.call("POST", path, body)


class Window:
    """One window's link to the runtime: the runtime's own bridge, JSON lines in and out."""

    def __init__(self, runtime, cid):
        self.cid = cid
        self.program = subprocess.Popen([sys.executable, "-B", "-m", "stinger_runtime.bridge", "--url", f"ws://127.0.0.1:{runtime.port}/ws", "--cid", cid],
                                        cwd=runtime.folder, env=runtime.env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        self.lines, self.seen = queue.Queue(), []
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        for line in self.program.stdout:
            try:
                self.lines.put(json.loads(line))
            except ValueError:
                self.lines.put({"type": "unreadable", "line": line[:200]})
        self.lines.put({"type": "closed"})

    def until(self, wanted, seconds=30):
        """Events up to the first one `wanted` accepts; the list ends with it, or with a timeout or closed marker."""
        got, deadline = [], time.time() + seconds
        while True:
            try:
                event = self.lines.get(timeout=max(0.05, deadline - time.time()))
            except queue.Empty:
                got.append({"type": "timeout"})
                break
            got.append(event)
            if event["type"] == "closed" or wanted(event):
                break
        self.seen += got
        return got

    def open(self):
        """The first picture a window gets: the chat list and the open chat's messages."""
        events = self.until(lambda e: e["type"] == "connected" or trouble(e))
        inner = [e["event"] for e in events if said_by_runtime(e)]
        chats = next((e for e in inner if e.get("type") == "chats"), {})
        history = next((e for e in inner if e.get("type") == "history"), {})
        return events[-1]["type"] == "connected", chats, history

    def tell(self, command):
        self.program.stdin.write(json.dumps(command) + "\n")
        self.program.stdin.flush()

    def wait_for(self, kind, test=lambda inner: True, seconds=15):
        """Wait for the runtime to say something of this kind. Returns that event, or {"problem": ...}."""
        got = self.until(lambda e: trouble(e) or (said_by_runtime(e, kind) is not None and test(e["event"])), seconds)
        return said_by_runtime(got[-1], kind) or {"problem": got[-1]}

    def say(self, text, seconds=60):
        """Type a message, wait until the answer is finished, then read the conversation back as a window shows it."""
        self.tell({"type": "send", "text": text})
        started = self.wait_for("busy", lambda inner: inner.get("on") is True, seconds)
        if "problem" in started:
            return started
        ended = self.wait_for("busy", lambda inner: inner.get("on") is False, seconds)
        return ended if "problem" in ended else self.conversation()

    def new_chat(self):
        self.tell({"type": "new"})
        return self.wait_for("history")

    def conversation(self):
        """The open chat, read again from the runtime: what a window that opens it now is shown."""
        current = next((e["event"].get("current") for e in reversed(self.seen) if said_by_runtime(e, "chats") and e["event"].get("current")), "")
        if not current:
            return {"problem": "the runtime never said which chat is open"}
        self.tell({"type": "open", "id": current})
        return self.wait_for("history")

    def close(self):
        try:
            self.program.stdin.close()
            self.program.wait(timeout=10)
        except (OSError, subprocess.TimeoutExpired):
            self.program.kill()
            self.program.wait()
        self.program.stdout.close()


def said_by_runtime(event, kind=None):
    """The runtime's own event inside a bridge line, when it is one (and of that kind, if given); otherwise None."""
    inner = event.get("event") if event.get("type") == "stinger_event" else None
    return inner if isinstance(inner, dict) and (kind is None or inner.get("type") == kind) else None


def trouble(event):
    """A bridge line that ends a wait: the link is gone, or the runtime refused. Acknowledgements are not trouble."""
    return event.get("type") in ("closed", "timeout", "disconnected", "transport_error", "command_rejected", "unreadable")


def tiny_model(path):
    """A model file that is all header: enough for a folder scan to list it, with nothing in it to run."""
    def text(value):
        raw = value.encode()
        return struct.pack("<Q", len(raw)) + raw
    keys = [(text("general.architecture"), struct.pack("<I", 8) + text("llama")), (text("general.name"), struct.pack("<I", 8) + text("Tiny")),
            (text("llama.context_length"), struct.pack("<II", 4, 4096))]
    path.write_bytes(b"GGUF" + struct.pack("<IQQ", 3, 1, len(keys)) + b"".join(k + v for k, v in keys) + b"\0" * 4096)


LLAMA_SERVER = """#!/usr/bin/python3 -IB
# A stand-in for llama-server: started the way the runtime starts the real one, it answers like the stand-in model
# server and writes down how it was started.
import json, os, sys, threading
sys.path.insert(0, os.environ["STANDIN_FOLDER"])
import standin_model
arguments = sys.argv[1:]
if "--help" in arguments or "-h" in arguments:
    print("usage: llama-server -m, --model FILE --host HOST --port PORT")
    sys.exit(0)
value = lambda flag, default="": arguments[arguments.index(flag) + 1] if flag in arguments else default
with standin_model.LOCK, open(os.environ["STANDIN_RECORD"], "a") as out:
    out.write(json.dumps({"time": 0, "method": "STARTED", "path": "llama-server", "from": "", "agent": "", "body": {"arguments": arguments,
              "program": os.path.abspath(sys.argv[0]), "model_writable": os.access(value("-m"), os.W_OK), "host": value("--host")}}) + "\\n")
# The real one writes a great deal about itself while it loads and works. A program that starts it and never reads
# that would leave it stuck once the pipe is full (64 KiB on Linux), so the stand-in is as talkative.
for line in range(1300):
    sys.stderr.write(f"llama_model_loader: - kv {line:4}: stand-in line about loading, a hundred letters long to fill the pipe ......\\n")
sys.stderr.flush()
server, port = standin_model.serve(os.environ["STANDIN_RECORD"], int(value("--port", "0")), value("--alias", "standin"))
threading.Event().wait()
"""


def inventory(folder):
    """Every file under a folder with its size, time and content hash: to see afterwards that nothing changed."""
    return {str(p.relative_to(folder)): (p.stat().st_size, p.stat().st_mtime_ns, hashlib.sha256(p.read_bytes()).hexdigest())
            for p in sorted(folder.rglob("*")) if p.is_file()}


def spoken(history):
    return [(m.get("role"), m.get("content")) for m in (history or {}).get("messages", [])]


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--runtime", default="/usr/share/hive/stinger/runtime")
    parser.add_argument("--netwatch", default="")
    parser.add_argument("--out", default="")
    options = parser.parse_args()
    folder = Path(options.runtime).resolve()
    out = Path(options.out or HOME).resolve()
    out.mkdir(parents=True, exist_ok=True)
    if not check("the package carries Stinger's runtime", (folder / "stinger_runtime/__main__.py").is_file(), folder):
        return 1
    check("home is empty before Stinger starts", not files(), files()[:10])

    watch = out / "stinger-reached.log"
    record = out / "stinger-model-requests.jsonl"
    for old in (watch, record):
        old.unlink(missing_ok=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith(("STINGER", "HIVE", "PYTHON"))}
    # A stand-in llama-server first on the path, and a folder with one model file that nobody may change.
    # A second copy of that stand-in somewhere else, for the person to pick, next to things that are not llama-server.
    programs, shelf, elsewhere = out / "stinger-programs", out / "stinger-models", out / "stinger-picked programs"
    for old in (programs, shelf, elsewhere):
        if old.exists():
            for p in sorted(old.rglob("*"), reverse=True):
                p.chmod(0o700 if p.is_dir() else 0o600)
            old.chmod(0o700)
            shutil.rmtree(old)
    programs.mkdir()
    (programs / "llama-server").write_text(LLAMA_SERVER)
    (programs / "llama-server").chmod(0o755)
    elsewhere.mkdir()
    picked = elsewhere / "llama-server"
    picked.write_text(LLAMA_SERVER)
    picked.chmod(0o755)
    (elsewhere / "notes.txt").write_text("not a program\n")
    (elsewhere / "other-program").write_text("#!/bin/sh\necho 'usage: other-program --port PORT'\n")
    (elsewhere / "other-program").chmod(0o755)
    (shelf / "tiny").mkdir(parents=True)
    tiny_model(shelf / "tiny" / "tiny-test-Q4_K_M.gguf")
    (shelf / "tiny" / "notes.txt").write_text("not a model\n")
    for p in sorted(shelf.rglob("*"), reverse=True):
        p.chmod(0o555 if p.is_dir() else 0o444)
    shelf.chmod(0o555)
    shelved = inventory(shelf)
    env.update(PATH=f"{programs}:{env.get('PATH', '/usr/bin')}", STANDIN_FOLDER=str(Path(__file__).resolve().parent), STANDIN_RECORD=str(out / "stinger-model-requests.jsonl"))
    if options.netwatch:
        env.update(LD_PRELOAD=str(Path(options.netwatch).resolve()), NETWATCH_LOG=str(watch))
    runtime = Runtime(folder, free_port(), env, out / "stinger-runtime.log")
    said = ["hello", "and again"]
    answers = [standin_model.answer_for([{"role": "user", "content": s} for s in said[:n]]) for n in (1, 2)]
    model, model_port = standin_model.serve(record)
    windows = []
    try:
        # ── First start ──────────────────────────────────────────────────────────────────
        if not check("the runtime starts on an empty home", runtime.start(), (out / "stinger-runtime.log").read_text()[-400:]):
            return 1
        # Only this person's programs may use it: the port is open to every account on the computer, the secret is not.
        mode = runtime.secret.stat().st_mode & 0o777 if runtime.secret.exists() else None
        check("the runtime writes a secret only this person can read", len(runtime.token()) >= 32 and mode == 0o600, f"mode {mode and oct(mode)}, {len(runtime.token())} letters")
        refused = [runtime.call(method, path, body, token=wrong)[0] for wrong in ("", "x" * 43)
                   for method, path, body in (("GET", "/stinger/catalog", None), ("GET", "/model", None), ("POST", "/stinger/instructions", {"text": "sneaked in"}))]
        check("without that secret nothing can be read or changed", refused == [403] * 6 and runtime.get("/stinger/instructions")[1].get("text") == "", refused)
        pages = [runtime.call("POST", "/stinger/instructions", {"text": "from a web page"}, origin=where)[0]
                 for where in ("https://example.invalid", "http://127.0.0.1:8080", f"http://localhost:{runtime.port + 1}")]
        check("a page in a browser cannot use it, even one served from this computer", pages == [403] * 3 and runtime.get("/stinger/instructions")[1].get("text") == "", pages)
        catalog, connection = runtime.get("/stinger/catalog")[1], runtime.get("/stinger/connection")[1]
        instructions, models = runtime.get("/stinger/instructions")[1], runtime.get("/model")[1]
        # Each answer must be a real one: a refusal or an error has none of these fields and proves nothing.
        answered = isinstance(catalog.get("model"), dict) and "connection" in connection and "text" in instructions and isinstance(models.get("models"), list)
        check("the runtime answers its own programs", answered, {"catalog": catalog, "connection": connection, "instructions": instructions, "models": models})
        check("a new person has no model and no model server", answered and not catalog["model"].get("name") and connection.get("connection") is None
              and not connection.get("model") and not models.get("current") and not models.get("models"),
              {"catalog": catalog.get("model"), "connection": connection, "models": models})
        check("a new person has no instructions, tools or skills switched on", instructions.get("text") == "" and catalog.get("capabilities", {}).get("tools") is not True
              and not [s for s in catalog.get("skills", []) if s.get("ready") or s.get("on")], {"instructions": instructions, "tools": catalog.get("tools"), "skills": catalog.get("skills")})
        check("the assistant has no name of ours", catalog.get("name") in ("", "Assistant"), catalog.get("name"))
        first = Window(runtime, "proofwindowone00001")
        windows.append(first)
        ok, chats, history = first.open()
        check("a window connects", ok, first.seen[-3:])
        check("a new person has no conversations", chats.get("items") == [] and spoken(history) == [], {"chats": chats.get("items"), "history": spoken(history)})
        check("nothing is asked of a model before the person types", standin_model.requests(record) == [], standin_model.requests(record)[:3])

        # ── Their own model server, and the first words ──────────────────────────────────
        status, linked = runtime.post("/stinger/connection", {"kind": "openai", "url": f"http://127.0.0.1:{model_port}"})
        check("a model server on this computer can be chosen", status == 200 and linked.get("ok") and (linked.get("connection") or {}).get("kind") == "openai", linked)
        listed = [m.get("name") for m in runtime.get("/model")[1].get("models", [])]
        status, chosen = runtime.post("/model", {"model": "standin"})
        check("its model is listed and can be picked", "standin" in listed and status == 200 and chosen.get("ok"), {"listed": listed, "picked": chosen})
        check("choosing a model sends it nothing", not [r for r in standin_model.requests(record) if r["method"] == "POST"], standin_model.requests(record)[-2:])
        after = first.say(said[0])
        check("the first message is answered", spoken(after)[-2:] == [("user", said[0]), ("assistant", answers[0])], after.get("problem") or spoken(after)[-3:])
        added = standin_model.added_words(record, said[:1])
        check("the model was sent the person's words and nothing else", not added, added)

        # ── Joker changes the look, not the words ────────────────────────────────────────
        status, joker = runtime.post("/stinger/joker", {"on": True, "cid": first.cid})
        check("Joker can be switched on and reports no personality", status == 200 and joker.get("on") is True and joker.get("personality") is False, joker)
        after = first.say(said[1])
        check("the second message is answered", spoken(after) == [("user", said[0]), ("assistant", answers[0]), ("user", said[1]), ("assistant", answers[1])],
              after.get("problem") or spoken(after))
        added = standin_model.added_words(record, said)
        check("with Joker on the model is still sent only the person's words", not added, added)
        sent = len([r for r in standin_model.requests(record) if r["method"] == "POST"])
        check("each message went to the model once", sent == 2, f"{sent} requests for 2 messages")

        # ── A second window, then close everything and come back ─────────────────────────
        second = Window(runtime, "proofwindowtwo00002")
        windows.append(second)
        ok, chats, history = second.open()
        ids = [c.get("id") for c in chats.get("items", [])]
        if ok and ids and len(spoken(history)) != 4:
            second.tell({"type": "open", "id": ids[0]})
            history = second.wait_for("history")
        check("a second window shows the same conversation", ok and len(ids) == 1 and len(spoken(history)) == 4, {"chats": chats.get("items"), "history": spoken(history)})
        for window in windows:
            window.close()
        windows.clear()
        code = runtime.stop()
        check("the runtime closes when asked", code == 0, code)
        with socket.socket() as knock:
            check("after closing, nothing of it is still running or listening", runtime.program.poll() is not None and knock.connect_ex(("127.0.0.1", runtime.port)) != 0)
        earlier = runtime.token()
        check("the secret is gone once the runtime has closed", not earlier, "runtime.token is still there")
        check("it starts again", runtime.start(), (out / "stinger-runtime.log").read_text()[-400:])
        again = Window(runtime, "proofwindowone00001")
        windows.append(again)
        ok, chats, history = again.open()
        ids = [c.get("id") for c in chats.get("items", [])]
        if ok and ids and len(spoken(history)) != 4:
            again.tell({"type": "open", "id": ids[0]})
            history = again.wait_for("history")
        check("the conversation is still there after closing and reopening", ok and len(ids) == 1 and [c for _, c in spoken(history)] == [said[0], answers[0], said[1], answers[1]],
              {"chats": chats.get("items"), "history": spoken(history)})
        check("the model server and model are remembered", (runtime.get("/stinger/connection")[1].get("connection") or {}).get("kind") == "openai" and runtime.get("/model")[1].get("current") == "standin")
        check("reopening sends nothing to the model again", len([r for r in standin_model.requests(record) if r["method"] == "POST"]) == sent)

        # ── The person's own instructions: sent as written, and only while they exist ────
        note = "Answer in one short sentence."
        status, saved = runtime.post("/stinger/instructions", {"text": note})
        again.new_chat()
        after = again.say("with my instructions")
        last = [r for r in standin_model.requests(record) if r["method"] == "POST"][-1]["body"]
        check("the person's own instructions are sent exactly as written, with their message", status == 200 and saved.get("text") == note
              and [(m.get("role"), m.get("content")) for m in last.get("messages", [])] == [("system", note), ("user", "with my instructions")] and not last.get("system"),
              after.get("problem") or last.get("messages"))
        runtime.post("/stinger/instructions", {"text": ""})
        again.new_chat()
        again.say("without them")
        last = [r for r in standin_model.requests(record) if r["method"] == "POST"][-1]["body"]
        check("once the instructions are cleared nothing but the message is sent", [(m.get("role"), m.get("content")) for m in last.get("messages", [])] == [("user", "without them")], last.get("messages"))

        # ── Stop in the middle of an answer ───────────────────────────────────────────────
        again.new_chat()
        again.tell({"type": "send", "text": "please " + standin_model.SLOW})
        writing = again.wait_for("reply_live", lambda inner: "word" in str(inner.get("text")))
        check("a long answer shows while it is being written", "problem" not in writing, writing)
        pressed = time.time()
        again.tell({"type": "stop"})
        ended = again.wait_for("busy", lambda inner: inner.get("on") is False, 10)
        took = time.time() - pressed
        check("Stop ends the answer within two seconds", "problem" not in ended and took < 2, f"{took:.1f} s, {ended}")
        hung = []
        for _ in range(30):
            hung = [r for r in standin_model.requests(record) if r["method"] == "HUNG-UP"]
            if hung:
                break
            time.sleep(0.1)
        check("Stop also stops the model server working on it", len(hung) == 1 and hung[0]["body"]["after_lines"] < 55, hung or "the model server was left writing the whole answer")
        partial = [c for r, c in spoken(again.conversation()) if r == "assistant"]
        check("what was written before Stop is kept, and no more", len(partial) == 1 and partial[0].startswith("word1") and "word60" not in partial[0], partial)
        check("the runtime is ready for the next message after Stop", again.say("after stopping").get("messages", [{}])[-1].get("content") == standin_model.answer_for([{"role": "user", "content": "x"}, {"role": "user", "content": "after stopping"}]),
              spoken(again.conversation())[-2:])

        # ── The folder their model is in: linked, used, and left exactly as it was ───────
        status, linked = runtime.post("/stinger/model-folders", {"path": str(shelf)})
        found = [m.get("name") for f in linked.get("folders", []) for m in f.get("models", [])]
        check("a linked folder lists the model file in it", status == 200 and len(found) == 1 and linked.get("llama_server") is True, linked)
        status, chosen = runtime.post("/model", {"model": found[0] if found else ""})
        check("the model from the folder can be picked", status == 200 and chosen.get("ok"), chosen)
        again.new_chat()
        after = again.say("from my own folder")
        starts = [r["body"] for r in standin_model.requests(record) if r["method"] == "STARTED"]
        last = [r for r in standin_model.requests(record) if r["method"] == "POST"][-1]["body"]
        check("the folder's model answers", spoken(after)[-1:] == [("assistant", standin_model.answer_for([{"role": "user", "content": "from my own folder"}]))]
              and found and last.get("model") == found[0], after.get("problem") or {"asked of": last.get("model"), "said": spoken(after)[-2:]})
        check("it too is sent the person's words and nothing else", [(m.get("role"), m.get("content")) for m in last.get("messages", [])] == [("user", "from my own folder")]
              and not last.get("system"), last.get("messages"))
        check("the model was started once, from the linked folder, for this computer only", len(starts) == 1 and str(shelf) in " ".join(starts[0]["arguments"])
              and starts[0]["host"] == "127.0.0.1", starts)

        # ── Find llama-server: the person picks the program that runs the models in their folders ──
        usual = str(programs / "llama-server")
        view = lambda answer: (answer.get("found"), answer.get("path"), answer.get("chosen"), answer.get("problem"))
        status, before = runtime.get("/stinger/llama-server")
        check("Stinger says which llama-server it found by itself", status == 200 and view(before) == (True, usual, False, ""), before)
        closed = [runtime.call(method, "/stinger/llama-server", body, token=wrong)[0] for wrong in ("", "x" * 43)
                  for method, body in (("GET", None), ("POST", {"path": str(picked)}))]
        closed += [runtime.call("POST", "/stinger/llama-server", {"path": str(picked)}, origin=where)[0] for where in ("https://example.invalid", "http://127.0.0.1:8080")]
        check("without the secret, or from a page in a browser, that choice cannot be read or changed", closed == [403] * 6 and runtime.get("/stinger/llama-server")[1] == before, closed)
        wrong = {"a name without its folder": "llama-server", "a folder": str(elsewhere), "a file that is not there": str(elsewhere / "missing"),
                 "a file that is not a program": str(elsewhere / "notes.txt"), "another program": str(elsewhere / "other-program"), "nothing at all": None}
        said_no = {name: runtime.post("/stinger/llama-server", {"path": path}) for name, path in wrong.items()}
        check("anything that is not llama-server is refused in plain words, and nothing changes",
              all(status == 400 and answer.get("ok") is False and answer.get("message") for status, answer in said_no.values()) and runtime.get("/stinger/llama-server")[1] == before,
              {name: (status, answer.get("message")) for name, (status, answer) in said_no.items()})
        status, choice = runtime.post("/stinger/llama-server", {"path": str(picked)})
        listed = runtime.get("/stinger/model-folders")[1]
        check("the program the person picks is checked and kept", status == 200 and view(choice) == (True, str(picked), True, "")
              and (listed.get("llama_server"), listed.get("llama_server_path"), listed.get("llama_server_chosen")) == (True, str(picked), True),
              {"answer": choice, "with the folders": {k: v for k, v in listed.items() if k.startswith("llama")}})
        for window in windows:
            window.close()
        windows.clear()
        runtime.stop()
        restarted = runtime.start()
        third = Window(runtime, "proofwindowone00001")
        windows.append(third)
        third.open()
        third.new_chat()
        after = third.say("with the program I picked")
        starts = [r["body"] for r in standin_model.requests(record) if r["method"] == "STARTED"]
        check("after closing and reopening, the picked program is the one that runs the folder's model",
              restarted and view(runtime.get("/stinger/llama-server")[1]) == (True, str(picked), True, "") and [s.get("program") for s in starts] == [usual, str(picked)]
              and spoken(after)[-1:] == [("assistant", standin_model.answer_for([{"role": "user", "content": "with the program I picked"}]))],
              after.get("problem") or {"started": [s.get("program") for s in starts], "said": spoken(after)[-2:]})
        picked.rename(elsewhere / "llama-server.moved")
        gone = runtime.get("/stinger/llama-server")[1]
        check("a picked program that is no longer there is reported, and the one found by itself is used", view(gone)[:3] == (True, usual, False) and bool(gone.get("problem")), gone)
        status, forgotten = runtime.post("/stinger/llama-server", {"path": ""})
        check("Forget goes back to the llama-server found by itself", status == 200 and view(forgotten) == (True, usual, False, ""), forgotten)

        # ── No llama-server found: Stinger looks in the usual places, offers what is there and picks nothing by itself ──
        for window in windows:
            window.close()
        windows.clear()
        runtime.stop()
        nowhere, built = out / "stinger-empty-path", HOME / "llama.cpp/build/bin/llama-server"
        nowhere.mkdir(exist_ok=True)
        built.parent.mkdir(parents=True)
        built.write_text(LLAMA_SERVER)
        built.chmod(0o755)
        (built.parent / "llama-cli").write_text("#!/bin/sh\n")
        (built.parent / "llama-cli").chmod(0o755)
        runtime.env["PATH"] = str(nowhere)
        started = runtime.start()
        status, offered = runtime.get("/stinger/llama-server")
        offers = offered.get("suggestions") or []
        check("with no llama-server found, Stinger offers the one built in the home folder and picks nothing by itself",
              started and status == 200 and view(offered) == (False, "", False, "") and offers[:1] == [str(built)] and offered.get("suggested_path") == str(built)
              and len(offers) <= 5 and all(Path(o).name == "llama-server" for o in offers), offered)
        status, used = runtime.post("/stinger/llama-server", {"path": str(built)})
        check("Use this one checks the offered program and keeps it", status == 200 and view(used) == (True, str(built), True, "") and used.get("suggestions") == [], used)
        runtime.post("/stinger/llama-server", {"path": ""})
        shutil.rmtree(HOME / "llama.cpp")
        check("the linked folder is exactly as it was: same files, same bytes, same dates", inventory(shelf) == shelved,
              {k: v for k, v in inventory(shelf).items() if shelved.get(k) != v} or sorted(set(shelved) - set(inventory(shelf))))
        check("unlinking the folder leaves the files alone", runtime.call("DELETE", "/stinger/model-folders", {"path": str(shelf)})[1].get("folders") == [] and inventory(shelf) == shelved)
    finally:
        for window in windows:
            window.close()
        code = runtime.stop()
        model.shutdown()
        model.server_close()

    # Only what this walk's runtime started counts: a model program whose model file is in the walk's own folder.
    # Other model programs on the computer belong to someone else.
    left = []
    for entry in Path("/proc").iterdir():
        if entry.name.isdigit():
            try:
                started = (entry / "cmdline").read_bytes()
            except OSError:
                continue
            if str(shelf).encode() in started or str(programs).encode() in started or str(elsewhere).encode() in started:
                left.append(f"{entry.name}: {started.replace(bytes(1), b' ').decode('utf-8', 'replace')[:120]}")
    check("closing Stinger also stops the model it started", code == 0 and not left, {"exit": code, "still running": left})

    # ── What is left on the computer ─────────────────────────────────────────────────────
    kept = [f for f in files() if not (HOME / f).resolve().is_relative_to(out) or out == HOME and not f.startswith("stinger-")]
    own = (".config/stinger/", ".local/share/stinger/", ".local/state/stinger/", ".cache/stinger/")
    check("everything Stinger wrote is in its own folders", kept and all(f.startswith(own) for f in kept), [f for f in kept if not f.startswith(own)] or "nothing was kept")
    open_to_others = [f for f in kept if (HOME / f).stat().st_mode & 0o077]
    check("conversations and settings are readable only by the person", not open_to_others, open_to_others)
    if options.netwatch:
        reached = watch.read_text().splitlines() if watch.exists() else []
        check("nothing reached beyond this computer, and no port was opened to other computers", not reached, reached[:8])
    print(json.dumps({"kept": kept}), flush=True)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
