# Public Stinger integration contract

Status: implementation in progress. This is a client contract, not release acceptance.
The public candidate must preserve chat and scoped tools. Any unavailable optional
capability must be declared by the runtime and explained in the release notes.
The current personal installation is outside this build and remains untouched.

## Build and package

Configure `-DSTINGER_RELEASE=ON -DBUILD_TESTING=OFF`. Dependencies: Qt6 Core,
Gui, Network, Qml, Quick, QuickControls2, DBus, Multimedia, WebSockets and md4c.
Public tests additionally need Qt6 Test. Legacy tests use an explicit Python interpreter.
Build with BUILD_TESTING=ON and run RELEASE-TEST with STINGER_BUILD set.
The CMake target is `stinger`, producing installed `bin/stinger`; its desktop entry is
`stinger.desktop`, application ID `stinger`, visible product name Stinger.

Embedded entry: `lib/hive/stinger/HivePanel.qml`, importing sibling
`lib/hive/stinger/LocalStinger/qmldir` and `liblocalstinger.so`. Both windows use the same
StingerBackend, message model and StingerView; there is no second conversation engine.
Use `python3 bin/release-inputs.py` for the exact sorted source inputs and hashes.
QA captures, personal docs, caches, model files, state and legacy task helpers
are excluded. The manifest does not assert privacy or licensing acceptance.

## Transport

Public build uses native QtWebSockets, not a Python subprocess. Default endpoint
is `ws://127.0.0.1:47950/ws`; explicit `STINGER_RUNTIME_URL` overrides it for
isolated fixtures. Personal endpoint overrides are not compiled into this build.
Only literal loopback ws URLs with /ws, no credentials/query/fragment are accepted.
No proxy or redirected connection. Each backend/window generates a distinct
32-hex CID and retains it for reconnect during its lifetime. Durable chats belong
to the runtime, not the CID or the host application's QSettings namespace.

Client adds `?cid=<CID>` and sends Origin `http://127.0.0.1:47950` (matching port).
Server sends plain JSON objects, maximum 8 MiB. Initial ordered snapshot:

1. `chats`: items array of `{id,title,model?}`, current string (empty is valid on
   a blank slate), busy boolean, optional projects/project and think/auto booleans.
2. `history`: id string, messages array of `{role,content}`; empty on blank slate.
3. `busy`: on boolean, authoritative running state for the selected chat.
4. `nightshift`: snapshot-complete marker, no startup job implied.

No commands before this complete snapshot. Live events: `reply_live` with
state writing/kept/dropped and text; `history` replaces the selected transcript;
`busy` changes running state; `chats` refreshes the list. A completed answer must
use one finalization path (kept OR replacement history), without duplicate appends.
`approval` uses integer id and summary; `notify` uses text. Failure must end busy
and include a visible explanation. `command_rejected` is a top-level object
with reason and the rejected cid_cmd; it is not an ordinary notification and
restores a rejected draft. Each accepted send must emit command_accepted with
the same cid_cmd to its sender before broadcasting busy/history. Peer busy
events cannot acknowledge a competing send from another window.

Commands retain existing shape: send {text}, new {private:false}, open {id},
rename {id,title}, delete {id}, stop {}, approve {id,ok}. Mutations add `cid_cmd`
(random UUID per action; no automatic replay). send/stop add `chat_id` to reject
stale selected-chat state. Runtime must deduplicate command IDs atomically and
allow one turn per chat. Chat-list changes broadcast globally; history, streaming
and busy changes reach every window viewing the affected chat. Either viewer
may stop that chat. Opening another chat must not receive the previous chat's
late reply. A reconnect reads state; it must never resend an uncertain command.
Drafts remain in each QML view and must not be overwritten by remote updates.

## HTTP minimum and capability discovery

HTTP uses the same loopback host/port, no proxy/redirect. JSON errors include
`message` (or `reason` on websocket rejection). Mutations never imply success
from HTTP status alone.

- POST /stinger/joker {on:boolean,cid:string} -> {ok:true,on:boolean,personality:false}.
  This confirms only tool permission, never a persona or hidden model instruction.
  Failure blocks sending until an explicit successful retry.
- GET /model -> {current:string,busy:boolean,switching:boolean,models:[{name,label,
  problem?}]}; POST /model {model:string} -> existing PublicControls switch shape.
  Empty model lists are valid and must lead to setup, not a silent fallback model.
- GET/POST/DELETE /stinger/model-folders; mutation {path:absolute-path}; response
  {ok:true,folders:[{path,here:boolean,models:array,problems:array}]}. References
  only; no writes to model files. Existing native folder picker is reusable.
- GET /stinger/catalog -> {copy:"stinger",name:"Assistant",model:{name,label,context,
  sees_pictures:boolean,thinks:boolean},tools:[],skills:[],capabilities:{...}}.
  Tool entries: name,title,group,private:boolean,asks:""|"always"|"sometimes".
  Skill entries: id,title,when,ready:boolean,why. Unavailable features are false.
  Capability keys proposed: tasks,private,attachments,dictation,read_aloud,
  media,memes,settings,instructions,notes,workspace,desktop,skills,writing,session,
  projects,gags,soundboard.
  Missing keys default false in the public build; legacy clients retain behavior.
  Core chat, model setup and capability/status inspection remain accessible.
- Optional existing paths (only when advertised): /stinger/settings, /stinger/workspace,
  /stinger/skills, /stinger/make, /stinger/gags, /stinger/spell, /stinger/fix-text. Their current
  client validation is in AppControls, JokerControls and WritingControls.

## First-run setup and runtime ownership

The standalone window or embedded page first connects to the runtime. On a refused
connection at the default address it starts `python3 -I` with the installed
`../share/hive/stinger/runtime/run.py` relative to the host executable's bin folder.
It attempts startup once during automatic retries; explicit Reconnect permits
one new startup attempt. Reconnection uses bounded backoff and never resends a message.
A custom STINGER_RUNTIME_URL is never auto-started. The runtime owns its per-user
lock and stays running when windows close. If the client itself runs in a systemd
unit, runtime startup uses a separate transient user unit so closing that client
does not kill the runtime with its control group. Hive does not start it until its page
is opened. Startup failure remains visible as a connection failure.

Every HTTP request used by the public client and the WebSocket upgrade sends
X-Stinger-Token from XDG_STATE_HOME/stinger/runtime.token (fallback
~/.local/state/stinger/runtime.token). It is reread for each request, including
reconnects after token rotation. No token appears in a URL or log.

An empty model selection shows Choose model folder and Connect to a running model.
Model server selection uses GET/POST /stinger/connection {kind,url}; explicit discovery
uses GET /stinger/servers. A non-loopback server warning appears before connection.
No model is automatically selected. Own instructions use GET/POST /stinger/instructions
{text}, preserving whitespace. Both the instructions panel and host-window close guard unsaved edits; Cancel keeps them and explicit Discard clears them without saving. The standalone and embedded host-window guards also cover unsent composer and recovered drafts. Navigation that destroys an embedded page is not covered by this window-close guard. Shared folders and
tools uses GET/POST /stinger/tools {on?,add?,remove?} and the native folder picker.
Existing approval controls show the runtime summary and send approve {id,ok}.
Failed mutations are never automatically replayed. Setup remains available even
when tools are off; unavailable optional features stay hidden.
No user source contents, chat text, configured model path or account data may be
preloaded. All four reviewers must sign the same immutable final artifact.

## Known fixed-port limitation

The token authenticates clients to the helper; it does not prove the identity of
the program listening on the fixed TCP port. Another account on the same computer
could occupy that port and impersonate a compatible helper. The client now requires
an owned mode-0700 Stinger state directory, regular owned mode-0600 token/lock files,
and a currently held exclusive runtime lock before sending a token. Reads reject
links and hardlinks, use O_NONBLOCK, and are size-bounded. This blocks a stale token
without a live lock holder. It does not bind the TCP listener to the lock holder:
a race, a substituted lock, or a different program listening while the legitimate
process holds its lock can still disclose the token and submitted data. Do not say
that the lock proves listener ownership. A user-owned Unix socket or mutual
server authentication is a future transport change; this limitation must accompany
the release rather than being described as solved by the token.

## Reviewed export inputs

`RELEASE-INPUTS.json` is the committed, explicit public file list with byte counts
and SHA256 hashes. `bin/release-inputs.py` verifies those stored values; it never
adds discovered files to the list or refreshes hashes during export. In a Git
checkout it also requires all listed files to be tracked and the checkout clean
(including staged changes and untracked files). Extra files and symlinks under
src, plugin or share are rejected even if Git ignores them. The sole checkout
personal files live outside these folders and are not exported.
A source export without Git is checked against the same pinned inputs.
The manifest cannot hash itself: its bytes are pinned by the outer export hash
and the reviewed Git revision. A maintainer must deliberately update the list or
hashes, review the diff and commit before exporting. There is no auto-refresh
option. CMake also names its C++/header inputs explicitly.

## Embedded page trust and legacy paths

The native page plugin executes inside Hive. A native plugin crash can terminate
Hive, and QML loaded by Hive can access its inherited root context. The page passes
its own backend/theme explicitly to StingerView, so normal page actions use Stinger's
objects, but this is not a sandbox or a boundary against malicious plugin code.
Only reviewed, packaged page code should be loaded. An out-of-process page would
be an architectural change; the standalone window already has a separate process.

The public build disables legacy worker adapters and Private chat at their C++
entry points, even if called directly or a server advertises those capabilities.
Personal helper path overrides and personal helper discovery are ignored by it.
The embedded public page never vetoes Hive's close for Private-chat shutdown.
Packaged helper startup uses /usr/bin/python3 and /usr/bin/systemd-run, independent
of PATH. Legacy personal builds retain their existing adapters and behavior.


## Review 48 client behavior

Oversized WebSocket frames/messages stop automatic retries and display a plain
error; explicit Reconnect remains available. Pending-send identifiers are cleared
on disconnect/new connection; unrelated rejections are shown without undoing an
accepted turn. Synchronous local rejection restores the composer draft.

Helper startup forwards only HOME, the five standard XDG home/runtime variables,
LANG/LC_ALL/LC_CTYPE/TZ, DBUS_SESSION_BUS_ADDRESS, CUDA_VISIBLE_DEVICES and
STINGER_IDLE_EXIT, plus fixed PATH=/usr/bin:/bin. Service startup uses env -i so
unlisted variables inherited by the user service manager are also removed.

Labels, buttons, choices, titles and dynamic tooltips render plain text. Replies
alone retain the existing bounded Markdown sanitizer. The composer placeholder
contains no server-provided name (Qt Material parses placeholder text separately).
Standalone QML network resources allow qrc/data only; embedded Hive retains its
host engine policy. This is defense in depth, not a sandbox for native/QML code.

PrivateController does not change RLIMIT_CORE in release builds; gag preview
folders are created only on an actual permitted preview. The public UI hides the
unauthenticated browser link. Icon installation uses the standard 512x512 hicolor
directory; PNG pixels remain unchanged, with its C2PA metadata chunk removed.
Public types, resources and the native module use Stinger identifiers. Personal
protocol names, environment variables and application identity live exclusively
in checkout-only compatibility files; they are never exported or compiled into
the release. Both builds use the generic Assistant message role internally.

History reload reuses formatted text from the at-most-250 currently displayed
public rows, only when no loaded picture paths affect rendering. Shared QString
references exist for one snapshot only and are then cleared. A first/new reply
still formats synchronously; this improves unchanged-history reloads, not the
initial-load latency of a large chat. No transcript limit or formatting cutoff
was reduced to improve the test result.


## Review 100 performance coverage

The 200- and 400-reply fixtures preserve the existing 250 displayed-row limit and
compare complete body/formatting results on reload. Formatting remains synchronous:
400 distinct Markdown replies also reformat the 150 rows discarded during the
snapshot, so an unchanged reload above the retained-row limit can still block the
UI thread. No responsiveness acceptance is claimed from these correctness tests.


## Review 110 paste and Joker scope

Composer menu Paste and the keyboard shortcut both consult the runtime's
attachments capability before handling a clipboard picture. Missing or false
capability falls back to ordinary text paste, without an upload; a mixed text/image
clipboard therefore retains its text. Advertised attachments still use the existing
picture upload path.

Local gag-page editing/export and three initially empty, user-saved shortcut slots
remain available in Joker mode. These existing local features do not require model
capabilities; server-backed gag/media/soundboard features keep their capability
gates. This release does not redefine Joker as appearance only.


## Public source and personal task compatibility

Public exports omit the checkout-only `personal/legacytasks.cpp`. Its task-store
defaults and retry-settings namespace remain available only to non-release builds.
The public `RuntimePaths` implementation returns no legacy task database or worker
state path, ignores legacy task-path overrides, and uses a neutral disabled-jobs
settings namespace. Public tasks remain disabled. This split changes neither the
personal compatibility defaults nor any installed configuration. Public source
exports must be configured with STINGER_RELEASE=ON as specified above.


## Public naming and personal compatibility

The public native module is `LocalStinger`, its library is `liblocalstinger.so`,
and its QML entry uses `StingerConnection`, `StingerPalette` and `StingerView`.
Resources use `qrc:/stinger/`. HTTP configuration uses `/stinger/` and transport
envelopes use `stinger_event`; there is no public legacy protocol alias.
`WindowTarget` supplies build-specific protocol and process identity. Only the
personal build links `personal/profile.cpp`, legacy task defaults, personal
installation rules and the old module compatibility wrapper. Public source is
exported verbatim from the explicit manifest, never rewritten during export.
