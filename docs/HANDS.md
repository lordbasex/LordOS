# Hands: an AI agent uses the LordOS desktop (in development)

**Hands** (Manos) lets an AI agent use the LordOS desktop the way **Claude in Chrome** lets Claude use a browser: it
reads the windows, clicks, types, scrolls and takes screenshots. It is for **Claude Code** today and for **Lumo**'s own
agent later. The maintainer approved the design on 2026-11-26 (AGENTS.md).

LordOS's desktop is drawn by lord-server from React. Every button, field, menu and list row is a node in a tree that
lord-server and the shell both know, with its text and its box. An agent can read that tree as Claude in Chrome reads a
page's accessibility tree, instead of guessing from pixels.

## Add it to Claude Code

```sh
claude mcp add lordos-mcp -- lordos-mcp
```

Or in a project's `.mcp.json`:

```json
{
  "mcpServers": {
    "lordos": { "command": "lordos-mcp", "args": [] },
    "lordos-qa": { "command": "lordos-mcp", "args": ["--headless", "notes"] }
  }
}
```

Then turn on **Settings → AI → Hands** (for this session). The first time Claude Code acts, LordOS asks you in a system
prompt: **This session** or **Deny**.

## The tools

They mirror Claude in Chrome's. `lordos-mcp` (`server/src/cli/lordosmcp.c`, schemas in `server/src/hands/mcp.c`) is an
MCP server over stdio; each tool is one or two calls to lord-server's `org.lordos.Hands1`.

| Claude in Chrome | lordos-mcp | What it does |
|---|---|---|
| `tabs_context` | `windows_context` | the windows: id, app, title, display, focused, minimized, kind (native, linux, package, vm; a machine's window adds `machine` and `hands`), frame |
| `tabs_create`, `navigate` | `open_app(app)` | opens an app by id or shown name; answers its window id |
| `navigate` | `open_path(path)` | a file or folder of the home folder or a disk in its default app, through `openFileWithApps` with `untrusted` (a file that would run code is only shown in Files) |
| `tabs_close` | `close_window(window_id)` | closes a window (the app may ask about unsaved changes) |
| `read_page` | `read_window(window_id, filter, depth)` | the UI tree as text (below) |
| `find` | `find(window_id, query)` | words matched against roles, names and values; the best lines with their refs |
| `computer` | `computer(action, …)` | `screenshot` (`display`, `display:<id>`, `window:<id>`), `left_click`, `right_click`, `middle_click`, `double_click`, `triple_click`, `hover` (at a `ref` or a `coordinate`), `left_click_drag` (`start_coordinate` → `coordinate`), `type` (`text`), `key` (`text`: `ctrl+s`, `Return`, `ctrl+a Delete`; `repeat`), `scroll` (`scroll_direction`, `scroll_amount`), `zoom` (`region` [x0, y0, x1, y1]), `wait` (`duration`, at most 10 s) |
| `form_input` | `set_value(ref, value)` | a text field or area, a checkbox or switch, a pop-up or option list (by value or label), a slider; never a password field |
| `read_console_messages` | `read_app_log(app, pattern, max_lines)` | an app's own log: its file in the session's log folder (`apps/<app>.log`, a web app's `web/<app>-*.log`), else its lines of `shell.log`, through `lord.logs` (the Logs app's own access rules) |
| `gif_creator` | `record(start \| stop \| export, name)` | every action adds a frame; `export` returns the animated GIF, or with `name` (a bare file name ending in `.gif`, no folders) saves it as a new file in `~/Pictures/LordOS QA`, the only place lordos-mcp ever writes (each folder opened `O_DIRECTORY \| O_NOFOLLOW`, the file `O_CREAT \| O_EXCL \| O_NOFOLLOW`, 0600) |

There is **no `javascript_tool`**: nothing runs code. lord-server never runs a command for an agent.

Coordinates are pixels of the last screenshot (desktop points before the first one); `lordos-mcp` maps them back with the
screenshot's area (`{x, y, w, h, width, height}`). Screenshots are at most 1,568 px on their long side by default; a
zoom may grow up to 4 times.

### read_window

```
window "Notes" id=notes [ref_1] @185,122 860x560
  clickable "File" [ref_7] @194,161 36x22
  textfield "Search notes" [ref_13] value="" @196,197 186x28
  button "New Note" [ref_14] @388,197 28x28
  row "Shopping list" [ref_40] {selected} @196,240 210x28
  protected "Password"
```

One line per thing a person sees or uses: a **role** (window, button, textfield, textarea, checkbox, switch, radio, tab,
menuitem, row, option, combobox, slider, link, text, image, app, terminal, clickable…), a **name** (its label, its text,
its placeholder or tooltip), a stable **`ref_N`** (the same for a node while it lives), **state** (disabled, checked,
selected, expanded, busy, focused), a **value** for fields that aren't secret, and its **box** in desktop points.
`window_id` `""` is the window in front with the menu bar, menus and sheets; `"desktop"` is every window and shell surface.
`filter: "interactive"` keeps only what can be used.

Roles come from the SDK's controls (`accessibilityRole`, `accessibilityState`, `accessibilityValue`, set on Button,
Toggle, Checkbox, RadioGroup, Tabs, Segmented, Dropdown, TextInput, TextArea, Slider, SidebarItem, the menus), else from
what a node does (a click handler or `focusable`: `clickable`). A Linux app's window is one `app` line: it has no tree in
LordOS; take a screenshot of it. An isolated `.lpk` app runs in its own process: the same.

## Security model

### The connection

- `lordos-mcp` (`/usr/bin/lordos-mcp` → `/usr/lib/lordos/bin/lordos-mcp`) runs as the person, links libc only (and
  vendored stb_image to decode lord-server's own PNGs for a recording), and opens nothing of the desktop itself.
- It calls **`org.lordos.Hands1`** on the session bus (`/org/lordos/Hands1`), served by lord-server on the portal's
  connection (`server/src/ui/handsbus.c`). The bus says each caller's uid (`GetConnectionCredentials`) before its first
  call is served; another uid gets AccessDenied. Methods are closed and typed: `Hello(s)`, `Status()`, `Windows()`,
  `ReadWindow(ssu)`, `Find(ss)`, `Pointer(ssiiii)`, `Scroll(siisu)`, `Key(su)`, `Type(s)`, `SetValue(ss)`,
  `Screenshot(siiiiu) → (ay s)`, `OpenApp(s)`, `OpenPath(s)`, `CloseWindow(s)`, `AppLog(ssu)`. Every argument is checked
  in C (`handsbus_parse`, fuzzed by `build/hands-test`) before the policy sees it.

### Consent and control

- **Off** until the person turns it on for a session: Settings → AI → Hands (`lord.hands.serve`, held in lord-server's
  memory, never on disk; a file an agent could edit can't turn it on).
- **One prompt per connection**, drawn by the system layer when a client first says Hello: "A program running on your
  account asked to control your computer", the name it gives and its program path, both marked as reported, not
  verified, and **This session** / **Deny**. Only the person's real input answers it (the agent can't reach the system
  layer). The grant is that connection's: it ends when the connection closes or its process exits (lord-server keeps
  the bus's `ProcessFD` pidfd only for that), and a new connection asks again.
- **The banner**: while a granted agent is connected, every display shows "<client> is using your computer" with
  **Stop**, in the `agent` layer (105, part of the system band, above every layer a theme draws in; it doesn't take the
  keyboard).
- **The panic key**: **Ctrl+Alt+Esc** on a real keyboard (`on_input`, before any JavaScript, the keyboard asked whether
  Ctrl and Alt are really held) stops every agent and turns Hands off for the session. Locking the screen, switching
  user and turning the switch off stop every agent too.
- **The person's input wins**: for 3 s after a real key, click or move (or a remote desktop viewer's), the agent's input
  is refused with "user is active".
- **An allowlist** (Settings → AI → Hands, "Only these apps"): the agent reads, clicks and types only in those apps'
  windows (and the menu bar, menus and sheets while one of them is in front), opens only those apps, and its
  screenshots are a window or a region entirely inside one allowed window, with every other surface black (fail closed:
  everything but the allowed windows and the menus, popovers and sheets tied to them by `handsWin`).
- **Rate limits**: 8 input actions a second (bursts of 16), 10 reads, 2 screenshots (bursts of 4).
- **Logged**: each call is a line of closed words in `shell.log` (`hands: claude pointer left_click refused password`),
  never text, names or values.

### Never

- the **system layer** and everything above it (`sdk/layers.js` 100 and up: permission, keyring, password, polkit and
  Bluetooth prompts, the portal's file chooser for Linux apps, Screenshots' selection, the on-screen keyboard, the banner
  itself): no click, key, read or pixel. While a system prompt shows, no key at all.
- **password fields**: never typed into, never read (no value in the tree, `set_value` refused in C and in the shell, a
  Linux app's field that says it is a password or PIN through text-input-v3 refused too), and **protected** windows and
  fields (`protected`: the vault, password fields): no click, key or read.
- nodes marked **`handsDeny`**: Settings → AI → Hands (so an agent can't turn itself on, widen its allowlist or answer
  for the person) and the theme-trust sheet.
- **a virtual machine** the person hasn't let Hands use (Configure → Security, "Hands may use this machine"), and never an
  anonymity machine or a group's member: "A virtual machine" below.
- **the person's own answers**: every destructive confirmation (`ConfirmDialog` is `handsDeny` when `destructive`:
  deleting files for good, emptying the Trash, removing machines, packages, web apps and themes…), the theme-trust
  dialog, Machines' automation permission, encryption choice and recovery key, signing out (`logOut` refuses an agent's
  click or key) and the power dialog (an agent's input never confirms it; its countdown cancels instead), and, listed in
  one place (`sdk/handsdeny.js`, checked by `tests/hands_deny_test.mjs` so a dead key fails), whole Settings pages
  (Network with its Wi-Fi and VPN credentials, Sharing, Cloud, Privacy with the firewall and its rules, Users, Web apps,
  Flatpak, Updates, Session) and whole apps (Store, Passwords, Backups, Disks, Imager, the installer, Remote Desktop). While a dialog that owns the
  keyboard (`dialogStack`'s top, whose root `ConfirmDialog` and the power dialog record) is `handsDeny`, protected or
  in the system band, or its root isn't known, **every** agent key is refused: "a protected dialog is open"
  (`protected-dialog`), checked in the shell and again in C on the dialog's root.
- **security-state natives refuse an agent's input natively** (`hands_native_guard`, applied to every `lord.<ns>.<fn>` in
  `js.c` `prof_call`, and again where each action runs: `term.fill`, the firewall's setters, `perms.set`,
  `vault.request`, and the broker's keyring, FIDO key and secret-to-clipboard requests of isolated apps). Fail closed:
  while a Hands client is active and the agent's input came after the person's last real click or key
  (`hands_agent_owns_input`; motion never counts, time never clears it), the vault and keyring, `term.fill` and saving a
  terminal secret, the firewall's changes, permissions, administrator actions, Sentinela's blocklist, theme trust and
  removal, signing keys, screen-sharing answers, Hands' own switch and power refuse (`hands.refused`), so a surface
  missing its `handsDeny` can't reopen them. While any Hands client is active, a secret on the clipboard is nobody's:
  `lord.clipboard.get` answers "", the broker gives an app nothing and the Wayland clipboard is not offered; an agent's
  paste (by the key it resolves to, `KEY_V` with Ctrl or Super, Shift+Insert, `KEY_PASTE`) and middle click are refused,
  and an agent's input is never an isolated app's paste gesture. The Terminal's Passwords and save bars, Monitor's firewall switch, rule sheet and
  blocklists and Sentinela's blocklist Remove are `handsDeny` too; a program asking for a password in the Terminal gets
  no agent key.
- **keys**: the whole key gate runs before every chord and repeat of a Key call and before each Tab or Enter of a Type
  call; a person-only app in front takes no agent key; paste chords and a middle click are refused while the clipboard
  holds a secret (`sensitive-clipboard`); an agent's Tab skips person-only controls and their keys are swallowed.
- **sandboxed callers**: Hands1 answers only calls addressed to `org.lordos.Hands1` (never through the portal's names,
  which a Flatpak's D-Bus proxy lets through; Writing1 and WebApps1 likewise), and refuses a Flatpak app or its proxy
  (`/.flatpak-info`, an `app-flatpak-*` cgroup, `xdg-dbus-proxy`).
- the **lock screen** and the **greeter**: other processes; Hands1 is never served there.
- an **authentication prompt** (polkit, `pkagent`) takes only physical input: no agent click or key while one is up.

Screenshots of the system band and `handsDeny` nodes are painted as the protected fill (`server/src/hands/handsmark.c`);
when not everything can be marked, there is no screenshot.

### Threat model

Programs of the same user are one trust boundary, as for any desktop automation: one can claim any name, run inside any
program (fork and exec, `LD_PRELOAD`, ptrace), or edit the user's files. LordOS doesn't pretend to tell them apart: the
prompt shows the client's name and program path as **reported, not verified**. The controls are the person's own
per-session consent on a prompt only real input answers, the visible banner with Stop, the panic key, pausing on real
input, the closed list of what an agent can do, the system layer and password exclusions, and the optional allowlist.

## A virtual machine

A machine of **Machines** (docs/VIRTUALIZATION.md) is the person's own computer inside this one: its own accounts,
passwords and files. Hands may use it only when the person said so for that machine (approved by the maintainer on
2026-11-26).

- **The switch**, per machine and off by default: Configure → Security, **Hands may use this machine** (a row of "Guest
  can see"). It is `machine.json`'s `"hands": true` (schema 24, written only when on; a file without it is off, so an
  older machine needs no migration). It changes with the machine off, as Automation (lord-vm `--set --hands on|off`);
  `machines set` and a `machines apply` file can't give it (only the person, on screen). The switch itself is `handsDeny`,
  and `lord.vm.set` refuses a change to it, or to Automation, after an agent's input (`hands_agent_owns_input`).
- **Never** for a machine locked for anonymity (19.5) or a machine group's member (a Whonix gateway or workstation): the
  row isn't there, `vm_machine_check` refuses a file that says `"hands": true` for one (lord-vm and lord-server then can't
  load it at all), and `vm_hands_allowed` (`machine.c`, the one answer lord-server asks) says no whatever the file says.
- **Off**: every window of the machine (its window with the toolbar and Picture in Picture, its other displays, its
  apps-mode windows) is `handsDeny` from the shell: no read, click, key or pixel, and windows_context still lists it
  (`kind: "vm"`, `machine`, `hands: false`) so the agent knows why. lord-server enforces it natively too, whatever surface
  missed its mark (`ui/js_vm.c`, `hands.h` `hands_guest_input_refused`, `hands_guest_action_refused`): `lord.vm.key`,
  `motion`, `button` and `wheel` drop the agent's own events while they are delivered (input is synchronous, so the
  person's own motion, keys and wheel, physical or a remote viewer's, always reach the guest, even right after an agent
  acted); `cmd` and a Screenshot, Recording or snapshot picture of the guest are refused while the input is the agent's in
  the sticky sense (`hands_agent_owns_input`, until the person's own click or key, so a call a handler defers past the
  agent's event is refused too), for a machine Hands may not use (machine.json read again at most once a second, fail closed); an agent's screenshot
  paints the machine's picture as the protected fill (`handsmark.c`'s media hook). The card's picture in the library and
  the Snapshots window's pictures are `handsDeny` too. The machines' library is never a way around the switch:
  `open_path` resolves the path first (links followed; `..`, `.` and `//` were already refused by the bus) and refuses
  `~/Machines` and anything in it, in C (`hands_in_machines`) and in the shell; Files and the file picker are `handsDeny`
  while they show a folder of it (`lord.vm.inLibrary`, links followed).
- **On**: the agent may take screenshots of the machine's windows and send pointer, wheel and keys into the guest through
  LordOS's own input path (the same as the person's: lord-vmdisplay's keyboard and pointer). There is **no UI tree inside
  the guest**, only pixels: `read_window` shows the machine's toolbar and its screen as one `clickable "Screen of Ubuntu"`
  line. An agent's click never captures the mouse (its next action would find the pointer locked).
- **The banner** names the machine while the agent's last input went to it: "Claude Code is using the machine
  “Ubuntu”" (`sdk/handsvm.js`: a machine's window says when the agent's press, move or key reached it; the call's log
  line settles it; a key or typing to a machine's window in front counts).
- **Guest passwords**: LordOS can't see the guest system's own password fields (they are pixels of another system), so
  the password exclusions above can't apply inside a machine. The agent must ask the person to type a guest's passwords;
  windows_context's description says so to every MCP client. Turn the switch on only for a machine where that is fine.
- **The machine's consents stay the person's, on or off**: the clipboard's question ("Ask before each paste") and a
  link from the guest are `handsDeny` always, and lord-server refuses natively whatever the switch says: opening the
  clipboard's way on an agent's click (`clipboardGate`), answering its question (`clipboardAnswer`), opening a guest's
  link, sending a file into the machine (`sendFile`; a queued "Open with" is marked by the sticky answer when it is made,
  `lord.hands.agentOwnsInput()`, and goes in only when it was the person's; one that can't be attributed never does), connecting or disconnecting a USB device (`usbAttach`, `usbDetach`) or changing its rules (`usbAuto`), all
  with the sticky check, turning the microphone on, and any `lord.vm.set` of a channel (Hands, Automation, the agent, clipboard,
  shared folders, transfer folder, network and ports, files, links and notifications from the guest, USB) after an
  agent's input.
- **Machines' own person-only answers stay `handsDeny`**, on or off: deleting a machine or a snapshot and going back to
  one (destructive confirmations), encryption and the recovery key, Automation's question, and this switch.
- **Not covered**: a picture is a file like any other once it is one. A screenshot of the guest the person saved, or a
  machine folder's `thumb.png` reached through Files rather than `open_path`, is the person's file, readable as any file
  of the home folder; Hands' switch governs the machine's windows and lord-server's own exports of its picture.
- **Remote Desk** stays person-only (`sdk/handsdeny.js`). How an agent could help someone else on their computer through
  it, with consent on both sides, is a design study only: [drafts/HANDS-REMOTE-SUPPORT.md](drafts/HANDS-REMOTE-SUPPORT.md).
- **Programs in the guest**: Hands clients get no `exec` or `cp`. Running programs in a machine stays in the separate
  `machines mcp` (docs/VIRTUALIZATION.md 6.15), which needs Automation on for that machine and is another MCP server the
  person adds on purpose. The two don't share a grant: Hands' prompt and banner don't cover `machines mcp`, and
  Automation doesn't let Hands in. A Hands-side `exec` with a system-layer confirmation per command is not built.
- Tests: `build/vm-test` (schema 24: its values, written only when on, refused below 24, never with the anonymity lock or
  a group), `build/vmgroup-test` (a Whonix member's file with `"hands": true` refused), `build/mcli-test` (`machines set
  --hands` and an apply file's `hands` refused), `build/hands-test` (a machine's picture black unless allowed),
  `tests/vm_model_test.mjs` (the row: off by default, the person's own, absent for anonymity and every group member),
  `tests/hands_model_test.mjs` (kind `vm`, the machine's name, the keys' gate, the banner's machine), and
  `tests/hands_vm_e2e.py` (through `lordos-mcp --headless`, a made-up machine folder in the demo home and a lord-vm
  stand-in that refuses to start anything, so no machine ever runs: off refused and black, on allowed with the banner
  naming the machine, the anonymity lock and a group with `"hands": true` refused and black again).

## The input path

The agent's pointer, wheel and keys go through lord-server's own input path, the remote desktop's (`main.c`
`hands_move`, `hands_button`, `hands_wheel`, `hands_keyev`: `remote_settle` → `dispatch_pointer` → hit test, `js_key`),
so focus, menus and Linux apps (Wayland and X11 through Xwayland) get it like real input. Never `/dev/uinput`, ydotool or
evdev. Text is typed through the active layout as the screen-sharing API types (a key per character, dead keys, an
input method's commit for what no key types; a Linux app's text-input field gets one commit); a line break and a tab are
keys of their own, and the field is checked again after each. lord-server tags it as the agent's: `lord.hands.injecting()`
and `status().events` count it. Every action passes **one gate** (`hands.c` `gate`): the ref's own node and the node under
the point (system band, protected, `handsDeny`, an authentication prompt), the ref really under the point (not covered),
never a secret field, the allowlist; for keys, the field and the node with the keyboard focus and every node they are in.

## QA mode: `lordos-mcp --headless APP`

The safest way to test an app with an agent: `lordos-mcp --headless notes` starts a **private desktop** nobody sees: a
private `dbus-daemon`, `lord-server --headless 1280x800 --hands-qa` and a demo home with a few sample files
(`Documents/Shopping list.md`, `Meeting notes.txt`, `Ideas.md`), then opens the app. The person keeps working on their own
desktop; nothing of theirs is read or touched. It has a demo identity everywhere the account could show: "Alex Demo",
login "demo", host "demo-pc" (`lord.system.info`, `lord.users`, the environment, the terminal's prompt); `tests/hands_e2e.py`
fails if the real account or host name appears in its trees. `--hands-qa` is accepted only with `--headless` (never with a monitor or
on the login screen): Hands is on and every client granted with no prompt, and there is no person to yield to. It all
ends, and the folder is deleted, when `lordos-mcp` exits. `LORDOS_MCP_SIZE` (e.g. `1920x1080`) and `LORDOS_MCP_LANG`
change the desktop. It needs `dbus-daemon` (Debian's `dbus-daemon` package).

## Code

| Where | What |
|---|---|
| `server/src/hands/hands.c` | state and policy: clients, the gate, rate limits, the calls, the log's words |
| `server/src/ui/handsbus.c` | `org.lordos.Hands1`: the uid, the pidfd, the arguments |
| `server/src/main.c` | the host: where a point or a key lands, the injection, screenshots, the panic key, `--hands-qa` |
| `server/src/hands/handsmark.c`, `handsimg.c` | what a screenshot hides (fail closed); fitting and PNG |
| `server/src/ui/js_hands.c` | `lord.hands` (desktop context only: never a community theme's or an isolated app's) |
| `sdk/handsmodel.js`, `sdk/hands.jsx` | the reader and refs; the shell's answers, the prompt, the banner |
| `apps/settings/AI.jsx` | Settings → AI → Hands |
| `sdk/handsvm.js`, `apps/machines/handsvm.js` | a machine's windows: which machine, whether Hands may use it, the banner's machine |
| `server/src/ui/js_vm.c` (`sess_hands_ok`, `agent_refused`), `server/src/vm/machine.c` (`vm_hands_allowed`) | the same, natively |
| `server/src/cli/lordosmcp.c`, `server/src/hands/mcp.c` | lordos-mcp |

## Tests

- `build/hands-test` (`make test`, ASan and UBSan): the pure checks, the policy against a fake host (the prompt per
  connection, Stop, the panic key, the person's input, the system layer, a covered ref, set-value's gate, keys into a
  password field or a denied focused node, allowlisted screenshots), a fuzz of every method's arguments, the bus's uid
  check on a private `dbus-daemon`, the pidfd, the screenshot's marks failing closed, lordos-mcp's pure parts.
- `tests/hands_model_test.mjs`: refs stay stable, password values and the system band never appear, `handsDeny` nodes
  are left out, the allowlisted blackout per layer, the prompt claims nothing is verified.
- `tests/hands_e2e.py` (run by `make test` when the themes are built): `lordos-mcp --headless` with the test hooks:
  Notes' File → Import… of a fixture file (the note exists; a GIF recorded, returned and saved only under a bare name in
  `~/Pictures/LordOS QA` of a temporary HOME); a click and a key aimed at a permission
  prompt refused and the prompt black in screenshots; the banner on the display and the person's Stop ending the agent;
  Enter and a click on a community theme's trust dialog refused, the theme left untrusted.
