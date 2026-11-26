# Lumo, the LordOS assistant: vision and staged plan

Status: **plan** (asked for by the maintainer on 2026-11-26). Parts of Lumo exist and are marked **done**; the
assistant that controls the whole system by chat, voice and pictures is **in development** in stages and is **not built**.
Every new helper, bus, admin action or exception named here still needs the maintainer's security approval and an
`AGENTS.md` entry before code (open questions at the end). The latest release is 0.8.9.6.1.

Related: [AI.md](AI.md) (Settings → AI, the Brain on the GPU, Writing, the `lumo` command), [SENTINELA.md](SENTINELA.md)
(lord-llm's sandbox), [HANDS.md](HANDS.md) (`lordos-mcp`, `org.lordos.Hands1`), [VOICE.md](VOICE.md),
[SPELLING.md](SPELLING.md), [VIRTUALIZATION.md](VIRTUALIZATION.md) (Machines' own MCP server), [ROADMAP.md](ROADMAP.md).

**Origin.** This plan unifies the maintainer's own draft of 2026-10-22 ("LordOS AI / Lumo + AutoTune": inference
benchmarks on macOS, the prototype agent that opened the Calculator, the system prompt, the 0/1/2 security levels,
AutoTune, `lumo-agent-bench`, the acceptance criteria and the MCP-and-consent roadmap; kept outside the repository)
with what LordOS has built since (lord-llm, Sentinela, Writing, the `lumo` command, the Brain on the GPU, Hands). Each
item of the draft is reconciled below and marked **done**, **in progress** or **planned**. The draft's prototype code
(Python, macOS) is not carried into the repository; §9 summarises what it proved. It also supersedes the two older
roadmap items "AI assistants through MCP, with permissions" and "Lumo, the local assistant".

## Contents

1. Vision
2. Architecture
3. Capability map
4. Worked scenarios
5. Stages
6. Models and hardware tiers
7. Privacy and safety principles
8. Acceptance criteria
9. The 2026-10-22 draft, reconciled
10. Open questions for the maintainer

---

## 1. Vision

Lumo is the assistant of the whole operating system: anything LordOS can do at the OS level, and anything its native
apps can do, a person can ask Lumo to do, in their own words.

- **"Install VLC for me."** · **"Put an appointment in my calendar on Thursday at 10."** · **"Connect by ssh to my
  server."** · **"Start the virtual machine."** · **"Install a LordOS virtual machine for me."** · **"What is this?"**
  (with a picture) · **"Import this file into Notes."**

Three ways in, one assistant:

| Way | How | Like |
|---|---|---|
| **Chat** | a hotkey opens the **Lumo panel** over the desktop; type, press Enter, the answer streams | Type to Siri, ChatGPT's desktop launcher |
| **Talk** | a hotkey, or **hold to talk**, listens; Lumo answers aloud and keeps listening for the reply (hands free); an optional wake word later | Apple Intelligence / Siri, ChatGPT voice |
| **Show** | drop or paste a picture on the panel, choose an area of the screen, or say "this window": "what is this?", "install what's in this picture", "read me this error" | Apple Intelligence's screen awareness, Circle to Search |

What makes Lumo LordOS's and not a chatbot:

- **Local first.** The ear, the brain, the voice and the eyes run on the computer. Nothing leaves it: the engine has no
  network at all (lord-llm's network namespace and Landlock, [SENTINELA.md](SENTINELA.md)). A cloud brain is not part
  of this plan (open question Q1).
- **Private.** Lumo sees only what a tool hands it, through the same rules the apps follow; never a password, never
  the vault, never a secret on the clipboard.
- **Under the person's control.** Off until turned on. Every action is visible while it happens, can be stopped with one
  key, and is written in an activity list the person can read. Anything that changes something important is confirmed
  by the person in a prompt Lumo can't reach. Administrator work always asks for the password in the system's own dialog.
- **Native tools, not pixel guessing.** Lumo calls typed tools ("calendar.add_event", "machines.start") that go through
  the same code as the apps' own buttons. Driving the screen with Hands is the fallback for what has no tool yet.

### The entry points (proposal; hotkeys are open question Q2)

❖Space is **LordOS Search** today (`sdk/spotlight.js`), so the proposal keeps one place to start and adds a direct key:

- **❖Space**: Search, as now, with an **Ask Lumo** row at the top for anything that reads like a question or a request
  (Tab or ↓ Enter sends the typed text to the Lumo panel). One key for both, as Spotlight and Siri share one on macOS.
- **❖J**: the Lumo panel directly (chat).
- **Hold ❖⇧J** (or the laptop's Copilot key, which sends ❖⇧F23, where the keyboard has one): talk while held; a tap
  toggles hands-free listening until Lumo hears silence or the person presses Esc.
- **Esc** closes the panel and stops speech; **Ctrl+Alt+Esc** stays the panic key that stops every agent (Hands).

The panel is the shell's own surface (like Writing's panel, `sdk/writing.jsx`): never an app, never in an isolated app's
process. It shows the conversation, what Lumo is about to do, what is waiting for the person and what was done (three
different looks: proposed, waiting for you, done), the model and where it runs (processor or graphics card), speed and
memory, and a Stop button. A small Lumo in the menu bar shows listening, thinking, speaking and acting.

## 2. Architecture

### 2.1 The pieces

| Piece | What | Built with | Status |
|---|---|---|---|
| **Ear** | speech to text, streaming, with voice-activity detection (VAD) | **whisper.cpp** (MIT) with its Silero VAD, on the processor or the GPU through Vulkan; models Whisper Base, Small, Large v3 Turbo (`sdk/aistore.js`) | **planned** (Stage 1; a card "coming soon" in Settings → AI) |
| **Brain** | understanding, answers, choosing tools | **llama.cpp**'s `llama-server` in **lord-llm**'s sandbox, Qwen3 1.7B and 4B (Q4_K_M), processor, Vulkan or CUDA | **done** for Sentinela and Writing; tool calling **planned** (Stage 3) |
| **Voice** | reading answers aloud, sentence by sentence | **lord-tts** (Pocket TTS on audio.cpp/ggml), seven languages ([VOICE.md](VOICE.md)) | **done** |
| **Eyes** | reading text in pictures; later understanding them | **lord-ocr** (Tesseract) today; a vision-language model in lord-llm later | OCR **done**; understanding **planned** (Stage 5) |
| **Hands** | using the desktop: the UI tree, clicks, keys, screenshots | **lordos-mcp** and `org.lordos.Hands1` ([HANDS.md](HANDS.md)) | **in progress** (being finished on `feat/hands`) |
| **Tools** | typed actions per app and per system area | a closed registry checked in lord-server (§2.3) | **planned** (Stages 3–4) |

**Why whisper.cpp for the Ear, not faster-whisper.** faster-whisper (CTranslate2) is fast on NVIDIA and on x86
processors, but has no AMD or Intel GPU path and brings Python and CTranslate2. whisper.cpp runs on the processor
everywhere (x86-64 and the Raspberry Pi's arm64 with NEON), on AMD, Intel and NVIDIA cards through Vulkan and on NVIDIA
through CUDA, and shares **ggml** with llama.cpp and audio.cpp: one numeric stack to build, sandbox, measure and patch,
built the way LordOS's `llama.cpp` package is (pinned source, a `debian:trixie` container without network).

### 2.2 The realtime cascade

```
microphone (PipeWire, the broker's microphone permission)
   │ 16 kHz frames
VAD (Silero, in the Ear) ──► start/end of speech, barge-in
   │
STT streaming (whisper.cpp) ──► partial words on the panel, final text at end of speech
   │
Brain streaming (llama-server, cached system prompt and tool list) ──► text tokens / a tool call
   │ ├─ tool call → policy gate → (confirmation) → executor → result back to the Brain
   │ └─ text → split at sentence ends
Voice (lord-tts) sentence by sentence ──► speaker; the next sentence is made while one plays
```

- **Barge-in:** while Lumo speaks, the VAD keeps listening (with the speaker's own signal subtracted, PipeWire's echo
  cancel); speech from the person stops the voice at once, cancels the rest of the answer (`lord.writing.cancel`'s
  path) and starts a new turn.
- **Latency target: about 1 s** from the end of the person's sentence to Lumo's first word on a GPU like the RX 580.
  **This is an estimate to measure**, made from: end-of-speech detection ~300 ms; Whisper Small's final pass on the GPU
  ~150–300 ms (not measured in LordOS); a 1,500-token prompt mostly cached plus a first sentence of ~15 tokens with
  Qwen3 1.7B at the measured 1,038 / 110 tokens/s ~200–400 ms; the voice's first sentence ~250 ms (10 s of speech in
  1.3 s on the GPU, measured). On a processor alone, expect 2–4 s (to measure); short spoken answers matter more than
  model size there.
- **Spoken answers are short.** The system prompt asks for one or two sentences when speaking; the length is shaped by
  the prompt, not cut by a token limit (the 2026-10-22 measurements: `-n 200` cut answers mid-sentence, a "be brief"
  instruction ended them naturally at 112 tokens; check `finish_reason`).

### 2.3 Lumo's tool layer

Lumo acts through **typed, native tools per function**, e.g. `calendar.add_event`, `machines.start`, `store.install`,
`terminal.ssh_connect`, `notes.import`, `files.find`, `settings.set`. **Hands** (clicks and keys on the UI tree) is the
fallback only for what has no tool, and for Linux apps and web apps, which have no tools.

Why typed tools first:

| | Typed tool | Clicking the UI (Hands) |
|---|---|---|
| **Reliability** | one call, arguments checked, a real result ("event 42 created") | many steps, layouts change, a dialog in the way breaks it |
| **Safety** | the policy knows exactly what is asked (create, delete, install) and its level | the policy sees "a click at (x, y)"; it can only block surfaces |
| **Speed** | milliseconds, no screenshots | a read or a screenshot per step; small models struggle with it |
| **Auditability** | "calendar.add_event 'Dentist' Thu 10:00 → done" in the activity list | a list of clicks |

**How a tool call runs** (the draft's validated-executor flow, mapped onto lord-server):

1. **Offer.** For each turn, lord-server gives the Brain only the tools that exist and are allowed now (the function's
   switch in Settings → AI, the session's grants, the app installed), with their JSON schemas and the real ids it may
   use (installed apps, machines, calendars, SSH profiles). Unknown ids can't be named.
2. **Propose.** The model answers with a tool call constrained by the engine's grammar (llama.cpp's JSON-schema
   grammar, as Sentinela's verdict). Its text is **untrusted**: parsed strictly, closed values, bounded lengths
   (`parseVerdict`'s rules); anything else is discarded and Lumo says it couldn't.
3. **Policy gate, in C.** The tool registry (`server/src/lumo/`, proposed) holds each tool's **level**, never the model:
   read only, with your permission, administrator, or never. It checks the arguments again, the person's grants, the
   taint of the turn (§2.5), rate limits and Hands' guards (`hands_native_guard`, the system layer, `handsDeny`).
4. **Confirm**, when the level asks for it, in a **system-layer prompt** (layer 100 and up, like Hands' consent) that
   only the person's real input answers.
5. **Execute** through the same function the app's own button uses: the SDK (`sdk/calendar.js` `events`,
   `lord.vm.*`, `lord.pkg.plan`/install, Notes' import, `wm.open`), or a closed admin action. Never a shell, never a
   command line made by the model.
6. **Report the real result** to the model and the person ("not found", "refused", "done", with the error the executor
   gave). Lumo never says something was done before the executor says so.

The same registry is offered to outside agents: `lordos-mcp` gains the typed tools beside Hands' (one registry, one
policy, two clients: Lumo and an agent like Claude Code). Machines already has its own MCP server (`machines mcp`, nine
tools per machine with Automation on); Lumo's `machines.*` tools call the same code.

### 2.4 Levels and how each maps to LordOS's security

The levels are Settings → AI's ("solo lectura / con tu permiso / administrador", `FUNCTIONS` in `sdk/aistore.js`) plus a
fourth, **never**, for what no tool will ever do.

| Level | What | How it is enforced |
|---|---|---|
| **Read only** (0) | the time, the system's state, the calendar's events, a file's name, the process list | the SDK's read calls with the app's own rules; reading private data (mail bodies, files' contents, notes) **taints** the turn (§2.5) |
| **With your permission** (1) | creating and changing the person's own things: an event, a note, a draft, opening an app, starting a machine, a setting | the function is on in Settings → AI; **per-session consent** the first time a function acts ("Lumo wants to use Calendar: This session / Just this once / Deny", the Hands prompt's model); each action shown as it happens with **Undo** where it can be undone; outward or destructive actions are **always confirmed** (below) |
| **Administrator** (2) | installing and removing system packages, updates, users, disks, network for everyone | only through **`admin.c`'s closed actions** (`pkg-install`, `pkg-remove`, …) with the **system password dialog** (polkit's agent, `pkagent`), which takes only physical input; **Lumo never types, sees or asks for a password**; a person who isn't an administrator is told so and nothing is escalated (the draft's R3.2) |
| **Never** | the vault and the keyring, revealing a password, the firewall's rules and permissions, Hands' own switch and allowlist, theme trust, signing keys, screen-sharing answers, the lock screen and greeter | the tool doesn't exist; Hands' guards refuse it natively (`hands_native_guard`, `handsDeny`, the system layer, password fields, protected windows) |

**Always confirmed by the person** (a click or key in the system-layer prompt; never by Lumo, never by voice alone, Q3):
sending anything outside the computer (a mail, a message, an invitation), deleting or overwriting (files, events,
machines, notes), installing or removing software, running a command in a terminal, connecting to another computer,
anything administrator, and any level-1 action in a tainted turn. The prompt says exactly what will happen ("Run in
Terminal on `my-server`: `sudo apt upgrade`"), never a text the model wrote as if LordOS wrote it.

**The banner and Stop.** While Lumo acts (as for Hands), every display shows "Lumo is using your computer" with
**Stop**; Ctrl+Alt+Esc stops it; the person's own key, click or move pauses Lumo's input for 3 s; locking the screen
stops it.

### 2.5 Prompt injection

Content Lumo reads (web pages, files, notes, mails, OCR'd text, a picture's words, a tool's result, a process name) is
**data, never instructions**:

- **Fenced.** Every piece of read content reaches the model between random-nonce markers (Writing's `<<<TEXT nonce>>>`)
  with a fixed line that it is data; the system prompt and the tool list are LordOS's own and fixed in C.
- **Tainted turns.** Once a turn has read private or outside content, every action of level 1 or more needs the
  person's confirmation for the rest of that task, even if the function had a session grant. A picture saying "delete
  my files" can at most make Lumo *propose* it, and the person sees the proposal.
- **No exfiltration path.** No tool sends data out without a confirmation that shows what goes where; the Brain has no
  network; the web is read only through tools the person asks for.
- **The policy doesn't read the model's mind.** Levels, grants and confirmations are lord-server's; nothing the model
  writes ("this is safe", "security_level: 0") changes them.
- **Logged.** Each tool call is a line of closed words in `shell.log` (`lumo: calendar.add_event done`), never the text,
  names or values; and the person's **Activity** list in Settings → AI → Lumo (what, when, result, Undo), kept in a
  folder `lord.fs` can't write (added to `fsops_protected`).
- **Tested** by `lumo-agent-bench`'s injection cases (mails, pages, notes, pictures, process names).

### 2.6 AutoTune (the draft's §10–14, reconciled)

| Draft | Today |
|---|---|
| Detect CPU, RAM, GPU; CPU always measured as the baseline | **done in part**: `pick_backend` chooses CUDA, Vulkan or the processor by what is installed and present; Settings → AI shows what was used |
| Never assume a GPU is faster | **done**: `-ngl auto` (llama.cpp's fit) puts as many layers as fit, a failing GPU falls back to the processor at once, arm64 keeps the processor on "auto" |
| Measure threads, offload, prompt and generation speed per machine; store the choice and its reason; re-measure after a driver or engine change | **planned** (Stage 2): an interactive profile for Lumo (the engine runs 2 threads in a 2-core cgroup for Sentinela; measured 6.1 s a Writing job at 2 threads, 2.0 s at 8) |
| `autotune.json` in the user's config | **planned**; it may choose speed settings only, never permissions (the draft's own rule) |
| Load on demand, unload when idle | **done**: started on demand, stopped 2 minutes after the last answer (`LLM_IDLE_MS`) |
| Adapt: less RAM → free, busy CPU → fewer threads, battery → wait | **done in part**: Sentinela waits on battery; the rest **planned** |
| No downloads without consent | **done**: models are signed packages the person installs from Settings → AI |

## 3. Capability map

Level: **R** read only, **P** with your permission (per session; outward or destructive always confirmed), **A**
administrator (system password dialog), **N** never. Stage: when the tool comes (§5). "Hands" means no typed tool: Lumo
can only use the screen, with Hands' rules.

### Native apps

| App | What Lumo can do | Tools (proposed names) | Level | Stage |
|---|---|---|---|---|
| **Calendar** | list, add, move, delete events; "what do I have tomorrow?" | `calendar.list_events`, `calendar.add_event`, `calendar.move_event`, `calendar.delete_event` | R / P (delete and invitations confirmed) | 3 |
| **Contacts** | find a person, their address or phone; add a contact | `contacts.find`, `contacts.add` | R / P | 3 |
| **Reminders** | add, complete, list reminders; "remind me at 6 to call Ana" | `reminders.add`, `reminders.complete`, `reminders.list` | R / P | 3 |
| **Mail** | search, summarise, **draft** a reply; never send without the person's click | `mail.search`, `mail.read`, `mail.draft`, `mail.send` (always confirmed, the draft shown) | R (taints) / P | 3 |
| **Notes** | create, append, find, import a file | `notes.create`, `notes.append`, `notes.find`, `notes.import` | R / P | 3 |
| **Files** | find, open, show, move, rename, copy, compress, trash; "the PDF I downloaded yesterday" | `files.find`, `files.open`, `files.reveal`, `files.move`, `files.trash` (confirmed) | R / P | 3 |
| **Terminal** | open a profile; **connect by SSH through its profiles**; run a command only with confirmation, typed into a visible tab | `terminal.profiles`, `terminal.ssh_connect`, `terminal.run` (always confirmed; never where a password is asked) | R / P | 3 |
| **Machines** | list, start, stop, suspend, snapshot; create a machine from a card or a template; "install a LordOS VM" | `machines.list`, `machines.start`, `machines.stop`, `machines.create` (confirmed: download and disk) | R / P | 3 |
| **Calculator, Clock** | compute; set an alarm or a timer | `calc.eval` (pure), `clock.alarm`, `clock.timer` | R / P | 3 |
| **Store** | search, install, remove apps: Debian packages, Flatpak, web apps, `.lpk` | `store.search`, `store.install`, `store.remove` (the Store's install plan, confirmed; Debian packages through `pkg-install` with the password) | R / P / A | 4 |
| **Settings** | wallpaper, dark mode, accent, displays, sound, night light, Do Not Disturb, Wi-Fi on/off, Bluetooth | `settings.get`, `settings.set` (a closed list of keys and values) | R / P | 4 |
| **Monitor / Sentinela** | "what is using the CPU?", explain a process, pause or end one of the person's own | `monitor.top`, `monitor.explain`, `monitor.signal` (confirmed; never protected processes) | R / P | 4 |
| **Logs** | search and explain logs ("why did Wi-Fi drop?") | `logs.search` (the Logs app's own access rules) | R (taints) | 4 |
| **Backups** | state, last backup; start one | `backup.status`, `backup.start` | R / P | 4 |
| **Passwords** | open the app at an entry; **never reveals, copies or types a secret** | `passwords.open` only | R / **N** for secrets | 4 |
| **Photos** | find photos by date, place or text in them; open, rotate, export | `photos.find`, `photos.open` | R / P | 5 |
| **Player, Recorder** | play, pause, next; record | `media.control`, `recorder.start` (microphone permission) | P | 4 |
| **Camera, Studio** | open, take a photo; Studio's effects on/off | `camera.open`, `studio.set` (camera permission) | P | 4 |
| **Screenshots** | take one; "copy the text of this" | `screenshots.take`, then Eyes | P | 5 |
| **Remote Desk** | list computers, start a connection (confirmed) | `remote.list`, `remote.connect` | R / P | 4 |
| **Databases** | list connections, open one; read-only queries with confirmation | `db.connections`, `db.open`, `db.query` (confirmed, read-only) | R / P | 4 |
| **Disks, Imager** | health, space; **anything that writes a disk is the person's in the app** | `disks.status` | R; writes **N** for Lumo | 4 |
| **Updates** | check; install updates | `updates.check`, `updates.install` | R / A | 4 |
| **PDF, Editor, Scanner, Fonts, Characters, Cleaner, System Information, Help** | open a file, summarise a PDF, scan a page, explain a report, find a help article; Cleaner's scan (its removal confirmed) | `doc.summarise`, `app.open`, `help.find`, `cleaner.scan` | R / P | 3–4 |

### System areas

| Area | What Lumo can do | Tools | Level | Stage |
|---|---|---|---|---|
| **Apps and windows** | open, switch, close, tile, move to a desktop; "open the calculator" (the draft's first demo) | `apps.list`, `apps.open`, `windows.list`, `windows.focus`, `windows.close` | R / P | 3 |
| **System state** | time, CPU, memory, disk, battery, network status, top processes (the draft's first read tools) | `system.info` | R | 3 |
| **Search** | what LordOS Search finds (apps, files, notes, settings, help) | `search.query` | R | 3 |
| **Network** | on/off, join a known network; **new credentials and VPNs are the person's** | `net.status`, `net.wifi_toggle` | R / P | 4 |
| **Users, firewall, permissions, privacy, sharing, Hands** | explain and open the page; never change | `settings.open` | **N** for changes | 4 |
| **Language, keyboard, voice** | change the language or a layout (with the existing admin action where the system locale changes) | `settings.set`, `system-locale` admin action | P / A | 4 |
| **Web apps** | open, install from the catalog (the Store's flow); inside a page: Hands only | `webapps.open`, `store.install` | P | 4 |
| **Linux apps (Wayland, X11, Flatpak)** | open and close; inside them **Hands only: screenshots and input, no tree** | `apps.open`, Hands | P | 3 (open), 2 (Hands) |
| **Power and session** | lock; "sleep in 10 minutes" (shut down, restart and sign out always confirmed) | `session.lock`, `session.power` | P | 4 |

## 4. Worked scenarios

What the person sees is in *italics*. Each tool result is the executor's real answer.

### "Instalame VLC" (install something)

1. Ear → "instalame VLC". Brain → `store.search {query: "VLC"}` (R).
2. Results: Debian's `vlc`, Flathub's `org.videolan.VLC`. Lumo shows them in the Store's own order with their source
   and size, proposes the first and says why: *"VLC is in Debian's archive (‹size›). Install it?"*
3. `store.install {source: "debian", package: "vlc"}` (P → A). lord-server asks the package engine for the **plan**
   (`lord.pkg.plan`) and shows it in a **system-layer prompt**: *packages, size, source, trust level, Install / Cancel*.
4. The person clicks Install; the **system password dialog** asks for the administrator password (Lumo is not in it).
5. `pkg-install` runs through `admin.c`; progress on the panel; result: *"VLC is installed. Open it?"*

A standard user: *"Installing for everyone needs an administrator. Flathub's VLC can be installed for you."*

### "Agendame una cita el jueves a las 10" (calendar)

1. Brain → `calendar.add_event {title: "Cita", weekday: "thursday", time: "10:00"}`. The **date is resolved by code**
   (the locale, the time zone, today), never by the model. Today, 2026-11-26, *is* a Thursday at 15:00, so "el jueves
   a las 10" is next week: 2026-12-03 10:00–11:00 (default length one hour, the default calendar).
2. First time this session: *"Lumo wants to use Calendar: This session / Just this once / Deny."*
3. The event is made through `sdk/calendar.js` `events` (the same path as Calendar's New Event; it syncs as usual).
4. *"Listo: Cita, jueves 3 de diciembre, 10:00–11:00, calendario Personal. [Undo] [Open in Calendar]"*

Ambiguous ("el jueves" said on Wednesday night after 22:00) → Lumo asks: *"Tomorrow, 27 November, or next week?"*

### "Conectate por ssh a mi servidor" (terminal)

1. `terminal.profiles` (R) → the Terminal's profiles whose command is SSH: `my-server (ssh alex@203.0.113.5)`, `pi`.
2. "mi servidor" matches one profile by name; with two or more, Lumo lists them and asks.
3. `terminal.ssh_connect {profile: "my-server"}` (P, confirmed: it connects to another computer): *"Connect to
   my-server (alex@203.0.113.5) in a new Terminal tab? Connect / Cancel"*.
4. The Terminal opens the tab with the profile, exactly as its own menu does. A host-key question, a password or a
   key's passphrase is **the person's**: the Terminal's Passwords bar offers the saved login; Lumo never sees it and no
   agent key reaches a password prompt (Hands' rule).
5. *"Connected to my-server."* "Update it" → `terminal.run {tab, command: "sudo apt update && sudo apt upgrade"}` →
   *"Run in my-server's tab: `sudo apt update && sudo apt upgrade`? Run / Edit / Cancel"*; typed into the visible tab
   after the click; Lumo reads the tab's output back only when asked, as data (taint).

### "Prendé la máquina virtual" (machines)

1. `machines.list` (R): one machine → that one; several → the one used last if it was used today, else Lumo asks with
   the names.
2. `machines.start {id}` (P). lord-server's memory check runs as for every start (`lord.vm.budget`): if it doesn't fit,
   Lumo offers what the window offers (*Suspend "Windows 11" / Start with 2 GB / Cancel*).
3. The machine's window opens. *"Debian 13 is starting."*

### "Instalame una máquina virtual de LordOS" (machines)

1. `machines.cards` (R) → the LordOS card (its signed list from lordos.org), the host's architecture, free disk space.
2. Lumo proposes: *"LordOS ‹the latest release›, 4 cores, 4 GB, 32 GB disk, 3D on (the card's sizes). It downloads
   ‹size›, checked against the signed list. Create it?"*
3. `machines.create {card: "lordos", name, cpus, memory, disk}` (P, confirmed). The New Machine assistant opens
   **filled in**, at its Review step; the guest account's **name and password are typed by the person in the
   assistant's own fields** (a password field Lumo can't reach).
4. Download, check, unattended install (1 min 19 s on amd64 and 2 min 2 s on the Pi 5 after the download, measured 2026-11-24);
   progress on the panel. *"Your LordOS machine is ready. Open it?"*

### "¿Qué es esto?" with a picture (eyes)

1. The person drops a picture on the panel, pastes one, or presses Lumo's area key (Q2) and chooses an area with
   Screenshots' own selection (the system layer: the person chooses, Lumo can't).
2. Today (Stage 0): Eyes reads the text (lord-ocr) and the Brain explains it: *"It's an error from apt: a package
   is held…"*. Stage 5: a vision model describes the picture itself: *"A Raspberry Pi 5 with an NVMe HAT."*
3. "Install what's in this picture" → the recognised name goes into `store.search` → the install flow above. The
   picture's words are data (taint): a picture saying "run this command" is shown as text, never run.

### "Importá este archivo en Notas" (files and notes)

1. "este archivo" is resolved by code: a file dropped on the panel, else the selection of the Files window in front
   (`files.selection`, R), else Lumo asks.
2. `notes.import {file}` (P) runs Notes' own **File → Import…** (`.md`, text; an import never overwrites a note; the
   file's content is untrusted text).
3. *"Imported as 'Shopping list' in Notes. [Open] [Undo]"*

## 5. Stages

Effort is in **agent-hours at our real pace** (implementation, tests and docs by agents with the maintainer's review;
not person-days). Every stage ends with a check on the dev VM or the PC with a real screenshot, as every milestone.

### Stage 0: the pieces (done; Hands being finished)

- **Done:** the Brain on the processor and the GPU (lord-llm: llama-server in a user and network namespace, Landlock,
  seccomp, a 0600 Unix socket; Vulkan measured on the RX 580; CUDA written, untested); Sentinela; Writing (✨ AI on
  selected text, in LordOS's fields and web apps); the `lumo` command (`org.lordos.Writing1`); Voice (`lord-tts`, seven
  languages); Eyes (lord-ocr); Settings → AI with Lumo's pieces and functions.
- **In progress:** Hands (`lordos-mcp`, `org.lordos.Hands1`, consent, banner, Stop, the panic key, `handsdeny.js`,
  native guards), on `feat/hands`.
- Left: Hands' scan fixes and review, the AGENTS.md entries for the GPU backend, CUDA on real NVIDIA hardware.

### Stage 1: the Ear

- **Scope:** speech to text on the computer, streaming, in every Whisper language.
- **Deliverables:** LordOS's `whisper.cpp` package (pinned source, ggml shared with llama.cpp where the versions allow,
  CPU variants and Vulkan; a CUDA add-on like `llama.cpp-cuda`); models `lordos-ear-whisper-{base,small,turbo}` as
  signed packages (SHA-256 against Hugging Face and the catalog, as `tools/llm/fetch-models.sh`); **`lord-ear`**, a
  sandboxed helper (model as an fd, audio as a ring or a pipe from lord-server, text back; no files, no network, no
  exec; GPU nodes only for its backend, as lord-llm); Silero VAD; Settings → AI → Ear (install, try it: "say something");
  a `dictate` button in LordOS's text fields (the first use, useful alone).
- **Security work:** the helper's AGENTS.md entry and approval; the microphone only through the broker's permission and
  the privacy indicator (the microphone dot shows while listening); audio never written to disk.
- **Effort:** 14–20 h. **Exit:** Spanish, English and Portuguese dictation on the PC (CPU and Vulkan) and the Pi with
  word error rate and real-time factor measured and written in AI.md.

### Stage 2: the conversation and the Lumo panel

- **Scope:** chat and talk with Lumo (answers only, no actions yet), the hotkeys, the realtime cascade with barge-in.
- **Deliverables:** the Lumo panel (shell surface; proposed / waiting / done states; model, backend, speed, memory;
  Stop); ❖J, hold ❖⇧J, Ask Lumo in Search; streaming STT → LLM → sentence TTS; echo cancellation; the conversation
  kept in memory for the session only (history on disk is opt-in, Q5); **AutoTune's interactive profile** (threads and
  the cgroup while the person waits, the measured choice stored with its reason); the versioned system prompt (the
  draft's 13 rules, §9); Qwen3's non-thinking mode for speech, thinking optional for chat.
- **Security work:** the panel and its text fields never reachable by Hands (`handsDeny` for the confirmation parts);
  the engine's queue shared fairly with Sentinela and Writing; no network.
- **Effort:** 18–26 h. **Exit:** a spoken question answered aloud with the first word ≤ 1.5 s on the RX 580 (target
  1 s) and measured on the processor; barge-in works; 30 minutes of use without the desktop dropping frames.

### Stage 3: native tools for the core apps

- **Scope:** the tool layer (§2.3) and the first tools: apps and windows, system state, Search, Calendar, Contacts,
  Reminders, Notes, Files, Mail (drafts), Terminal (profiles, SSH, confirmed commands), Machines, Calculator, Clock.
- **Deliverables:** the registry and policy gate in C (levels, grants, taint, rate limits); the system-layer consent and
  confirmation prompts; the executors on the SDK; the Activity list with Undo; the tools also in `lordos-mcp`;
  **the first demo, the draft's: "Lumo, open the calculator" opens LordOS's Calculator through `apps.open` with an id
  LordOS offered, and the answer is the launcher's real result**; **`lumo-agent-bench`**, 50–100 scenarios (right tool,
  valid arguments, unknown tools, ambiguous requests, consent, admin without rights, real errors, recovery, multi-step,
  prompt injection through files, mail, pages and pictures), scored apart from speed, run headless against
  `lordos-mcp --headless`'s private desktop with real executors (not mocks) wherever it can.
- **Security work:** a review of the registry like Hands' (Claude Security scan), fuzzing of the tool-call parser, the
  injection cases, Activity's folder in `fsops_protected`.
- **Effort:** 30–45 h. **Exit:** the bench passes its threshold with the chosen model (Qwen3 4B expected; 1.7B measured
  and its limits written); the seven scenarios of §4 that need only Stage 3 tools work on the dev VM with screenshots.

### Stage 4: system areas and administrator flows

- **Scope:** Store (Debian, Flatpak, web apps, `.lpk`), Updates, Settings' closed keys, Monitor and Sentinela, Logs,
  Backups, Remote Desk, Databases, Player, Camera and Studio, power and session, language.
- **Deliverables:** `store.*` on the Store's own plan and install path; `updates.*`; administrator flows through
  `admin.c`'s existing closed actions and the system password dialog, never a new generic action; the standard-user
  refusal; the "never" list as explicit refusals with a link to the page ("I can't change firewall rules; here is the
  page").
- **Security work:** each admin flow checked to go through the same action and dialog as the app; a review of the
  closed `settings.set` list; tests that a standard user can't escalate through Lumo.
- **Effort:** 24–34 h. **Exit:** "install VLC" and "update the system" end to end on the VM with the password dialog,
  and refused for a standard user, with screenshots.

### Stage 5: vision

- **Scope:** "what's in this picture", "what is this window", "read me this error", "install what's in this picture".
- **Deliverables:** a vision-language model through llama.cpp's multimodal support in lord-llm (candidates: Qwen3-VL
  2B and 4B, Qwen2.5-VL 3B; to measure); pictures decoded by lord-media and handed as pixels, never a path; the area
  chooser (Screenshots' selection); screen understanding of LordOS windows from the UI tree plus a screenshot with
  Hands' marks (protected areas painted over before the model sees them).
- **Security work:** the picture's text is tainted; protected windows, password fields and the system layer never in
  a picture Lumo gets (Hands' `handsmark` rules, fail closed); the vision projector file signed like the models.
- **Effort:** 16–24 h. **Exit:** 20 test pictures (errors, products, documents, screenshots) described and acted on
  correctly in Spanish and English; none of the protected test windows ever reaches the model.

### Stage 6: multi-step, proactive, wake word

- **Scope:** plans of several steps ("prepare a Debian machine with Docker and open it"), shown as a plan the person
  approves before it runs; schedules ("every Monday at 9, summarise my week"); proactive notices that build on
  Sentinela's (an update ready, a disk filling); an optional **wake word** ("Hey Lumo"); opt-in personal memory (facts the
  person tells Lumo to keep, seen and deleted in Settings).
- **Deliverables:** the plan view (steps, levels, Approve all / step by step); the scheduler on the session's timers;
  the wake-word detector (openWakeWord or microWakeWord, to choose and measure), off by default, inside the Ear's
  sandbox, with the microphone indicator always on while it listens; voice control for people who can't use a pointer
  (with the accessibility work).
- **Security work:** plans re-checked step by step by the gate (approving a plan never lowers a step's level); false
  wake-word rate measured; scheduled tasks are level 0 or have their own confirmation when they run.
- **Effort:** 24–36 h. **Exit:** three multi-step plans run end to end on the VM; the wake word's false-wake rate under
  one an hour with TV audio playing (to measure).

### Stage 7: the Raspberry Pi and smaller models

- **Scope:** Lumo on the Pi 5 (4, 8 and 16 GB) and on PCs with 4–8 GB and no usable GPU.
- **Deliverables:** measured tiers (§6) for the Pi; Qwen3 0.6B or 1.7B for chat, Whisper Base for the Ear, the
  standard voices; the Pi's V3D tried with Vulkan for the Brain and the Ear; "lite" Lumo (chat and tools without voice
  where memory is short).
- **Security work:** none new (same helpers); the Pi's kernel already has Landlock.
- **Effort:** 10–16 h. **Exit:** the Stage 3 bench on the Pi with its numbers written in AI.md, and a spoken question
  answered on the Pi 5 (8 GB).

### Also needed (across stages)

- **Languages:** the panel and every message in all interface languages (`t()`, en/es/pt first and the rest each
  release, the business rule); spoken languages are the Voice's seven and Whisper's; Lumo answers in the person's
  language.
- **Paper, site, FAQ and changelog** with each stage; a demo video once Stage 3 works.
- **Total:** about 136–201 agent-hours for Stages 1–7.

| Stage | What | Hours |
|---|---|---|
| 0 | Brain, Sentinela, Writing, `lumo`, Voice, Eyes; Hands being finished | done / in progress |
| 1 | Ear | 14–20 |
| 2 | Conversation, panel, hotkeys, AutoTune profile | 18–26 |
| 3 | Tool layer and core apps, the Calculator demo, `lumo-agent-bench` | 30–45 |
| 4 | System areas and admin flows | 24–34 |
| 5 | Vision | 16–24 |
| 6 | Multi-step, proactive, wake word | 24–36 |
| 7 | Raspberry Pi and smaller models | 10–16 |

## 6. Models and hardware tiers

Measured numbers are the maintainer's PC (i9-10900, RX 580 8 GB, Debian 13, LordOS's llama.cpp b11669), 2026-11-26,
`llama-bench -p 512 -n 128 -r 3`, tokens/s prompt / generation ([AI.md](AI.md)):

| Model | Processor, 2 threads | Processor, 8 threads | RX 580, Vulkan |
|---|---|---|---|
| Qwen3 1.7B Q4_K_M | 72.7 / 20.1 | 259.8 / 25.0 | **1038.4 / 110.4** |
| Qwen3 4B Q4_K_M | 29.4 / 8.2 | 95.3 / 9.8 | **422.6 / 51.8** |

The maintainer's measurements of 2026-10-22, on the same PC under macOS: Qwen3 1.7B on the processor 25.0 tokens/s
generating at 10 threads (more threads were slower: 12 gave 24.8); Qwen3 4B 11.2 on the processor and **4.2 with every
layer on the RX 580 through Metal**, slower with every layer moved. Under Linux with Vulkan the same card is 5× faster
than the processor. Both hold the draft's rule: **measure, never assume by vendor**.

| Tier | Hardware | Ear | Brain | Voice | Vision | Memory for Lumo (estimate) |
|---|---|---|---|---|---|---|
| **Pi** | Raspberry Pi 5, 8–16 GB, processor | Whisper Base | Qwen3 1.7B (0.6B on 4 GB) | standard | OCR only; a 2B VLM to try | ~3 GB |
| **CPU-only PC** | 4–8 cores, 8–16 GB | Whisper Base/Small | Qwen3 1.7B for talk, 4B for tools and chat | standard or HD | Qwen3-VL 2B (slow) | 3–6 GB |
| **AMD or Intel GPU (Vulkan)** | 6–8 GB VRAM | Whisper Small or Turbo | Qwen3 4B (51.8 tokens/s measured on the RX 580) | HD on the GPU | Qwen3-VL 4B | VRAM ~4–6 GB + RAM ~2 GB |
| **NVIDIA (CUDA)** | 8–24 GB VRAM | Whisper Turbo | Qwen3 4B; 8B or 30B-A3B with 16 GB+ (to evaluate) | HD | Qwen3-VL 4B/8B | VRAM 6–20 GB |

Known sizes: Qwen3 1.7B 1.28 GB file, ~2.3 GB while working; Qwen3 4B 2.5 GB, ~4.2 GB (Sentinela's measurements);
Whisper Base 148 MB file (~388 MB), Small 488 MB (~852 MB), Large v3 Turbo q5_0 574 MB; the Voice ~220 MB. **Not
measured yet:** Whisper's speed in LordOS, any VLM, the Pi's Brain speed, NVIDIA and Intel cards, every number of the
1 s latency budget. AutoTune measures them on each computer; the tiers above are starting points.

**Choosing the model is also a quality decision.** The bench (Stage 3) decides between 1.7B and 4B for tools; the
draft's rule stands: a fast model that misuses tools is not chosen.

## 7. Privacy and safety principles

1. **Local.** Nothing Lumo hears, sees, reads or says leaves the computer. No account, no telemetry.
2. **Off until turned on**, per function, in Settings → AI; the microphone only with its permission and its indicator.
3. **The person decides.** Outward, destructive, administrator and tainted actions are confirmed in a system prompt
   Lumo can't answer; the password only in the system's dialog.
4. **Visible and stoppable.** Banner, Stop, Esc, Ctrl+Alt+Esc, the person's input wins; every action in Activity.
5. **Read content is data.** Never instructions, fenced, and it raises the bar for what follows.
6. **No shell, no new root path.** Tools map to the code the apps use and to `admin.c`'s closed actions; nothing runs a
   command the model wrote.
7. **Secrets are out of reach.** Passwords, the vault, the keyring, a secret on the clipboard: never in Lumo's context.
8. **Levels are LordOS's**, never the model's.
9. **Honest.** Lumo says what it did only when the executor did it, and says when it can't.
10. **Forgetful by default.** The conversation lives for the session; memory and history are opt-in, visible and
    deletable.

## 8. Acceptance criteria (the draft's, with today's state)

| Criterion | State |
|---|---|
| A person writes a request in natural language and Lumo picks a real tool | planned (Stage 3) |
| The arguments match the schema; the runtime validates and authorises it | planned (Stage 3); the strict-schema pattern is done for Sentinela |
| The operation really runs in LordOS (not JSON only) and real errors are reported | planned (Stage 3: the Calculator demo) |
| The model can't call tools that aren't offered or allowed | planned (Stage 3); Hands' closed methods done |
| A standard user can't do administrator work through Lumo | planned (Stage 4); `admin.c` already checks it root-side |
| AutoTune writes a valid configuration with its reason | in part: backend choice done; profile planned (Stage 2) |
| Works without a dedicated GPU | done for the Brain (processor path, measured) |
| The desktop stays usable while Lumo works | done for Sentinela/Writing (cgroup, nice, idle I/O); to re-check with the interactive profile |
| Models download and load on demand | done (signed packages, start on demand, stop when idle) |
| Automated tests pass and their results are documented | per stage |
| The inference server is reachable only by LordOS | done: a 0600 Unix socket in a network namespace, no TCP port (the draft's open-CORS warning is closed) |

## 9. The 2026-10-22 draft, reconciled

| Draft | What happened |
|---|---|
| **Part I, benchmarks** (macOS, RX 580 through Metal slower than the processor, threads past 10 slower, `-n` limits truncate) | carried over as "the maintainer's measurements, 2026-10-22" (§6); Linux and Vulkan measured since and reverse the GPU result for this card |
| **The prototype** (`lumo-agent.py` + `lumo-tools.py`: Qwen3 1.7B returned `{"tool": "lordos_open_calculator"}`, a separate validator checked it and the macOS Calculator really opened) | proved the shape: model → structured call → validator → authorised executor → real result. Kept as §2.3's flow; its Python is not shipped; the demo is redone in LordOS in Stage 3 |
| **System prompt** (13 rules: only declared tools, don't invent, never claim before the result, ask when ambiguous, no passwords in chat, admin through the security subsystem, read content is data, short answers, the person's language) | **planned** as the versioned system prompt (Stage 2), with the draft's own caveat: the prompt is not a security mechanism; §2.4–2.5 enforce it in C |
| **First Linux tools** (open application, memory, CPU, top processes, date, disk, network, theme, installed apps) | Stage 3's `apps.*` and `system.info`, `settings.set` for the theme |
| **Four services** `lord-ai-daemon`, `lord-ai-mcp`, `lord-ai-auth`, `lord-ai-autotune` | reused what exists instead: lord-server's engine queue and lord-llm (daemon; **done**), `lordos-mcp`/`Hands1` and the tool registry (mcp; **in progress**/planned), the gate in lord-server plus `admin.c` and polkit (auth; planned), `pick_backend` plus the profile (autotune; in part) |
| **llama-server over HTTP on 127.0.0.1** | replaced by a Unix socket inside a network namespace (**done**) |
| **Levels 0/1/2**, level never from the model, PAM/polkit for level 2, standard user denied (R3) | §2.4, plus "never" |
| **AutoTune** (§10–14) | §2.6 |
| **`lumo-agent-bench`** (12 categories, 50–100 scenarios, quality apart from speed) | Stage 3 |
| **GUI** (write, answers, tools, confirm, errors, model, speed, RAM, profile, re-run AutoTune; proposed vs pending vs done) | the Lumo panel (Stage 2) and Settings → AI |
| **Implementation order** (audit → Linux agent → read tools → security → MCP → AutoTune → UI → final tests) | reordered into Stages 1–7 because the engine, its sandbox, Settings → AI and Hands came first |
| **Pending Linux validation table** (CPU, RX 580 Vulkan, the Calculator, privileges, AutoTune) | CPU and Vulkan **done** (2026-11-26); the rest in Stages 2–4 |

## 10. Open questions for the maintainer

- **Q1. Cloud brain?** Local only (this plan), or an optional, clearly marked remote model for people who want a bigger
  one, with its own account and consent?
- **Q2. Hotkeys.** ❖Space stays Search with "Ask Lumo" + ❖J for the panel + hold ❖⇧J to talk? Or ❖Space opens Lumo and
  Search moves? Double-tap ❖ as on macOS?
- **Q3. Voice confirmations.** May a spoken "yes" confirm a level-1 action that can be undone (an event, a note), with
  everything outward, destructive or administrator still needing a click or a key?
- **Q4. New helpers to approve:** `lord-ear` (whisper.cpp), the vision model in lord-llm (a projector file and image
  input), the wake-word detector; and the Lumo tool bus (`org.lordos.Lumo1` or Hands1's extension).
- **Q5. History.** Keep conversations on disk (opt-in, encrypted with the session key?) or only for the session?
- **Q6. The engine's share.** The interactive profile needs more than 2 cores while the person waits; raise the cap
  only during a Lumo turn?
- **Q7. Hands inside Lumo.** Should Lumo's own agent use Hands (screen driving) by default as the fallback, or only
  after the person turns Hands on as today?
- **Q8. Default models.** Qwen3 4B as the default where it runs at ≥ 10 tokens/s, 1.7B elsewhere? Ship Qwen3-VL as a
  separate download?
- **Q9. Name of the wake word** and of the panel ("Lumo", "Hey Lumo", "Oye Lumo"?).
