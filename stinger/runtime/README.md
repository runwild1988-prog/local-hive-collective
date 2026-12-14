# Stinger runtime

Keeps the conversations of the Stinger window on this computer and has them answered by the person's own model.
Python 3 standard library only.

    python3 -I run.py [--port 47950] [--root FOLDER]        (or python3 -m stinger_runtime from this folder)

- Listens on 127.0.0.1 only (default port 47950, or `STINGER_PORT`). One per person (a lock in the state folder). Every call needs
  the secret in `runtime.token` (state folder, new at each start, readable only by the person) as `X-Stinger-Token`.
- Settings in `~/.config/stinger`, conversations in `~/.local/share/stinger`, the lock in `~/.local/state/stinger`
  (the XDG folders when set). A fresh start has no model, server, instructions or conversations.
- The model: the folder their GGUF model files are in, run with `llama-server` from llama.cpp (found on PATH, offered from the
  usual places where llama.cpp is built or unpacked, or the program they pick with Find llama-server…), or a model server they already run (OpenAI-compatible such as llama-server, LM Studio or
  vLLM, or Ollama). No particular model program is required. Model files are only read.
- What the model is sent: the conversation, and the person's own instructions if they wrote some. Nothing else is added.
- Tools (off until the person switches them on): list, read and search files in the folders they share; write and change files
  there only after they say yes in the window. Offered only to models that can use tools. Only plain files are read (named pipes,
  devices and sockets are refused), a long line is read only up to a limit, and search skips files over 20 MB.
- Nothing goes anywhere but the model server the person chose (said plainly when it is on another computer). Looking for servers on
  this computer happens only when asked.

The window connects to `ws://127.0.0.1:47950/ws?cid=<id>`; the protocol is in `docs/protocol.md`.
`python3 -m stinger_runtime.bridge` speaks the same thing as JSON lines on stdin/stdout, for tests and scripts.

Not in this version (the runtime says so in its capabilities): pictures and video, voices and reading aloud, web search,
background jobs, private chats, attachments.
