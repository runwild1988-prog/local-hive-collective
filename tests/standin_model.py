#!/usr/bin/python3 -I
"""A stand-in for a model server on this computer, for release checks. It answers like one and writes down
every request it is sent, so a check can prove what the app adds to a person's words: nothing.

    standin_model.py --record FILE [--port N] [--name MODEL]

Speaks the two dialects local servers use: OpenAI's (/v1/models, /v1/chat/completions, as llama-server and
LM Studio do) and Ollama's (/api/tags, /api/chat). It prints one JSON line with its port when it is ready.
No model, no network beyond 127.0.0.1, nothing but the Python standard library.
"""
import argparse
import json
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

LOCK = threading.Lock()
SLOW = "answer slowly"   # a message with these words gets sixty words, ten a second


def answer_for(messages):
    """What the stand-in says back: fixed, short, and tied to the last thing the person said."""
    said = [m.get("content") for m in messages if isinstance(m, dict) and m.get("role") == "user"]
    last = said[-1] if said else ""
    if isinstance(last, list):  # OpenAI's parts form
        last = " ".join(p.get("text", "") for p in last if isinstance(p, dict))
    if SLOW in str(last):  # a long answer that takes seconds, so a check can stop it half-way
        return " ".join(f"word{n}" for n in range(1, 61))
    return f"Stand-in answer {len(said)}: {str(last)[:80]}"


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    record = None
    model = "standin"

    def log_message(self, *_):
        pass

    def note(self, body):
        line = json.dumps({"time": time.time(), "method": self.command, "path": self.path, "from": self.client_address[0],
                           "agent": self.headers.get("User-Agent", ""), "body": body})
        with LOCK, open(self.record, "a") as out:
            out.write(line + "\n")

    def send_json(self, value, status=200):
        data = json.dumps(value).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def stream(self, kind, lines, pace=0.0):
        self.send_response(200)
        self.send_header("Content-Type", kind)
        self.send_header("Connection", "close")
        self.end_headers()
        self.close_connection = True
        try:
            for count, line in enumerate(lines):
                self.wfile.write(line.encode())
                self.wfile.flush()
                if pace:
                    time.sleep(pace)
        except OSError:
            # The app hung up before the answer was finished: written down, so a check can see Stop reached the model.
            self.command = "HUNG-UP"
            self.note({"after_lines": count})

    def do_GET(self):
        self.note(None)
        path = self.path.split("?")[0]
        if path in ("/health", "/"):
            self.send_json({"status": "ok"})
        elif path == "/v1/models":
            self.send_json({"object": "list", "data": [{"id": self.model, "object": "model", "owned_by": "standin"}]})
        elif path == "/api/tags":
            self.send_json({"models": [{"name": self.model, "model": self.model, "size": 0, "details": {"family": "standin"}}]})
        elif path == "/api/version":
            self.send_json({"version": "0.0.0-standin"})
        elif path == "/props":
            self.send_json({"model_alias": self.model, "total_slots": 1})
        else:
            self.send_json({"error": "not found"}, 404)

    def do_POST(self):
        size = int(self.headers.get("Content-Length") or 0)
        raw = self.rfile.read(size) if size else b""
        try:
            body = json.loads(raw or b"{}")
        except ValueError:
            body = {"unreadable": raw.decode("utf-8", "replace")[:2000]}
        self.note(body)
        path = self.path.split("?")[0]
        messages = body.get("messages") if isinstance(body, dict) else None
        text = answer_for(messages or [])
        words = [w + " " for w in text.split(" ")]
        pace = 0.1 if len(words) == 60 else 0.0
        if path == "/v1/chat/completions":
            if body.get("stream"):
                chunk = lambda delta, finish=None: "data: " + json.dumps({"id": "standin", "object": "chat.completion.chunk", "model": self.model,
                    "choices": [{"index": 0, "delta": delta, "finish_reason": finish}]}) + "\n\n"
                self.stream("text/event-stream", [chunk({"role": "assistant", "content": ""})] + [chunk({"content": w}) for w in words]
                            + [chunk({}, "stop"), "data: [DONE]\n\n"], pace)
            else:
                self.send_json({"id": "standin", "object": "chat.completion", "model": self.model,
                                "choices": [{"index": 0, "message": {"role": "assistant", "content": text}, "finish_reason": "stop"}],
                                "usage": {"prompt_tokens": 1, "completion_tokens": len(words), "total_tokens": 1 + len(words)}})
        elif path == "/api/chat":
            if body.get("stream", True):
                part = lambda content, done: json.dumps({"model": self.model, "message": {"role": "assistant", "content": content}, "done": done}) + "\n"
                self.stream("application/x-ndjson", [part(w, False) for w in words] + [part("", True)], pace)
            else:
                self.send_json({"model": self.model, "message": {"role": "assistant", "content": text}, "done": True})
        elif path in ("/api/show", "/api/ps"):
            self.send_json({"models": [], "details": {"family": "standin"}, "capabilities": ["completion"]})
        else:
            # Anything else a client tries (a raw completion, a tokenizer call) is written down and refused,
            # so a check sees it instead of it passing unnoticed.
            self.send_json({"error": "the stand-in only chats"}, 404)


def requests(record):
    """Every request written down so far."""
    path = Path(record)
    return [json.loads(line) for line in path.read_text().splitlines() if line.strip()] if path.exists() else []


def added_words(record, said, tools_on=False):
    """What reached the model besides the person's own words. `said` is the list of messages the person typed, in order.

    Returns a list of plain findings; empty means the app passed the words on and added nothing. With `tools_on`,
    tool descriptions (the `tools` field) and tool results are how an app offers and uses its tools and are not
    counted. Without it they are findings like any other text: tools the person did not switch on must not be
    offered to their model. Everything else that can carry text to a model is always counted.
    """
    found, chats = [], [r for r in requests(record) if r["method"] == "POST"]
    if not [r for r in chats if isinstance(r["body"], dict) and r["body"].get("messages")]:
        found.append("no chat request reached the model server")
    for r in chats:
        body, where = r["body"], r["path"]
        if not isinstance(body, dict):
            found.append(f"{where}: a request that is not a JSON object")
            continue
        if "messages" not in body:
            found.append(f"{where}: a request without messages ({', '.join(sorted(body))[:80]})")
            continue
        for key in ("system", "prompt", "template", "suffix", "context", "raw"):
            if body.get(key):
                found.append(f"{where}: extra text in '{key}': {str(body[key])[:80]}")
        if not tools_on:
            for key in ("tools", "functions", "tool_choice", "function_call"):
                if body.get(key):
                    found.append(f"{where}: '{key}' offered although tools are off: {json.dumps(body[key])[:80]}")
        typed, replies = [], []
        for message in body["messages"]:
            role, content = message.get("role"), message.get("content")
            if isinstance(content, list):
                content = " ".join(p.get("text", "") for p in content if isinstance(p, dict))
            if role == "user":
                typed.append(content)
            elif role == "assistant":
                replies.append(content)
            elif role != "tool" or not tools_on:
                found.append(f"{where}: a '{role}' message the person did not write: {str(content)[:80]}")
        if typed != list(said[:len(typed)]):
            changed = next((t for t, s in zip(typed, said) if t != s), typed[-1] if typed else "")
            found.append(f"{where}: the person's words were changed or added to: {str(changed)[:80]}")
        for number, reply in enumerate(replies, 1):
            if reply != answer_for([{"role": "user", "content": s} for s in said[:number]]):
                found.append(f"{where}: an earlier answer was changed before it was sent back: {str(reply)[:80]}")
    return found


def serve(record, port=0, name="standin"):
    """Start the stand-in in this process; returns (server, port). Stop it with server.shutdown()."""
    handler = type("StandIn", (Handler,), {"record": str(record), "model": name})
    server = ThreadingHTTPServer(("127.0.0.1", port), handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server, server.server_address[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--record", required=True)
    parser.add_argument("--port", type=int, default=0)
    parser.add_argument("--name", default="standin")
    options = parser.parse_args()
    server, port = serve(options.record, options.port, options.name)
    print(json.dumps({"ready": True, "port": port, "openai": f"http://127.0.0.1:{port}/v1", "ollama": f"http://127.0.0.1:{port}"}), flush=True)
    try:
        threading.Event().wait()
    except KeyboardInterrupt:
        server.shutdown()


if __name__ == "__main__":
    sys.exit(main())
