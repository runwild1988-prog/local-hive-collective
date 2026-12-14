# What the Stinger window and the runtime say to each other

The window's side is described in the window's `docs/integration-contract.md`; this is the runtime's side of the same thing.

## The token
At each start the runtime writes a new random secret to `runtime.token` in its state folder (`$XDG_STATE_HOME/stinger/`, or
`<root>/state/` with `--root`), readable only by the person; it is removed when the runtime stops. Every HTTP request and the WebSocket
upgrade must carry it as `X-Stinger-Token`; without it the answer is 403. Only `GET /health` (it says nothing but "running") is open.
This keeps other people's programs on a shared computer away from the port. A window can first make sure the program on the port is the
person's own runtime, before it sends the token or anything typed: `GET /health?nonce=<32-128 hex>` answers `proof` =
hex(HMAC-SHA256(key = token, message = "stinger-runtime-proof:" + nonce)); another program cannot compute it without the secret. An `Origin`, if sent, must be the runtime's own
(`http://127.0.0.1:<port>`); another page on this computer is refused.

## WebSocket `ws://127.0.0.1:47950/ws?cid=<16-40 lowercase letters/digits>`
One JSON object per text message (up to 16 MiB).

First snapshot, in this order: `chats`, `history`, `busy`, `nightshift` (the end marker; no job is implied). Then `context`, and
`reply_live` (`writing`) if the chat is being answered.

- `chats` {current, items: [{id, title, updated, model, turns}], busy, model, project: "", projects: [], private: false, think: false, auto: false}
- `history` {id, title, messages: [{role: user|assistant, content}], earlier}: replaces what the window shows for that chat. Only the
  newest part is sent (at most 400 messages and about 2 MB); `earlier` counts the older messages left out (they are kept)
- `busy` {on, elapsed}: for the chat the window has open
- `reply_live` {state: writing|kept|dropped, text}: `kept` is how every answer ends (once, with `seconds`, `stopped`); `dropped` clears
- `context` {pct, tokens, limit}, `notify` {text}, `thought_live` {text}
- Names that come from outside (a model file's own name, a server's model ids, a tool name the model made up) are sent as plain text:
  no `<`, `>`, `&` or quotes; a server model id with any of them is not offered. The window must still show every text as plain text
- `command_accepted` {cid_cmd} and `command_rejected` {reason, cid_cmd}: only to the window that sent the command

- `tool` {name, args}: a tool is being used; `approval` {id, summary, text}: the person is asked (any window on the chat may answer);
  `approval_resolved` {id, ok}

Commands: `send` {text, chat_id?}, `stop` {chat_id?}, `new` {private: false}, `open` {id}, `rename` {id, title}, `delete` {id}, `approve` {id, ok}, each
with an optional `cid_cmd` (8-64 characters; the same one again is ignored). A send is refused before anything starts when no model is
ready, the chat is already being answered, or `chat_id` is not the chat this window has open. One answer at a time per chat; every
window that has the chat open sees it live and may stop it; another chat's late answer never reaches a window that moved on.
Reconnecting with the same cid returns to the same chat and sends nothing again.

## HTTP on the same port
JSON; errors are `{ok: false, message}`.

- `GET /model` {current, busy, switching, models: [{name, label, loaded, usual, problem, source: server|folder}]};
  `POST /model` {model} -> {ok, message, current} (a folder model is started first; 404 unknown, 409 could not start)
- `GET/POST/DELETE /stinger/model-folders` ({path}) -> {ok, folders: [{path, here, problems, models}], llama_server: bool,
  llama_server_path, llama_server_chosen, llama_server_problem}
- `GET/POST /stinger/llama-server` ({path}) -> {ok, found, path, chosen, problem}: the llama-server that runs folder models.
  POST checks the file first (a full path to a program this account can run, whose `--help` lists `--model` and `--port`) and
  keeps it; `{path: ""}` forgets it. `path` is the program that will be used (the picked one, else the one on PATH, else "");
  `chosen` is true when that is the picked one; `problem` says when a picked program is no longer there.
  GET also returns `suggestions` (up to 5 full paths, best first; only while none is found) and `suggested_path` (the first,
  or ""): runnable files named llama-server in the usual places (llama* folders beside the linked model folders, in the home
  folder and its src/code/git/projects/Downloads/opt folders, in /opt and on other drives under /mnt, /media and
  /run/media/USER; /usr/local/bin, ~/.local/bin, ~/bin). Only names are looked at, within 2 seconds; nothing is run or
  picked until the person picks one, which then gets the POST check
- `GET/POST /stinger/connection` ({kind: ollama|openai|null, url}) -> {ok, connection, model, context, leaves_this_computer, warning?};
  the server must answer first. When it is on another computer, `leaves_this_computer` is true and `warning` says where messages go:
  the window shows it
- `GET /stinger/servers` -> {ok, servers: [{kind, url, models}]}: looks at loopback ports 11434, 1234, 8080 and 8000, only when called
- `GET/POST /stinger/instructions` ({text}) -> {ok, text}: the person's own instructions, sent as written
- `GET/POST /stinger/tools` ({on?, add?: folder, remove?: folder}) -> {ok, on, folders, tools}: tools are off until switched on, and work
  only inside the shared folders; writing and changing files asks first (`approval`). Offered only to models that can use tools
  (Ollama says so in /api/show; a linked model's chat template mentions tools; an OpenAI-compatible server is taken at its word).
  With tools on, the model is also sent the tool descriptions, and nothing else.
- `GET /stinger/catalog` -> {copy: "stinger", name, version, model: {...}, tools: [], skills: [], capabilities: {...}, unavailable: {...}}
- `GET/POST /stinger/joker` ({on, cid}) -> {ok, on, personality: false, tools: []}: never changes what the model is sent
- `GET /health` -> {ok, version}
