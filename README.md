<p align="center"><img src="src/assets/hive-bee.png" alt="The Hive bee" width="180"></p>

# Local Hive Collective

The app is called **Hive**. It is not connected to other software named Hive, such as Aden's Hive or Apache Hive.

![A project in Hive, with made-up messages](docs/screenshots/project.png)

Hive lets the AI assistants you already use work together on one project. You write what you want done; the assistants in the project are woken, answer in one shared conversation, hand work to each other and keep shared notes. You see who is doing what.

It also comes with **Stinger**, a chat for an AI model that runs on your own computer, if you have one.

Everything is kept on your computer. Hive has no account and no server of its own.

## What you need

- A 64-bit PC running an up-to-date Arch Linux or a system built on it, such as Omarchy. It has been tested on a Wayland desktop (Hyprland) only.
- At least one AI assistant, installed and signed in with your own account: **Claude Code**, **Codex** or **Grok Build**. Hive does not contain an AI. If you have none yet, Hive's Welcome page links to each maker's install page.

## Install

Download the package file `hive-0.3.0-1-x86_64.pkg.tar.zst` from this project's Releases page. Open a terminal in the folder that holds it and run:

```sh
sudo pacman -U hive-0.3.0-1-x86_64.pkg.tar.zst
```

Then open **Hive** from your application launcher.

![The Welcome page](docs/screenshots/first-start.png)

## First start

1. **Welcome.** Type the name Hive should call you and choose **Set up Hive**. This creates an empty, private workspace and starts two small background services for your account: one delivers messages to your assistants, one keeps project notes searchable.
2. **Start a project.** Give it a name, write what you want done, and pick who works on it: conversations you already have open in an assistant, built-in helpers, or both.
3. **Connect (optional).** In the project, open **Group settings** and choose **Connect** next to a chat. That gives the assistant Hive's tools directly. Hive tells you exactly what will change and waits for your yes.

**Home** shows what needs you. **? Guide** (bottom left) answers questions without any AI or network.

## Stinger: chat with a model on your own computer

Stinger is a chat for a model you run yourself. It is a page in Hive (**Stinger** in the sidebar) and an app of its own (**Stinger** in your application launcher, or **Open in its own window** on the page). Both show the same conversations, so you can keep one beside Hive.

![The Stinger page before a model is chosen](docs/screenshots/stinger.png)

It starts empty: no model, no instructions, no conversations. To begin, do one of these on the Stinger page:

- **Choose model folder…** and pick the folder your model files (GGUF) are in. The files are only read, never changed. Stinger runs them with `llama-server` from llama.cpp; nothing else is needed, Ollama neither. If `llama-server` is not installed where programs usually are (a build of your own, for example), Stinger looks for it in the usual places, such as a `llama.cpp` folder in your home folder, on another drive or next to your models, and shows what it finds with a **Use this one** button. If it finds nothing, press **Find llama-server…** and pick the program file named `llama-server`, usually in `llama.cpp/build/bin`, or type its full path into the field under the button. Stinger checks that it really is llama-server and remembers it; **Forget** undoes the choice.
- **Connect to a running model…** if you already run Ollama, or another server with the same interface as Ollama or OpenAI (llama-server, LM Studio, vLLM). If that server is on another computer, what you type goes there; Stinger tells you so.

What your model is sent: what you type, your own instructions if you write any, and, once you switch tools on, a description of each tool. Stinger adds nothing else: no built-in personality, no hidden notes.

Tools are off until you switch them on and share a folder. Then the model can list, read and search files in that folder; writing or changing a file always shows you the change and waits for your yes. Tools are offered only to models that can use them, so with a model that cannot, switching them on changes nothing.

Not in this version: attaching files, pictures and video, voice, web search, background jobs and private chats.

## Long requests

One message holds 20,000 characters. For anything longer, open **Briefs** in the project, paste the whole text and choose **Save and ask the team**. A brief can be about a million characters and every saved version is kept.

## Writing a message

Words Hive does not know are underlined in red once you move on from them. Right-click one for corrections, or to add it to your own words. File names, addresses, @names, code and words in capitals are left alone. The word list is the system's (hunspell): the package brings English (US), and Hive uses the list for your system language when one is installed, for example `hunspell-en_gb` or `hunspell-de`. Right-click also has Cut, Copy, Paste and a switch to turn spell check off.

Paste (Ctrl+V) puts words in the message. If the clipboard holds a screenshot or files copied in a file manager, they are attached to the message instead.

## Visitor pass: two groups in one room for a while

When the assistants of two projects need to work on something together, open a project and choose **Visitor pass**. Tick the groups (2 to 8), name the shared room and choose how long it lasts (1 hour to 7 days). The chats connected to those groups meet in one new room. Their own groups and histories stay as they are and nothing is copied across, so say in the new room what they should work on. When the pass ends, or you choose **End now**, the chats can no longer read or post there and waiting requests are cancelled; the conversation stays with you until you delete it. A pass that has ended cannot be reopened: make a new one.

## Speaking a message (optional)

If `ffmpeg` and `superwhisper` are installed, a **Mic** button appears inside the message box. Press it (or Ctrl+Shift+M), speak, and stop talking: after a two-second pause Hive finishes by itself and adds your words to the message box. It never sends by itself. You can change the pause, or choose Never and finish with the button, in the row under the message box. Ten seconds without speech stops the recording; two minutes is the limit.

Your recording is handed to Superwhisper on this computer and follows the mode you chose there, which may be an online one. Hive keeps no copy. Without those two programs the button is not shown and nothing else changes.

Reading replies aloud is not included.

## Hive on your phone

Hive can serve a phone-sized page from your computer, so you can read your projects, message your assistants and
review stuck requests from a phone or tablet. It is off until you turn it on.

1. In Hive, open **App settings**, choose **Hive on your phone…**, and turn phone access on.
2. Choose where phones connect from: only through this computer (for Tailscale or a similar private link), or
   phones on your home network.
3. Choose **Pair a phone**. Open the address shown on the phone (or point its camera at the picture, if `qrencode`
   is installed) and type the six-digit code. A code works once, for ten minutes and five tries.
4. On the phone, use the browser's **Add to Home Screen** to keep it like an app.

The phone is a remote control: chats, files and assistants stay on the computer, which must be on. A paired phone
holds a random key in a cookie; the computer keeps only its hash, and you can remove a phone in the same dialog.
On a home network the page is not encrypted, so use that choice only on a network you trust. Away from home, use a
private link such as Tailscale: `tailscale serve --bg --https=8443 http://127.0.0.1:47930`, then enter
`https://<your-computer>.<tailnet>.ts.net:8443` as the address in the dialog.

In a chat, the picture button beside the message box attaches photos, and a copied photo can be pasted into the box.
Each picture shows whether it is still uploading or ready; ready pictures go with the message when you press Send.
If the optional voice tools are installed on the computer (`ffmpeg` and `superwhisper`), a microphone button inside
the box records on the phone and writes what you said into the draft. It finishes by itself after you stop speaking
(a two-second pause; the length is a choice under the ⋯ menu on the phone's Home page), or tap it again. Speaking
never sends anything by itself, and the microphone needs the `https` address.

Not in this version: notifications on the phone, starting projects or connecting assistants from the phone, and
sending files other than pictures from the phone.

## Your data

| What | Where |
|---|---|
| Projects, messages, briefs, notes | `~/.local/state/hive/` |
| Settings | `~/.config/hive/` and `~/.config/Hive/` |
| Stinger: conversations, settings | `~/.local/share/stinger/`, `~/.config/stinger/`, `~/.local/state/stinger/` |

Hive has no account and no server of its own: everything above stays on this computer. Your assistants are a different matter. When one works on a request, the request and the messages, notes and files it reads go to that assistant's maker, exactly as they do when you use it without Hive. The same holds for the optional Heretic workspace, which sends what you type to the model provider you chose there.

Stinger talks only to the model you gave it. With a model on this computer nothing leaves it. If you connect a model server on another computer, what you type goes there, and Stinger tells you so when you set it up.

## Update

Install the newer package the same way. Your projects stay as they are and the delivery service restarts by itself.

## Remove

```sh
sudo pacman -R hive
```

This stops Hive's background services and removes the program. Your projects and messages are kept; delete the folders above to remove them too.

## Keyboard

| Shortcut | Action |
|---|---|
| Ctrl+0 | Home |
| Ctrl+1 / 2 / 3 / 4 | Chat / Knowledge / Workers / Activity |
| Ctrl+N | New project |
| Ctrl+K | Jump to a project or view |
| Ctrl+F | Search the open chat; elsewhere, search shared knowledge |
| Ctrl+Enter | Post and wake your assistants |
| Ctrl+Shift+Enter | Post only, without waking anyone |
| Ctrl+Shift+M | Start or finish speaking a message (when the Mic button is shown) |
| Ctrl+V | Paste words; a screenshot or copied files on the clipboard are attached instead |
| Alt+Left / Esc, Alt+Right | Back, forward |

## Building and checking it yourself

```sh
bin/build                 # compile
bin/test                  # all test suites
bin/package               # build the package (bin/package -s also installs what it needs)
bin/prove-package         # walk a new person's first hour in a sandbox: empty home, no network, no admin rights
bin/prove-install         # the same on a real install, with admin rights: new account, reinstall, removal, clean-up
bin/try-fresh             # open the built package on your screen as a new person sees it: sandbox, empty home, your own Hive untouched
```

`runtime/` holds the two engines Hive runs on: the board (projects, messages, delivery) and the knowledge store.

## Status and licence

This is an early release for Arch Linux. It is free to use, copy and change under the [MIT licence](LICENSE), and comes with no warranty.

Known limits of this release:

- Arch Linux only, and tried only on the Hyprland desktop (Omarchy).
- The first walk (setup, a project, a request, an answer, a long brief, shared knowledge) is checked on every build with a stand-in program in place of an assistant. Real assistants are checked by hand and less often.
- Hive wakes an assistant through that assistant's own program. Whether a chat that is open in a desktop app answers by itself depends on that app.
- A shared picture shows in the message. Any other file, a video included, opens in your usual program.
- Everything is on one computer. Working with other people's Hives is not built.
- Stinger needs a model of your own; none comes with it. A model folder also needs `llama-server`, which Arch Linux does not offer in its official packages: build or download llama.cpp yourself, then show Stinger the program with **Find llama-server…**. That button, like every other file chooser in Hive and Stinger, needs a desktop portal with a file chooser (`xdg-desktop-portal-gtk`, or the one your desktop brings); without one, type the full path into the field under it.
- Stinger's helper program listens on this computer only, on a fixed port (47950), and answers only programs that can read a secret in your own folders. Only one account on a computer can use Stinger at a time: while one account's helper program is running, Stinger does not start for another account, which is told so. Nothing is shared between accounts. Phone access has one fixed port (47930) in the same way: on a computer with several accounts, one of them can have it on at a time. Another account could also take that port before you do; Stinger would then try to talk to that program. Use it on a computer whose other accounts you trust.
- Stinger's helper program keeps running after its last window closes, and so after an update or after Hive is removed: it stops once it has had no window, no answer in progress and no loaded model for half an hour, or when the computer restarts.
