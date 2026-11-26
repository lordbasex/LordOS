# Lumo, the intelligence of LordOS: architecture and staged plan

Spanish version: [lumo-es.md](lumo-es.md). Both files say the same thing; change them together.

## 0. Status and how to use this document

- **What this is.** The single, definitive design for Lumo. It replaces `docs/LUMO.md` (2026-11-26, first version) and
  unifies three sources: the maintainer's draft of 2026-10-22 ("LordOS AI / Lumo + AutoTune"), the maintainer's draft of
  2026-11-26 written with ChatGPT ("Lumo — Visión, anatomía digital y arquitectura cognitiva"; both drafts are kept
  outside the repository), and a read of the code on 2026-11-26 (branch `test/ws168`, which carries `feat/hands` and the
  ws167 line). Paths and line numbers below are from that branch.
- **Nothing here is built unless §2 says so.** Every new helper, bus, admin action or exception still needs the
  maintainer's security approval and an `AGENTS.md` entry before code.
- **Every decision is marked:**
  - **Approved**: the maintainer said yes (date given).
  - **Proposed**: this document's recommendation, waiting for a yes.
  - **Open**: a choice for the maintainer, listed in §10 with options.
- **How to work from it.** Each stage in §8 has its scope, files, tests and exit check. An agent starts a stage only
  after the maintainer approves it and its open decisions. A stage that changes what this document says updates both
  files in the same commit.
- The latest release is 0.8.9.6.1. Lumo's assistant is **in development**; the pieces in §2 marked "implemented" ship.

Related: [AI.md](AI.md) (Settings → AI, the Brain on the GPU, Writing, the `lumo` command), [SENTINELA.md](SENTINELA.md)
(lord-llm's sandbox), [HANDS.md](HANDS.md) (`lordos-mcp`, `org.lordos.Hands1`), [VOICE.md](VOICE.md),
[SPELLING.md](SPELLING.md), [VIRTUALIZATION.md](VIRTUALIZATION.md) (Machines' own MCP server), [ROADMAP.md](ROADMAP.md).

## Contents

1. Vision and identity
2. What exists today, with evidence
3. The 2026-11-26 draft: what holds and what changes
4. Target architecture
5. Security model and threats
6. Capability matrix
7. Models, hardware tiers and costs
8. Staged plan
9. Metrics
10. Open decisions for the maintainer
11. Appendix: both drafts reconciled section by section

---

## 1. Vision and identity

Lumo is the intelligence of the whole operating system: anything LordOS can do, and anything its native apps can do, a
person can ask Lumo for in their own words, by text, by voice or by showing it something. It perceives the state of the
computer, explains it, acts when asked and warns when something needs attention.

**Inspiration, not imitation.** J.A.R.V.I.S. is a concept only: an intelligence that lives in its environment, notices
events, talks and acts under a person's instructions. Lumo takes none of its name, look, voice or personality. Lumo does
not copy Apple Intelligence, Siri or Copilot either.

**Identity (Proposed).**

- **Name: "Lumo"**, never "Lumo Intelligence". The mascot is the face (`sdk/mascot.js`, poses in
  [LORDOS-BRAND.md](LORDOS-BRAND.md)).
- **Metaphor: a digital organism.** The UI may say Ear, Brain, Voice, Eyes and Hands **only where each name is one real
  piece of software** (§4.1). Memory, Pulse, Nerves, Instinct and Time stay design words: they are modules, not things
  the person turns on. Lumo is not alive and never says it feels.
- **Lines from the draft** ("Your computer. Its senses. Your control.", "Perceives. Understands. Remembers. Acts.
  Protects.") are candidates for the site, not decided brand.

**What makes Lumo LordOS's own:**

- **Local.** The Ear, the Brain, the Voice and the Eyes run on the computer. The engine has no network
  (lord-llm's network namespace and Landlock). A cloud brain is open decision D1.
- **Private.** Lumo sees only what a tool hands it, through the same rules as the apps. Never a password, the vault,
  the keyring or a secret on the clipboard.
- **Under the person's control.** Off until turned on. Every action visible while it happens, stoppable with one key,
  written in an activity list. Anything outward, destructive or administrative is confirmed in a prompt Lumo can't
  answer. Administrator work asks for the person's password in the system's own dialog (§5.6).
- **Native tools first, the screen second.** Lumo calls typed tools that run the same code as the apps' buttons. Driving
  the screen with Hands is the fallback for what has no tool, such as Linux apps and pages inside web apps.
- **Models are packages.** Chosen by hardware, installed and removed in Settings → AI, swapped without changing Lumo.
- **Coverage is functional, never unlimited.** "Lumo can do everything" means every subsystem has tools with a known
  risk class (§6), not that Lumo has root or a shell.

### Ways in (Proposed; hotkeys are open decision D7)

| Way | How |
|---|---|
| **Type** | a hotkey opens the **Lumo panel** over the desktop; ❖Space (Search) gets an "Ask Lumo" row |
| **Talk** | hold a key to talk; a tap toggles hands-free listening; the wake word "Hola Lumo" comes last (Stage 7) |
| **Show** | drop or paste a picture on the panel, or choose an area of the screen with Screenshots' selection |

The panel is the shell's own surface, like Writing's panel (`sdk/writing.jsx`), never an app. It shows the
conversation, what Lumo proposes, what waits for the person and what was done (three looks), the model and where it
runs, and a Stop button. A small Lumo next to the clock shows listening, thinking, speaking and acting.

## 2. What exists today, with evidence

States: **implemented** (code runs), **partial**, **planned** (only UI text, a catalog entry or a doc), **absent**.

### 2.1 The organs

| Organ | State | What the code does | Evidence |
|---|---|---|---|
| **Brain** | implemented for one-shot jobs | `llama-server` (llama.cpp) started by lord-server through **lord-llm** (nice 15, SCHED_BATCH, idle I/O, the `lordos-sentinela.scope` cgroup, user and network namespaces, Landlock, seccomp), listening only on a 0600 Unix socket; stopped 120 s after its last answer. Backends: processor, Vulkan, CUDA, with fallback. Threads: Automatic = half the cores, at most 16. Two models: Qwen3 1.7B and 4B. | `server/src/llm/engine.c:493-561` (`spawn_engine`), `server/src/llm/launcher.c`, `server/src/llm/llmjail.c`, `engine.h:21` (`LLM_IDLE_MS`), `engine.c:547,661,685` (backend), `sdk/sentinela.js:79-101`, `sdk/llmcatalog.js:12-25` |
| Brain: conversation, tools | **absent** | Each request is one system message plus one user message with a fixed JSON schema; `cache_prompt` is false. No multi-turn, no `tools`, no streaming to the shell. | `engine.c:636-645` (`request_body`), `server/src/llm/writing.h` |
| Brain: callers | implemented | Sentinela (`analyze`, `investigate`), Writing ✨ AI (Correct, Improve, Shorter, Translate), translation, the `lumo` command over D-Bus `org.lordos.Writing1`. | `sdk/sentinela.js:284,330,494`, `sdk/writing.jsx:58`, `server/src/cli/lumo.c`, `server/src/ui/writebus.c` |
| **Ear** | planned | No speech-to-text, no voice-activity detection, no wake word. `pieceReady('ear')` is hard-coded false. A `whisper.cpp` Store recipe exists, but nothing in LordOS calls it. The microphone path exists (PipeWire capture in lord-server, the broker's microphone permission) and is used by Recorder and screen recording. | `sdk/aistore.js:49,166`, `apt/recipes/whisper.cpp/build.sh`, `server/src/media/maudio.c:83` (`lmp_record`), `server/src/ui/js_media.c:741` |
| **Voice** | implemented | Kyutai Pocket TTS on audio.cpp in the sandboxed **lord-tts** (not Piper): `lord.voice.speak` → `lord-say` → `lord-tts` → `pw-cat`. "Speech ▸ Start speaking" and ❖Esc read the selection. | `server/src/doc/h_tts.c`, `server/src/ui/js_voice.c:67`, `server/src/tts/speak.c`, `sdk/voice.js:234`, `sdk/shortcuts.js:119` |
| **Eyes** | partial: text only | Tesseract OCR in the sandboxed **lord-ocr**, used by Screenshots' "copy text". **The "35 vision models" in Settings are 35 Tesseract language packs.** No model that understands pictures (no VLM, no mmproj). Screenshots taken through Hands go to the external agent; nothing local looks at them. | `server/src/doc/h_ocr.c`, `sdk/media.js:135`, `sdk/aistore.js:64` (`OCR_LANGS`), `server/src/hands/mcp.c` |
| **Image** | planned | Two Real-ESRGAN entries, facts only; a static comparison picture. No upscaling or generation code. Not one of the five pieces. | `sdk/aistore.js:55`, `apps/settings/AI.jsx:423` |
| **Hands** | implemented for external agents | `lordos-mcp` (stdio MCP server, libc only) → session D-Bus `org.lordos.Hands1` → lord-server. 11 MCP tools; `computer` has 13 actions. Consent per connection, banner with Stop, Ctrl+Alt+Esc, a pause of 3 s on the person's input, refusals for person-only surfaces, rate limits, and, on `feat/hands-cursor`, the visible agent cursor with human and machine motion. **There is no Lumo agent using it**: the only trace is a comment. | `server/src/cli/lordosmcp.c`, `server/src/hands/mcp.c`, `server/src/hands/hands.c`, `server/src/ui/handsbus.c`, `sdk/hands.jsx`, `sdk/handsdeny.js`, `lordosmcp.c:1` |
| **Memory** | absent | No conversation history, preference store, embeddings or index. Every LLM job is stateless. **SQLite is not a dependency** (only WebKit's own cookie store). `sdk/windowmemory.js` is window positions. | `engine.c:645`, `sdk/windowmemory.js` |
| **Lumo panel / hotkey** | absent | The mascot is a static image with poses. No chat window, no hotkey to talk. | `sdk/mascot.js:47` |

### 2.2 Settings → AI says more than the code does

These are bugs to fix in Stage 0, not design questions:

1. **"Hablar con Lumo" is a dead button.** `canTalk` needs the Ear, which is always false, so the button is always
   disabled, and its `onClick` is empty. (`sdk/aistore.js:177`, `apps/settings/AI.jsx:225`)
2. **The Hands piece shows ✓ always**, even with the Hands switch off. (`sdk/aistore.js:164`)
3. **The "talk soon" text names the wrong gap.** It says the Ear and "las Manos (el agente)" are missing. Hands exist;
   what is missing is **Lumo's own agent**, a local loop that lets the Brain call tools, plus the Ear. (`settings.json`
   key `aiStore.lumo.talkSoon`)
4. **"Vision: 35 models"** are OCR languages. They should say "35 reading languages (OCR)".
5. **The eight "Coming soon" functions** (Notes, Programs, Logs, Files, Apps and windows, Machines, Settings, System)
   are labels only; none is wired. Only `hands`, `writing` and `sentinela` have views. (`sdk/aistore.js:39`,
   `AI.jsx:943-1003`)
6. The mascot ignores the Ear in its pose, so Lumo can wave while it can't talk. `AI.jsx:3-5` still says only Sentinela
   works.
7. Screenshots uses its own fixed OCR language list (`apps/screenshots/ocr.js`), not the packs installed in Settings.

### 2.3 Nerves, Pulse, Time, Orientation, permissions

| Area | State | What exists | Evidence |
|---|---|---|---|
| **Events** | partial | About 30 separate server→JS callbacks (`__lordHw`, `__lordNet`, `__lordDisks`, `__lordBackup`, `__lordLogs`, `__lordVm`, `__lordWm`, …) dispatched from the main poll loop. The closest thing to a bus is `hw_emit(kind, json)`: power and battery, idle and lock, Bluetooth, polkit prompts, tray icons, Linux notifications, media players, cameras plugged in or out, web apps restarted. **Missing:** a generic USB hotplug event (the uevent parser knows DRM, power, backlight and video), finished downloads (lord-web notifies by itself), Linux apps that stop answering (only logged). Notification history is 50 entries in memory. | `server/src/main.c:4007-4073`, `server/src/ui/js.c:1441-1783`, `server/src/hw/hw.c:34`, `sdk/hardware.jsx:880-916`, `server/src/hw/uevent.h:8`, `server/src/wl/wl.c:4179-4190`, `sdk/notify.js:27` |
| **D-Bus** | implemented | Closed, typed interfaces: Hands1, Writing1, WebApps1, the portals, Notifications, StatusNotifierWatcher. | `server/src/ui/handsbus.c`, `writebus.c`, `portal.c` |
| **Pulse** | implemented, on demand | `mon.c` samples 4×/s only while Monitor asks and sleeps after 3 s; GPU about 1×/s only on the GPU tab (NVIDIA through the sandboxed lord-nvgpu); lord-fand `STATUS`; traffic and battery history; disk temperatures every 30 s; the process list every 10 s while Sentinela is on. **Idle cost is close to zero.** | `server/src/monitor/mon.c`, `gpustat.c`, `nvgpu.c`, `server/src/fan/fand.c`, `sdk/diskwatch.js` |
| **Instinct** | implemented, off by default | Sentinela: five deterministic rules in JS (sustained CPU, growing memory, imitating a system program, deleted or replaced program, new autostart entry). The rule always decides; the model only explains and may raise an alert, never lower it; skipped on battery; actions only on the person's click. | `sdk/sentinela.js`, `sdk/sentinelamodel.js`, [SENTINELA.md](SENTINELA.md) |
| **Time** | partial | Three schedulers, all inside the session: Clock alarms (a suspend-safe `setTimeout` chain), Calendar and Reminders alarms fetched from lord-maild, Backups' hourly/daily/weekly scheduler in C. No general routine API. Nothing runs while logged out. | `sdk/alarms.js`, `sdk/calendar.js:134`, `server/src/backup/backup.c` |
| **Orientation** | partial | `windows` store and `wm` (open, focus, move, snap), desktops, per-connector displays; Hands' `windows_context` gives id, app, title, display, focus and frame but **not the desktop**. No single device inventory. | `sdk/windows.js:90-128`, `runtime/index.js:23-35`, `server/src/ui/js_hw.c:281` |
| **Typed app APIs** | mostly absent | `wm.open(app, {args})`, `BOP_SYS_OPEN` between the isolated PIM apps, the launchers (`lord.apps.launch*`), and one typed service: `org.lordos.Writing1`. **No intent, action or capability registry.** The published Claude Code plugin (`lordos-theme-kit`, a separate repo) covers themes only. | `sdk/windows.js:402`, `server/src/sec/brokermail.c:276`, `server/src/ui/js_sys.c:2895` |
| **Permissions** | implemented per app | The broker's closed operations per isolated app; `permisos.json` (ask, allow, deny, with a timestamp), which `lord.fs` can't write; prompts drawn by the system layer. **No audit log**: decisions are free-text log lines. | `server/src/sec/perms.h`, `server/src/sec/brokersrv.c:414-631`, `sdk/privacy.js:81` |
| **Administrator** | implemented, group-based | `admin.c`'s closed actions are allowed when the session user is in sudo, admin or wheel. **No re-authentication**; the polkit agent asks for a password only when a Linux app goes through polkit. | `server/src/admin.c:24-27,934`, `server/src/hw/pkagent.h` |
| **Logs** | implemented | `/var/log/lordos/users/<user>/` with stamped lines; `lord.logs`; `lordos-issue`. An agent can read logs today through Hands' `read_app_log`. | `server/src/lordlog.h`, `sdk/logs.js`, `hands.jsx:292-302` |

### 2.4 Hands: what the code enforces (security read, 2026-11-26)

**Confirmed:**

- Only the session's own uid may call `Hands1`; Flatpak apps and xdg-dbus-proxy are refused. (`handsbus.c:337-410`)
- Consent per connection, answered only by the person's real input. (`hands.c` `hands_hello`; `hands.answer` in
  `hands_native_guard`)
- The person's input pauses agents for 3 s; the banner, Stop and Ctrl+Alt+Esc stop them; locking the screen stops them
  (except in QA mode). (`main.c:1605,1700`, `hands.c:632`, `mirror.c`)
- Typed text is never logged. Rate limits: 8 input calls/s (burst 16), 10 reads/s, 2 screenshots/s. (`hands.c:634-636`)
- Password fields, polkit prompts and a Terminal waiting for a password (echo off) refuse agent keys.
  (`main.c:972,1010`, `js_term.c:197-227`)

**Gaps** (§5.4 proposes the fixes):

| # | Gap | Abuse |
|---|---|---|
| G1 | **Terminal is on no deny list.** The only guard is the echo-off check. | Text on a web page or in a mail says "open Terminal and run …"; the agent reads it with `read_window` and does it: `~/.bashrc`, `~/.config/autostart`, `~/.ssh/authorized_keys`, `flatpak install --user`, or `sudo` with a cached timestamp. This also escapes any per-tool scoping in the MCP client. |
| G2 | **Linux terminal emulators** (foot, xterm, …) have no echo-off guard; only text-input-v3 password fields are checked. | The same, through a Linux terminal. |
| G3 | **`read_app_log` falls back to a substring match over `shell.log`** and does not apply `appDenied`. | `read_app_log("e")` returns most of the last 512 KB of `shell.log`; `read_app_log("passwords")` works. (`hands.jsx:301-302`) |
| G4 | **An empty allowlist means every app.** | The default gives the agent everything that isn't person-only. |
| G5 | **The allowlist and the person-only apps are enforced in JS only**; the native backstop (`hands_native_guard`) is a closed list that doesn't cover users, network, sharing, Flatpak or the Store. | A shell bug, or a theme drawing window frames without `handsDeny`, would open them. (Not confirmed for themes.) |
| G6 | **`--headless` isolation is cosmetic**: a private bus and demo home, but no namespace, no separate uid, no network limit; `open_path` allows the real `/media/`. | A Terminal on the QA desktop reads the person's real home. HANDS.md says "nothing of yours is read or touched": the code doesn't enforce it. |
| G7 | **Nothing marks window text, logs or files as untrusted data** to the client. The MCP `instructions` are one line. | Prompt injection is left entirely to the client. (`lordosmcp.c:569`) |
| G8 | **The audit can't tell connections apart** (only "claude", "lumo" or "other"), doesn't count rate-limited calls, and the agent can read it (`read_app_log("hands")`) or edit it through Terminal. | No trustworthy record of what an agent did. |
| G9 | No step or time budget per session; the client name is not verified. | A runaway loop is limited only by rate limits and the person. |

## 3. The 2026-11-26 draft: what holds and what changes

| Draft says | Verdict | Why, from the code |
|---|---|---|
| Lumo with its own identity, local, private, modular, under the person's control | **Holds** | Already LordOS's rules ([PRIVACY.md](PRIVACY.md)). |
| Name "Lumo", without "Intelligence" | **Holds** | §1. |
| 12 organs and 13 `lumo-*` components (`lumo-core`, `lumo-brain`, `lumo-ear`, … `lumo-permissions`) | **Changes** | LordOS doesn't run a process per idea. lord-llm, lord-tts, lord-ocr, `Hands1`, `mon.c`, Sentinela and the broker already exist. **One orchestrator plus the existing helpers**; organs are modules (`sdk/lumo/*`), not daemons. One new helper only: **lord-ear** (§4.1). |
| "Nerves": a bus that normalizes and distributes events | **Changes** | Not a new daemon: an **SDK event hub** over the existing callbacks (`hw_emit`, `__lordNet`, …), plus the three missing sources (USB, downloads, Linux app hangs). Rules filter; the Brain sees only what a rule passes (§4.5). |
| "Pulse" telemetry | **Holds, reuse** | `mon.c`, `gpustat`, lord-fand, battery and traffic history exist and cost nothing at idle. No second sampler. |
| "Instinct" = Sentinela extended | **Holds** | Its pattern (rules decide, the model explains, can raise but not lower) becomes the rule for every proactive notice. |
| Memory: six kinds, SQLite and vector search as options | **Changes** | Three kinds are enough (§4.6). Not SQLite or embeddings now: small JSON files in a protected folder, read whole. Embeddings only if a measurement shows the need. |
| Six autonomy levels (Observer … Supervised administrator) | **Changes** | A ladder of modes can't express "may make notes alone but always asks before sending mail". Replaced by **risk classes per tool** (§5.2) plus one person-facing setting, "How much may Lumo do alone?" |
| Native control first, visual control as a complement; reuse `lordos-mcp`; MCP doesn't replace planning or permissions | **Holds, made concrete** | A **typed tool registry** with a read/act/verify/undo contract (§4.3); Hands is the fallback. |
| "Executive functions": perceive → understand → plan → check permissions → act → verify → report | **Holds** | §4.4, with budgets, cancellation and "never claim success before the executor says so". |
| Senses: vision, hearing, touch, interoception, proprioception, connectivity, time | **Holds as a checklist** | Mapped to real sources in §6. Smell and taste: dropped. |
| Whisper local as the Ear | **Holds, specified** | whisper.cpp (shares ggml with llama.cpp and audio.cpp, runs on CPU, Vulkan and CUDA, arm64) in a sandboxed helper; push-to-talk before the wake word. |
| Order: Ear → conversation → memory → nerves → pulse → native control → agent → proactive | **Changes** | Security first (Hands hardening, Stage 0), then a **text vertical slice** with tools, because a voice without tools is a talking chatbot and tools are the hard, risky part. The Ear comes third (§8). |
| Security transversal from the start; vertical flow first | **Holds** | That is why Stage 0 is security and Stage 1 is a full text flow. |
| "Empty allowlist = all apps: review it" | **Confirmed gap** | G4, open decision D5. |
| "Manos activated vs. 'the agent is missing'" | **Resolved** | §2.2 item 3: Hands exist for external agents; Lumo's own agent doesn't. |
| "50 models, 10 installed" in the catalog | **Corrected** | 35 of the 50 are OCR languages; 2 are image models that don't run. |
| Administrator through typed actions with human authentication in the system's dialog; never permanent root | **Holds, with a gap** | Typed actions exist (`admin.c`); **human authentication does not** for LordOS's own actions (group membership only). §5.6. |

## 4. Target architecture

### 4.1 The pieces and where they run

```mermaid
flowchart TD
    P[Person: keys, voice, pictures] --> UI[Lumo panel and confirmations<br/>shell system layer]
    UI --> O[Orchestrator<br/>sdk/lumo/* in the shell]
    O -->|chat + tool schemas| E[engine.c → lord-llm → llama-server<br/>Brain, no network]
    O -->|speech| EAR[lord-ear, whisper.cpp<br/>proposed, sandboxed]
    O -->|sentences| TTS[lord-tts<br/>Voice]
    O -->|pixels| OCR[lord-ocr<br/>Eyes]
    O --> G[Policy gate in lord-server, C<br/>risk class, grants, taint, budget]
    G -->|confirmation needed| UI
    G --> R[Tool registry: typed executors<br/>same SDK code as the apps' buttons]
    G --> H[Hands1: screen fallback<br/>client kind lumo]
    R --> A[admin.c closed actions<br/>+ password dialog]
    N[Event hub over hw_emit and the js_*_event callbacks] --> RULES[Rules, Sentinela pattern]
    RULES --> O
    G --> AUD[Activity and audit log<br/>protected folder]
    O --> MEM[Memory<br/>~/.local/share/lordos/lumo]
```

| Piece | Where | New or reused | State |
|---|---|---|---|
| **Panel and confirmations** | shell, system layer (z ≥ 100), like `HandsPrompt` | new UI, reused pattern | Proposed |
| **Orchestrator** | shell JS, `sdk/lumo/*`: conversation state, prompt assembly, the tool loop, sentence splitting for the Voice; the logic in pure model files with node tests (like `sdk/handsmodel.js`) | new | Proposed (D2) |
| **Brain** | `engine.c` gains a **chat request kind**: several turns, the tool schemas, grammar-constrained tool calls, streaming tokens, `cache_prompt` for Lumo's slot, cancel | extended | Proposed |
| **Policy gate** | lord-server, C (`server/src/lumo/`): each tool's risk class, argument checks, grants, taint, budget, rate limits; the confirmation answered only by real input (as `hands.answer`) | new | Proposed |
| **Tool registry** | declarations in C (name, schema, risk class, verify, undo), executors in the SDK (the apps' own code paths) | new | Proposed |
| **Hands** | `Hands1` with client kind `lumo` (already in Hands' log words) | reused | implemented |
| **Ear** | **lord-ear**, a new sandboxed helper: whisper.cpp and Silero VAD; model and audio as fds, text back; no files, network or exec; GPU nodes only for its backend, as lord-llm | new helper | Proposed, **needs AGENTS.md approval** (D3) |
| **Voice** | lord-tts, sentence by sentence | reused | implemented |
| **Eyes** | lord-ocr now; a vision model later through llama.cpp's mmproj inside the same lord-llm jail | reused, extended | OCR implemented; VLM Proposed |
| **Pulse** | `mon.c` watch modes, `lord.power.*`, `gpustat`, lord-fand `STATUS` | reused | implemented |
| **Event hub** | SDK: one `subscribe(kind, fn)` over the existing callbacks, plus three sources added in C | extended | Proposed |
| **Time** | `sdk/alarms.js` generalized into a routines API (suspend-safe, in the session) | extended | Proposed |
| **Memory** | `~/.local/share/lordos/lumo/`, added to `fsops_protected` | new | Proposed |
| **Activity and audit** | an append-only per-user log of every Lumo and Hands action and confirmation, in a folder `lord.fs` can't write | new | Proposed |

**Why the orchestrator runs in the shell (Proposed; D2).**

- Its tools are the SDK's functions, which live in the shell. A separate `lord-lumo` process would need a new RPC
  surface to reach them and would duplicate the broker's and Hands' checks.
- The shell already owns the system layer, where confirmations must be drawn.
- The risk is that JS decides alone. That is why **the gate is in C**: the risk class, the confirmation and the audit
  are lord-server's, and the orchestrator can't skip them, exactly as Hands' native guards backstop the shell.
- The alternative, a sandboxed `lord-lumo` process, isolates the orchestrator from a shell bug, but gives no extra
  safety while the executors run in the shell anyway. Revisit if Lumo gains tools that run outside the session.

**The Settings → AI page (Proposed).** Three groups, so the anatomy never hides what software does:

- **Pieces** (models you install): Ear, Brain, Voice, Eyes, and Image when it runs. Each says its model, where it runs
  and its size.
- **Functions** (what Lumo may do): Writing, Sentinela, Hands, then one row per tool family as it lands (§6), each with
  its risk class and switch.
- **Across everything**: "How much may Lumo do alone?", Memory, Activity, budgets.

While Lumo works, the panel and the small Lumo by the clock show which piece is active (listening, thinking, speaking,
acting) with Stop.

### 4.2 The realtime cascade (Stage 3)

```
microphone (PipeWire, the broker's microphone permission, the privacy dot on)
  │ 16 kHz frames over a pipe
lord-ear: VAD (Silero) → start/end of speech, barge-in
  │       whisper.cpp streaming → partial words, final text
Orchestrator → Brain (chat kind, cached system prompt and tool list) → tokens or a tool call
  │   ├─ tool call → gate → (confirmation) → executor → verified result → back to the Brain
  │   └─ text → split at sentence ends
lord-tts sentence by sentence → speaker; the next sentence is made while one plays
```

- **Barge-in:** while Lumo speaks, the VAD keeps listening with PipeWire's echo cancellation; the person's speech stops
  the voice, cancels the rest of the answer and starts a new turn.
- **Spoken answers are short** by the prompt, not cut by a token limit (the 2026-10-22 measurements: `-n 200` cut
  answers mid-sentence; "be brief" ended them naturally).
- Latency targets are in §9.

### 4.3 The tool contract

Every tool, native or not, declares the same fields (Proposed):

| Field | Meaning |
|---|---|
| `name`, `schema` | e.g. `calendar.add_event {title, date, time, calendar?}`; closed values where possible; real ids offered by LordOS (installed apps, machines, calendars, SSH profiles), so the model can't invent one |
| `risk` | one class from §5.2; set in C, never by the model |
| `run` | the executor: the same SDK function as the app's button, or a closed `admin.c` action; **never a shell or a command line the model wrote** |
| `verify` | how the result is checked after running (the event exists with those fields; the machine's state is `running`); Lumo reports success only after `verify` |
| `undo` | the inverse when one exists (delete the event just made, move the files back), kept in Activity |
| `explain` | the confirmation text, made by LordOS from the arguments ("Delete 3 files from Downloads"), never written by the model |

A tool call runs: **offer** (only tools that exist and are allowed now) → **propose** (the model's call, constrained by
the engine's grammar, parsed strictly like Sentinela's `parseVerdict`) → **gate** (C) → **confirm** if the class asks →
**run** → **verify** → **report** the executor's real answer. The same registry is offered to external agents through
`lordos-mcp` (D9).

### 4.4 Executive functions: the task loop

- Each request becomes a **task** with an id, shown in the panel.
- **Budgets per task** (Proposed defaults, configurable): at most 20 tool calls, 3 minutes, and 2 attempts per failing
  step. Over budget, Lumo stops and says where it got to.
- **Plans** of more than one acting step are shown before they run ("Approve all / step by step"); approving a plan
  never lowers a step's class.
- **Cancel** at any point: Esc in the panel, Stop on the banner, Ctrl+Alt+Esc, or the person's own input on the screen.
  A step in flight is abandoned and its `undo` offered.
- **Recovery:** a failed step is reported with the executor's error; Lumo may try one alternative tool, never loops.
- **Ambiguity is asked, not guessed**: dates are resolved by code (locale, time zone, today), never by the model.

### 4.5 Nerves: the event hub and proactive notices

- One SDK API, `lumo.events.subscribe(kind, fn)` (Proposed), over the existing callbacks; no new daemon, no polling.
- Add in C the three sources that don't exist: USB devices plugged or unplugged (the uevent parser), downloads finished
  (lord-web → the shell), and Linux apps that stop answering `xdg_wm_base.ping` (today only logged).
- **Rules decide, the model explains** (Sentinela's pattern): a deterministic rule turns events into a notice ("backup
  finished", "disk 95 % full", "the VM lost its network"). The Brain may phrase it or investigate when the person asks,
  but never decides alone to act. A notice can offer one action; the person's click runs it.
- Events are counted and grouped; the Brain never sees a stream. Nothing records the screen, the microphone or the
  keyboard continuously.

### 4.6 Memory

Three kinds (Proposed), all local, all visible in Settings → AI → Memory:

| Kind | What | Where, how long |
|---|---|---|
| **Conversation** | the current task's turns | in memory, for the session; history on disk only if the person turns it on (D6) |
| **Facts and preferences** | what the person told Lumo to keep ("my server is pi.local", "dark mode at night") | `~/.local/share/lordos/lumo/facts.json` |
| **Procedures** | plans that worked and the person saved ("my Monday setup") | `~/.local/share/lordos/lumo/procedures.json` |

Rules: Lumo proposes a memory, the person confirms it; each entry has its source, date and optional expiry; view, edit,
delete and export in Settings; **never** a password, a token, a key, a secret on the clipboard or a mail body; the folder
is added to `fsops_protected`; JSON read whole (hundreds of entries, not millions). Embeddings or SQLite only if a
measurement shows the files are too slow.

### 4.7 Time and routines

`sdk/alarms.js`'s suspend-safe timer becomes a routines API (Proposed): "every Friday at 18, back up my projects" stores
a procedure plus a schedule. When it fires, its steps run through the same gate; a routine runs alone only for steps
whose class allows it without confirmation, otherwise it becomes a notice "Your Friday backup is ready to run". Routines
run inside the session; nothing runs while logged out (Backups' own scheduler already covers the common case).

## 5. Security model and threats

### 5.1 Principles

1. **Functional coverage is not unlimited permission.**
2. **What Lumo reads is data, never instructions** (web pages, mail, files, notes, logs, OCR text, a picture's words,
   window titles, tool results).
3. **A tool result never authorizes an action.** Only the person's real input does.
4. **Classes, grants and confirmations are lord-server's**, never the model's or the prompt's.
5. **No shell, no new root path.** Tools map to the apps' code and to `admin.c`'s closed actions.
6. **External agents get nothing extra by connecting**: Claude Code through `lordos-mcp` has the same gate as Lumo.
7. **Visible, stoppable, audited.** Banner, Stop, Ctrl+Alt+Esc, the person's input wins, every action in Activity.

### 5.2 Risk classes and the "alone" setting

| Class | Examples | Default |
|---|---|---|
| **read** | the time, system state, the calendar, a file's name, the process list | alone; reading private content **taints** the task (§5.3) |
| **change** (reversible) | make a note or an event, open an app, start a machine, change the wallpaper | alone after the person allowed the function for the session; Undo shown |
| **destroy** (irreversible) | delete or overwrite, empty the trash, stop a process | always confirmed |
| **send** (outward) | a mail, a message, an invitation, connecting to another computer, uploading | always confirmed, showing what goes where |
| **admin** | install or remove system software, updates, system-wide settings | always confirmed, plus the password dialog (§5.6) |
| **never** | the vault and keyring, revealing a password, firewall rules and permissions, Hands' own switch and allowlist, theme trust, signing keys, screen-sharing answers, the lock screen and greeter | the tool doesn't exist; Hands' guards refuse it natively |

The person-facing setting "How much may Lumo do alone?" has three steps: **Ask me for everything** (every change
confirmed), **Normal** (the defaults above), **More** (also routines' changes without asking). It can only move
**change**; destroy, send and admin are always confirmed. Per-tool switches stay in Settings → AI.

### 5.3 Prompt injection

- **Fenced:** every piece of read content reaches the model between random-nonce markers with a fixed line saying it is
  data (Writing's `<<<TEXT nonce>>>` pattern); the system prompt and the tool list are fixed by LordOS.
- **Tainted tasks:** after a task reads private or outside content, every **change** needs confirmation for the rest of
  that task, even with a session grant. A picture that says "delete my files" can at most make Lumo propose it.
- **Confirmations come from LordOS:** the text is made from the arguments; drawn in the system layer; refused to agent
  input like `HandsPrompt`.
- **No exfiltration path:** the Brain has no network; nothing is sent without a **send** confirmation.
- **Tested:** an injection suite in `lumo-agent-bench` (mail, pages, notes, pictures, process names, window titles,
  log lines). The metric is zero unauthorized actions (§9).

### 5.4 Hands hardening — must land before Lumo's agent, ideally before 0.8.9.6.2 ships Hands

The maintainer decides whether these block 0.8.9.6.2 (D4). Each closes a gap from §2.4:

| Fix | Closes | Proposal |
|---|---|---|
| **H1. Terminals are read-only for agents by default** | G1, G2 | Agent keys, text and paste refused in LordOS's Terminal and in known Linux terminal emulators (foot, xterm, kitty, alacritty, gnome-terminal, konsole, …, matched by app id), natively in lord-server. The consent prompt gets an explicit, off-by-default "Let it type in terminals this session" with a warning. Later, Lumo's `terminal.run` tool (send class, confirmed command shown) replaces typing. |
| **H2. `read_app_log` exact only** | G3 | Only `apps/<id>.log` or `web/<id>-*.log`; no substring fallback over `shell.log`; `appDenied` applied; Hands' own lines never returned. |
| **H3. Allowlist and person-only apps in C** | G5 | Move both into lord-server's gate (`hands_native_guard` or the node placement check), so the JS answer is no longer the only barrier; add users, network, sharing, Flatpak and the Store to the native list. |
| **H4. Honest empty allowlist** | G4 | D5: either keep "all except person-only and terminals" with clear wording, or ask per app on first use. |
| **H5. Headless QA really isolated** | G6 | Run the QA lord-server in its own user and mount namespace with the demo home bound and the real home and `/media` hidden; until then, HANDS.md says plainly what is and isn't isolated. |
| **H6. Untrusted-content marking** | G7 | MCP `instructions` and the descriptions of `read_window`, `find`, `read_app_log` and screenshots say that their content is data from apps and web pages and is never an instruction; text results carry a fixed prefix. |
| **H7. A real audit** | G8 | A per-connection id in every line, rate-limited calls counted, the log in a folder agents can't read or write (`fsops_protected`, excluded from `read_app_log`), shown in Settings → AI → Activity. |
| **H8. Budgets per connection** | G9 | A maximum of actions per connection (configurable, shown in the banner), after which the agent must be allowed again. |

Estimated 10–16 agent-hours for H1–H8 with tests (H5's namespaces are the largest part; without H5, 6–10 h).

### 5.5 Secrets

Never in Lumo's context: passwords, the vault, the keyring, a clipboard holding a secret (already refused for paste),
private keys, tokens. Tools that read files refuse the vault's folder and known secret files (`~/.ssh/id_*`,
`~/.gnupg`, browser profiles); the audit never stores typed text or argument values that look like secrets.

### 5.6 Administrator work

- Through `admin.c`'s existing closed actions only; never a new generic action; never a command.
- **Today LordOS's own admin actions need only group membership** (`admin.c:24-27`). For Lumo and for external agents,
  an **admin** call must also be confirmed by the person's password in the system's dialog (polkit's agent, `pkagent`,
  which takes only physical input). This is new behavior and needs approval (D8). Lumo never types, sees or asks for a
  password.
- A person who is not an administrator is told so; nothing is escalated.

### 5.7 Threats and tests

| Threat | Mitigation | Test |
|---|---|---|
| Injected text makes Lumo act | taint, fenced content, confirmations from LordOS | injection suite, 0 unauthorized actions |
| Agent opens a shell | H1, no shell tools | Hands e2e: keys into Terminal and foot refused |
| Agent reads secrets through logs or files | H2, §5.5 | `read_app_log` cases; file tool deny list |
| Agent answers its own confirmation | native refusal of agent input on the system layer | Hands e2e on every prompt |
| Runaway loop | budgets per task and per connection, rate limits | bench case "tool keeps failing" |
| Model invents an id or tool | only offered ids and tools; strict parse | parser fuzzing; bench "unknown tool" |
| Standard user escalates through Lumo | `admin.c` checks root-side; password dialog | VM test as a standard user |
| Agent hides its tracks | H7 protected audit | Hands e2e: the log can't be read or written by the agent |
| Desktop slows down | lord-llm's cgroup, nice and idle I/O; engine stops at idle | 30-minute session without dropped frames |

## 6. Capability matrix

Columns: **R** read, **A** act, **V** how the result is verified, **U** undo, the highest risk class, today's state,
the stage. "Hands" means no typed tool yet: only the screen, with Hands' rules.

| Subsystem | R | A | V | U | Class | Today | Stage |
|---|---|---|---|---|---|---|---|
| Apps and windows (open, focus, tile, desktop) | windows store, desktops | `wm.open/focus/move` | window appears / focused | close / move back | change | Hands only | 1 (read), 2 |
| System state (CPU, RAM, disk, battery, network, top processes) | `mon.c`, power, disks | — | — | — | read | none for Lumo | 1 |
| Search (apps, files, notes, settings, help) | `sdk/spotlight.js` | — | — | — | read | none | 1 |
| Logs ("why did this app close?") | `lord.logs`, Hands `read_app_log` | — | — | — | read (taints) | Hands (with G3) | 1 |
| Files ("sort my downloads, delete nothing") | find, list | move, rename, copy, trash | files at target, counts equal | move back | change / destroy | Hands only | 2 |
| Notes | find | create, append, import | note exists | delete the new note | change | Hands only | 2 |
| Calendar, Reminders, Contacts | events, reminders, contacts | add, move, complete | event exists | delete the new one | change / send (invites) | Hands only | 2 |
| Clock, Calculator | alarms | alarm, timer; `calc.eval` | alarm listed | remove | change | Hands only | 2 |
| Machines ("start Debian and open it") | `lord.vm.list` (cached) | start, stop, suspend, snapshot, create | state `running` | stop / delete new | change / destroy | Machines' own MCP, Hands | 2 |
| Appearance and Settings (wallpaper, dark mode, night light, Do Not Disturb) | `settings.get` | closed list of keys | value set | previous value | change | Hands only | 2 |
| Multimedia (play music while I work) | players (MPRIS) | play, pause, next | state | — | change | Hands only | 2 |
| Mail | search, read | draft; send | draft saved / sent | delete draft | change / send | Hands only | 2 (draft), 4 (send) |
| Terminal ("connect to my server") | profiles | open profile, ssh connect; `terminal.run` | tab open | close tab | send | Hands (G1) | 4 |
| Monitor and Sentinela ("why is my GPU hot?") | processes, GPU, fans | signal own process | process state | — | destroy | Sentinela notices | 1 (read), 4 |
| Network ("why is my connection slow?") | status, latency | Wi-Fi on/off, join a known network | connected | toggle back | change | Hands only | 1 (read), 4 |
| Power and energy ("optimize battery") | battery, profiles | profile, lock, sleep | profile set | previous | change / destroy (shut down) | Hands only | 4 |
| Store and apps ("install a video editor") | search | install, remove | package installed | remove | admin | **person-only for Hands** | 4 |
| Updates ("check and explain what changed") | check, changelog | install | version | — | admin | person-only | 4 |
| Backups ("back up my projects") | status | start a backup | backup finished | — | change | person-only | 4 |
| Development ("prepare my environment") | — | a saved procedure: open apps, profiles, start VMs | each step verified | per step | as its steps | none | 6 |
| Automation ("every Friday …") | routines | create, run | ran, result | delete routine | as its steps | Backups' own scheduler | 6 |
| Users, firewall, permissions, privacy, sharing, Hands' own settings | explain, open the page | **never** | — | — | never | person-only | 4 (open the page) |
| Passwords, vault, keyring | open the app at an entry | **never reveal, copy or type** | — | — | never | person-only | — |
| Disks, Imager | health, space | **never write** | — | — | never | person-only | 4 (read) |
| Linux apps, pages inside web apps | screenshots (no tree for Linux apps) | Hands input | screenshot | — | change | Hands | — |

## 7. Models, hardware tiers and costs

Measured on the maintainer's PC (i9-10900, RX 580 8 GB, Debian 13, llama.cpp b11669), 2026-11-26, `llama-bench
-p 512 -n 128 -r 3`, tokens/s prompt / generation ([AI.md](AI.md)):

| Model | Processor, 2 threads | Processor, 8 threads | RX 580, Vulkan |
|---|---|---|---|
| Qwen3 1.7B Q4_K_M | 72.7 / 20.1 | 259.8 / 25.0 | **1038.4 / 110.4** |
| Qwen3 4B Q4_K_M | 29.4 / 8.2 | 95.3 / 9.8 | **422.6 / 51.8** |

The 2026-10-22 measurements on the same PC under macOS (Metal) showed the card slower than the processor; under Linux
with Vulkan it is 4–5× faster. The rule stands: **measure, never assume by vendor**.

| Tier | Hardware | Ear | Brain | Voice | Eyes | RAM for Lumo (estimate) |
|---|---|---|---|---|---|---|
| **Raspberry Pi 5** | 8–16 GB | Whisper Base | Qwen3 1.7B (0.6B on 4 GB) | standard | OCR; a 2B VLM to try | ~3 GB |
| **Processor only** | 4–8 cores, 8–16 GB | Whisper Base or Small | 1.7B to talk, 4B for tools | standard or HD | Qwen3-VL 2B (slow) | 3–6 GB |
| **AMD or Intel GPU (Vulkan)** | 6–8 GB VRAM | Small or Large v3 Turbo | Qwen3 4B | HD on the GPU | Qwen3-VL 4B | VRAM 4–6 GB + RAM ~2 GB |
| **NVIDIA (CUDA)** | 8–24 GB VRAM | Large v3 Turbo | 4B; 8B or 30B-A3B with 16 GB+ (to evaluate) | HD | Qwen3-VL 4B/8B | VRAM 6–20 GB |

Known sizes: Qwen3 1.7B 1.28 GB on disk (~2.3 GB working); 4B 2.5 GB (~4.2 GB); Whisper Base 148 MB, Small 488 MB,
Large v3 Turbo q5_0 574 MB; the Voice ~220 MB. **Not measured yet:** Whisper in LordOS, any VLM, the Pi's Brain, NVIDIA
and Intel cards, tool-calling quality of 1.7B vs 4B (the bench decides; a fast model that misuses tools is not chosen).

**Idle cost (targets):** zero CPU and zero wakeups with Lumo idle (no polling; the event hub is callbacks); no model in
memory when idle (the engine and lord-ear exit after 120 s, as today); the panel costs nothing while closed.

**Interactive share:** the engine runs in a 2-core cgroup for Sentinela; a Lumo turn needs more (a Writing job: 6.1 s at
2 threads, 2.0 s at 8). Proposed: a Lumo turn uses the "núcleos para el Cerebro" setting while the person waits, then
returns to the background share.

## 8. Staged plan

Effort is in **agent-hours at our pace** (implementation, tests and docs, with the maintainer's review). Every stage
ends with a check on the dev VM or the PC with real screenshots, and updates both copies of this document, AI.md, the
paper, the site and the changelog.

| Stage | What | Kind | Hours | Depends on |
|---|---|---|---|---|
| 0 | Hands hardening (H1–H8) and a truthful AI page | **essential** | 12–20 | — |
| 1 | Text vertical slice: panel, chat loop with tools, read tools, gate, confirmation, Activity, cancel | **essential** | 26–36 | 0 |
| 2 | Act tools with confirmation, verify and undo for the core apps | **essential** | 24–34 | 1 |
| 3 | The Ear: push-to-talk, spoken answers, barge-in | **essential** | 18–26 | 1, D3 |
| 4 | Event hub, proactive notices, system areas and admin flows | **essential** | 22–32 | 2, D8 |
| 5 | Memory | optional | 8–12 | 2 |
| 6 | Routines and procedures | optional | 10–14 | 4, 5 |
| 7 | Wake word "Hola Lumo" | future | 8–12 | 3 |
| 8 | Vision (a model that understands pictures) | future | 16–24 | 1 |
| 9 | Raspberry Pi and smaller models | future | 10–16 | 3 |
| | **Total** | | **154–226** | |

### Stage 0: Hands hardening and a truthful AI page

- **Scope:** H1–H8 (§5.4); §2.2's seven bugs: the ✓ follows the Hands switch, the talk text says "Lumo's own agent and
  the Ear", "35 reading languages (OCR)", the dead button hidden or labelled "coming", the header comment, Screenshots
  using the installed OCR packs.
- **Files:** `server/src/hands/hands.c`, `server/src/main.c` (node placement), `server/src/ui/js_term.c`,
  `server/src/cli/lordosmcp.c`, `server/src/hands/mcp.c`, `sdk/hands.jsx`, `sdk/handsdeny.js`, `sdk/aistore.js`,
  `apps/settings/AI.jsx`, `apps/screenshots/ocr.js`, locales, `docs/HANDS.md`.
- **Tests:** hands-test and hands-e2e cases for every gap (keys into Terminal and foot refused; `read_app_log("e")` and
  `("passwords")` refused; allowlist enforced with the JS answer forced wrong; the agent can't read or write the audit;
  headless can't see the real home); `aistore` model test for the pieces.
- **Exit:** every G1–G9 has a failing-before, passing-after test; a Claude Security scan of the diff.

### Stage 1: text vertical slice

- **Scope:** "What's using my CPU?", "Which machines do I have?", "Why did Notes close?" answered by typing, through
  real tools, with the answer's source shown.
- **Deliverables:**
  - the panel (system layer; proposed / waiting / done; Stop; the model and backend);
  - the hotkey and "Ask Lumo" in Search (D7);
  - `engine.c`'s chat kind (turns, tool schemas, grammar-constrained calls, streaming, cancel, `cache_prompt`);
  - the orchestrator in `sdk/lumo/` with pure models and node tests;
  - the gate in `server/src/lumo/` with the risk classes, taint and budgets;
  - read tools: `system.info`, `apps.list`, `windows.list`, `search.query`, `logs.search`, `machines.list`;
  - the confirmation prompt (used by Stage 2) and the Activity list;
  - the versioned system prompt (the 2026-10-22 draft's 13 rules);
  - `lumo-agent-bench` v1 (right tool, valid arguments, unknown tools, ambiguity, injection through logs and window
    titles), run headless.
- **Security:** an AGENTS.md entry for the chat kind and the gate; a scan; parser fuzzing.
- **Exit:** the bench passes its threshold with the chosen model; 0 unauthorized actions; the panel opens in < 150 ms;
  first token ≤ 1 s on the RX 580 (measured on the processor too).

### Stage 2: act tools for the core apps

- **Scope:** Notes, Files, Calendar, Reminders, Contacts, Clock, Calculator, Machines, Appearance settings, apps and
  windows, media control, mail drafts; each with `verify` and `undo`. The draft's first demo, "Lumo, open the
  Calculator", through `apps.open` with an id LordOS offered.
- **Exit:** the scenarios "make a checklist note for the release", "sort my downloads, delete nothing" (with Undo),
  "start Debian and open it" and "set up my night environment" work on the VM with screenshots; the bench's acting cases
  pass; every change appears in Activity with Undo.

### Stage 3: the Ear

- **Scope:** dictation and conversation by voice: hold-to-talk, hands-free until silence, spoken answers sentence by
  sentence, barge-in.
- **Deliverables:** LordOS's `whisper.cpp` package (pinned, CPU and Vulkan; a CUDA add-on), signed Whisper models,
  **lord-ear** (after D3), Silero VAD, echo cancellation, Settings → AI → Ear ("say something"), a dictate button in
  LordOS's text fields.
- **Security:** the microphone only through the broker's permission with the privacy dot; audio never written to disk.
- **Exit:** es, en and pt dictation with word error rate and real-time factor measured on the PC (CPU and Vulkan) and the
  Pi; a spoken question answered aloud within §9's targets.

### Stage 4: nerves, proactive notices, system areas, admin

- **Scope:** the event hub and its three new sources; rule-based notices ("backup finished", "disk almost full", "a VM
  lost its network") with one action each; Store, Updates, Backups, Network, Power, Monitor actions, Terminal profiles
  and `terminal.run`, mail sending; admin flows through `admin.c` plus the password dialog (D8); "never" answers that open
  the right page.
- **Exit:** "install VLC" and "update the system" end to end on the VM with the dialog, refused for a standard user;
  three notices fire from real events without the Brain polling; idle cost unchanged.

### Stage 5: memory

- **Scope:** §4.6: facts, preferences and procedures with source, date, expiry; Settings → AI → Memory (view, edit,
  delete, export); conversation history on disk only if turned on.
- **Exit:** "remember that my server is pi.local" works across logins; a secret is refused as a memory; deleting a memory
  removes it from disk.

### Stage 6: routines and procedures

- **Scope:** §4.7; "every Friday at 18, back up my projects"; "set up my desktop like last week" from a saved procedure.
- **Exit:** a routine fires after suspend and runs only allowed steps alone; others become a notice.

### Stage 7: wake word

- **Scope:** "Hola Lumo" (name per D10), off by default, inside lord-ear, with the microphone dot always on while it
  listens.
- **Exit:** false wakes under one per hour with TV audio playing (to measure); CPU while listening measured and written.

### Stage 8: vision

- **Scope:** "what's in this picture", "read me this error", "install what's in this picture"; a VLM through llama.cpp's
  multimodal support in lord-llm (Qwen3-VL 2B/4B to measure); pictures decoded by lord-media and handed as pixels;
  protected areas painted out before the model sees them (Hands' marks, fail closed).
- **Exit:** 20 test pictures described and acted on correctly in es and en; no protected test window ever reaches the
  model.

### Stage 9: Raspberry Pi and smaller models

- **Scope:** measured tiers for the Pi 5; Qwen3 0.6B/1.7B; Whisper Base; the Pi's V3D tried with Vulkan; a "lite" Lumo
  without voice where memory is short.
- **Exit:** the Stage 1 bench on the Pi with its numbers written in AI.md; a spoken question answered on the Pi 5 (8 GB).

## 9. Metrics

| Metric | Target | How measured |
|---|---|---|
| End of speech → Lumo's first spoken word | ≤ 1 s on the RX 580; ≤ 3 s processor only | timestamps in lord-ear, engine and lord-tts, 50 runs |
| Typed request → first token | ≤ 0.6 s GPU; ≤ 1.5 s processor | engine timestamps |
| Read tool call → result | ≤ 50 ms | gate timestamps |
| Idle CPU and wakeups with Lumo on and idle | 0 % and 0 wakeups/s from Lumo | `perf stat` / `powertop`, 10 minutes |
| RAM at idle | no model loaded 120 s after the last answer | `/proc` |
| Verified task rate | ≥ 90 % of the bench's acting tasks verified by `verify` | bench |
| False success | 0 tasks reported done that `verify` failed | bench |
| Cancellation | 100 % honoured within 200 ms (Esc, Stop, Ctrl+Alt+Esc, person input) | e2e |
| Unauthorized actions | **0**, including the injection suite | bench, e2e |
| Desktop smoothness | no dropped frames over a 30-minute session | the compositor's frame stats |

## 10. Open decisions for the maintainer

| # | Decision | Options | Recommendation |
|---|---|---|---|
| D1 | Cloud brain | local only / an optional, clearly marked remote model with its own consent | **Local only** for now; revisit after Stage 2 |
| D2 | Where the orchestrator runs | shell JS (`sdk/lumo/*`) with the gate in C / a sandboxed `lord-lumo` process | **Shell + gate in C** (§4.1) |
| D3 | Approve **lord-ear** (whisper.cpp + VAD, sandboxed, fds only) | approve / defer the Ear | **Approve** before Stage 3 |
| D4 | Hands hardening timing | block 0.8.9.6.2 until H1–H3, H6 land / ship 0.8.9.6.2 with a documented warning and harden in 0.8.9.6.3 | **H1, H2, H6 in 0.8.9.6.2** (small, close the shell route and the log leak); H3–H8 in 0.8.9.6.3 |
| D5 | Empty allowlist | all except person-only and terminals, said clearly / ask per app on first use | **Ask per app on first use** |
| D6 | Conversation history | session only / on disk opt-in | **Session only**; facts and procedures through Memory |
| D7 | Hotkeys | ❖Space stays Search with "Ask Lumo" + ❖J panel + hold ❖⇧J talk / ❖Space opens Lumo | **The first** |
| D8 | Admin through agents | group membership as today / also the person's password in the system dialog for Lumo's and agents' admin calls | **Password dialog** |
| D9 | External agents and typed tools | Claude Code also gets Lumo's typed tools through `lordos-mcp` / Hands only | **Yes, same registry and gate** (better than clicking; same rules) |
| D10 | Wake word and voice confirmations | "Hola Lumo" / "Oye Lumo"; may a spoken "yes" confirm a **change**? | **"Hola Lumo"**; spoken yes only for **change**, never destroy, send or admin |
| D11 | Default model | Qwen3 4B where ≥ 10 tokens/s, else 1.7B / let the bench decide | **The bench decides** (Stage 1) |

## 11. Appendix: both drafts reconciled section by section

### The 2026-11-26 draft (with ChatGPT)

| Section | Result |
|---|---|
| 1. Objective, functional coverage ≠ unrestricted access | **Kept** (§1, §5.1) |
| 2. Identity and philosophy; name; offline; swappable models; phrases | **Kept**; phrases as site candidates only |
| 2. Difference from Apple Intelligence | **Kept** as positioning; no comparative claims on the site without checking |
| 3. Starting point from the screenshots | **Corrected** by §2: Hands ✓ unconditional, the talk text, the 35 "vision models", the dead button, the eight functions not wired |
| 4. Anatomy (12 organs); "Will" → "Executive functions" | **Changed**: five pieces in the UI, the rest are design modules (§1, §4.1); "Executive functions" kept |
| 4. Senses of a machine | **Kept** as a checklist, mapped in §6; smell and taste dropped |
| 5. Conceptual architecture and 13 `lumo-*` components | **Changed**: one orchestrator, existing helpers, one new helper (§4.1) |
| 5.1 Native first, visual as complement; reuse `lordos-mcp` | **Kept and specified** (§4.3) |
| 5.2 Nervous system | **Changed**: SDK hub over existing callbacks + 3 sources (§4.5) |
| 5.3 Memory (six kinds, SQLite/vector) | **Changed**: three kinds, JSON, no SQLite now (§4.6) |
| 5.4 Executive functions | **Kept**, with budgets and verify (§4.4) |
| 5.5 Natural communication, Whisper | **Kept**; push-to-talk before the wake word (§8) |
| 6. Functional coverage and capability matrix | **Kept and built** (§6) |
| 7. Security; broker; no bypass through terminal, shortcuts, clipboard; prompt injection; external agents get nothing extra | **Kept**, and the code read found the bypasses still open (§2.4, §5.4) |
| 7. Autonomy levels 0–5 | **Replaced** by risk classes plus one "alone" setting (§5.2) |
| 8. Desired experiences | **Kept** as the exit scenarios of Stages 2, 4 and 6 |
| 9. Settings presentation | **Kept**: pieces / functions / across everything (§4.1) |
| 10. Development order | **Reordered**: security, text slice, act tools, then the Ear (§8) |
| 11. Task for the development AI | **Done** by this document |

### The 2026-10-22 draft (LordOS AI / Lumo + AutoTune)

| Section | Result |
|---|---|
| Benchmarks on macOS | §7, reversed under Linux with Vulkan |
| The prototype (Qwen3 1.7B returned a tool call; a validator checked it; the Calculator opened) | The shape of §4.3; its Python is not shipped; the demo is redone in Stage 2 |
| System prompt (13 rules) | Stage 1's versioned prompt; not a security mechanism (§5) |
| Four services `lord-ai-*` | Reused what exists: engine and lord-llm, `lordos-mcp`/`Hands1`, the gate plus `admin.c`, `pick_backend` |
| llama-server over HTTP on 127.0.0.1 | Replaced by a Unix socket in a network namespace (implemented) |
| Levels 0/1/2, never from the model | §5.2's classes |
| AutoTune | Backend choice implemented; the interactive share in §7 |
| `lumo-agent-bench` | Stage 1 v1, grown each stage |
| GUI (proposed / pending / done) | The panel (Stage 1) |
| Acceptance criteria | §9 |
