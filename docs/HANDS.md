# Hands: an AI agent uses the LordOS desktop (since 0.8.9.6.2)

**Hands** (Manos) lets an AI agent use the LordOS desktop the way **Claude in Chrome** lets Claude use a browser: it
reads the windows, clicks, types, scrolls and takes screenshots. It is for **Claude Code** today and for **Alma**'s own
agent later. The maintainer approved the design on 2026-11-26 (AGENTS.md).

LordOS's desktop is drawn by lord-server from React. Every button, field, menu and list row is a node in a tree that
lord-server and the shell both know, with its text and its box. An agent can read that tree as Claude in Chrome reads a
page's accessibility tree, instead of guessing from pixels.

## Add it to Claude Code

```sh
claude mcp add -s user lordos-mcp -- lordos-mcp
```

`-s user` adds it for every project (without it, Claude Code keeps it only for the folder the command ran in). Settings →
AI → Hands shows this command with a Copy button (`<CommandBlock>`, `sdk/codeblock.jsx`); LordOS only copies it, it
never types or runs it.

Or in a project's `.mcp.json`:

```json
{
  "mcpServers": {
    "lordos": { "command": "lordos-mcp", "args": [] },
    "lordos-qa": { "command": "lordos-mcp", "args": ["--headless", "notes"] }
  }
}
```

Then turn on **Settings → AI → Hands → Settings** ("Its settings" below says where each control is). LordOS asks for your password in its own prompt ("Staying on" below); from
then on `lordos-mcp` connects with the key LordOS issued and is not asked about again. Where nothing can confirm (no
root helper, or an account without a password), the switch is for the session only and the first time Claude Code acts
LordOS asks you in a system prompt: **This session** or **Deny**.

## The tools

They mirror Claude in Chrome's. `lordos-mcp` (`server/src/cli/lordosmcp.c`, schemas in `server/src/hands/mcp.c`) is an
MCP server over stdio; each tool is one or two calls to lord-server's `org.lordos.Hands1`.

Every tool that lord-server records (all but `record`, `hands_mode`, `events` and `computer`'s `wait`) also takes an
optional **`why`**: one short clause saying why the agent makes this call. It is kept as the agent's stated reason in
the person's audit trail and changes nothing about what is allowed ("The audit trail").

| Claude in Chrome | lordos-mcp | What it does |
|---|---|---|
| `tabs_context` | `windows_context` | the windows: id, app, title, display, focused, minimized, kind (native, linux, package), frame. An isolated LordOS app (`lord-server --app mail`) brings its own surface, so its window id is `linux#N`; it is named by its real app id (`"app":"mail"`) and its kind is `package`, here and in the desktop's events (`sdk/handsmodel.js` `shownApp`, `windowKind`). Only the name: the allowlist, the person-only apps and the terminal and typed-text rules (`codeWindowKind`) still read the window manager's own word, so under an allowlist such a window is matched, and named, as `linux` |
| `tabs_create`, `navigate` | `open_app(app)` | opens an app as the launcher's search finds it: a LordOS app's id or shown name, a Linux, Flatpak or web app's shown name, its plain `.desktop` Name or a `Name[xx]` in any language the file has, `desktop:<id>` or `<id>`, a word of its name; answers its window id once its tree is there (`"ready":true`; at most 3 s, then `"ready":false`). An app that brings its own window (a Linux or Flatpak app, an isolated one) answers that window's real id (`linux#149`) once it maps (at most 10 s; none in time: `"window":null`, `"ready":false`). An isolated LordOS app that is already running is only brought forward by the launcher, so its existing window is the answer (`runningIsolated`; at most 3 s). No app of that name: "No app named …" |
| `navigate` | `open_path(path)` | a file or folder of the home folder or a disk in its default app, through `openFileWithApps` with `untrusted` (a file that would run code is only shown in Files) |
| `tabs_close` | `close_window(window_id)` | closes a window. A Linux or an isolated app's window goes when the app lets go of it (Mail's compose window saves its draft first), and the answer waits for it: `closed:true` once it is gone, at most 8 s. A window still there is never a bare `closed:false`: `{closed:false, dialog:true}` when it shows a dialog or a sheet of its own or a dialog window that belongs to it (the app is asking, for example about unsaved changes; said as soon as it is seen; a sheet an app draws by hand inside its window is known by `accessibilityRole="dialog"` on it, as the Text Editor's "Save changes?" and the Terminal's "Close this window?" say), `{closed:false, closing:true}` when it was asked and had not gone yet at the limit or when the person's input ended the wait (it may still close: `windows_context` or `events` say) |
| `read_page` | `read_window(window_id, filter, depth)` | the UI tree as text (below) |
| `find` | `find(window_id, query)` | words matched against roles, names and values; the best lines with their refs, or `No matches for "<query>"` (never a bare `done`; `read_app_log` likewise says `No log lines`) |
| `computer` | `computer(action, …, mode)` | `screenshot` (`display`, `display:<id>`, `window:<id>`), `left_click`, `right_click`, `middle_click`, `double_click`, `triple_click`, `hover` (at a `ref` or a `coordinate`), `left_click_drag` (`start_coordinate` → `coordinate`), `type` (`text`), `key` (`text`: `ctrl+s`, `Return`, `ctrl+a Delete`, the keypad's `KP_0`…`KP_9`, `KP_Add`, `KP_Subtract`, `KP_Multiply`, `KP_Divide`, `KP_Decimal`, `KP_Enter`, `Num_Lock`; `repeat`), `scroll` (`scroll_direction`, `scroll_amount`), `zoom` (`region` [x0, y0, x1, y1]); `save` on `screenshot` and `zoom` (below), `wait` (`duration`, at most 10 s); `mode` `human` or `machine` for this call (below) |
| `form_input` | `set_value(ref, value, mode)` | a text field or area, a checkbox or switch, a pop-up (`combobox`) or a segmented control (by an option's value or label: exact, then ignoring case and accents, then the one label it starts; never a disabled option), a slider; an app's own editor (a note in Notes' Edit mode, the Text Editor's document, Mail's message: the whole text is **replaced**, as one step the app's own Undo takes back; to add to what is there, click and type); never a password field |
| — | `events(after, wait, max)` | what happened on the desktop since the last call, as closed words with no content (below, "Events"); with `wait` (at most 10 s) it returns as soon as an event comes: the way to wait for a window or a dialog without a screenshot |
| — | `hands_mode(mode)` | `human`, `machine` or `default` for the rest of the session (also `lordos-mcp --mode human\|machine`) |
| — | `handoff(message, window_id, detect, timeout, point_ref, point_coordinate, picture, grant)` | passes the turn to the person for a step only they may do (a sign-in, a password, a person-only page or dialog, a final button) and blocks until it ends: `done`, `granted`, `detected`, `stopped` or `timeout`; marks the control to press, shows the steps and a picture, and can ask the person to lend a person-only window (below, "Passing the turn" and "Preparing a window") |
| `read_console_messages` | `read_app_log(app, pattern, max_lines)` | an app's own log: its file in the session's log folder (`apps/<app>.log`, a web app's `web/<app>-*.log`), else its lines of `shell.log`, through `lord.logs` (the Logs app's own access rules) |
| `gif_creator` | `record(start \| stop \| export, name)` | every action adds a frame; `export` returns the animated GIF, or with `name` (a bare file name ending in `.gif`, no folders) saves it as a new file in `~/Pictures/LordOS QA`, the only place lordos-mcp ever writes (each folder opened `O_DIRECTORY \| O_NOFOLLOW`, the file `O_CREAT \| O_EXCL \| O_NOFOLLOW`, 0600) |

There is **no `javascript_tool`**: nothing runs code. lord-server never runs a command for an agent.

Coordinates are pixels of the last screenshot (desktop points before the first one); `lordos-mcp` maps them back with the
screenshot's area (`{x, y, w, h, width, height}`: the part of the desktop it really shows, so a window that runs off the
screen maps right). Screenshots are at most 1,568 px on their long side by default; a zoom may grow up to 4 times. A
window's screenshot includes its sheets (Settings → Wallpaper's sheet, a file dialog: `wm.addSheet`), as Screenshots'
window capture does, and its own open menus and pop-ups (a pop-up's list, a context menu: the shell surfaces marked as
that window's, `handsWin`, below the system band), the capture grown to hold one that hangs past the window's edge (ws170
QA BUG-17: Settings → AI → Voice's open Language list was missing). A zoom is clipped to the desktop; only a region wholly off it is refused (`outside`).

**Saving a capture for the person** (`save` on `screenshot` and `zoom`): the agent's image is scaled for the model
(1,568 px), too small for a person reading QA evidence. With `save` (a bare file name with the same rules as `record`'s,
`.png` added when missing) lordos-mcp also asks lord-server for the same capture at its own resolution (`Screenshot`
with maxdim `HANDS_SHOT_NATIVE`: not scaled, a zoom never grown) and writes it as a new file
`~/Pictures/LordOS QA/<name>.png` (`O_EXCL | O_NOFOLLOW`, as a recording's export). It goes through the very same capture
path, so the same areas are black (protected and password areas, `handsDeny`, prompts) and it never holds more of the
screen than the agent's image does, only more pixels of it. The result says the path and the size, or why it was not
saved (an existing file is never replaced).

## The agent's cursor

The person sees the agent work, as Claude in Chrome shows its own cursor moving to each target.

- **Its look**: a violet arrow (a rounded tip at the point) with a small label, the name the client gave followed by
  "· reported" (`hands.cursor.label`): what the program calls itself, not verified, as the prompt says. The name was
  cleaned in C when the client said Hello (printable UTF-8, no control, bidi or format characters, 40 bytes at most) and
  is cut again in the shell; it is plain text. A ripple when it clicks, a short pulse at the field while it types or
  presses keys, a quick ring where a machine-mode action lands.
- **It stays for the whole session**, as Claude in Chrome's does (the maintainer's request, 2026-11-29; before, it faded
  out 4 s after each action and the person lost track of the agent). 4 s after the last action it dims a little
  (opacity 0.75, a 400 ms fade) and then sits still where the agent last acted, so it is on the display where the agent
  last acted and nowhere else. While it is the person's turn (`handoff`) it stays at its spot dimmer still (0.4), and
  comes back opaque when the turn ends or the agent acts. Only the session's end takes it away: Stop, the panic key, the
  screen locking, Hands turned off or the last agent leaving; it then fades out (400 ms) where it is. A cursor at rest
  costs nothing: no timer, no frame and no damage until its next event (`handscur_timeout` answers -1), and each fade is a
  few opacity steps over its own box (`build/engine-test`, `test_hands_cursor_persist`).
- **Where it is drawn**: lord-server draws it from C (`server/src/hands/handscur.c`) in a layer of its own at zIndex
  99.5, built once by the shell out of React's sight (`sdk/hands.jsx` `HandsCursor`, `runtime` `overlayTree`): above
  every layer a theme draws in (notification, 95) and below the system band (100), so a permission or password prompt
  and Hands' banner are always above it. It takes no clicks. Each frame of a glide changes only its position: the damage
  is its own box, with no JavaScript per frame. It is on whatever display its point is.
- **Separate from the person's pointer**, which never moves for the agent: the agent borrows the pointer's position for
  its input, the person's pointer image stays where they left it, and their next pointer input of their own (a move, a
  button, a wheel, a remote viewer's) takes it back from there before it is applied (`main.c` `hands_reclaim`).
- **Not in the agent's screenshots**: the agent sees the screen as it is, with nothing of its own over the target
  (`paint_hands_cursor`), and it is not in `read_window`'s tree.
- **Registered again by a new shell**: a theme switch (even one the agent clicked) builds the shell anew, and its
  `HandsCursor` registers its nodes again (`lord.hands.cursor`, tried again each second until lord-server takes them).
  That is not on the agent-input refusal list: lord-server takes only nodes that are a child of the root at the cursor's
  layer (99.5) and take no clicks, by id and serial (`handscur.c`), so registering gives an agent nothing.

**Human mode** (the default on the live desktop): before a click, a hover, a drag, a scroll or `set_value`, the cursor
glides from where it is (the first time, from the person's pointer) to the target along a slightly curved path, eased in
and out, in 250 to 900 ms by Fitts's law (longer for a far or small target, `server/src/hands/handsmotion.c`); it hovers
90 to 170 ms (the pointer is over the target, so its highlight shows), then the action happens. A drag carries the
cursor from start to end with the button held; a scroll comes in up to 4 steps; text is typed one character at a time,
25 to 60 ms each with a small jitter (a long text faster: at most 10 s a call), the cursor resting at the field's end.
With Settings → Accessibility → Reduce motion the glides are short (at most 120 ms) and straight. **Machine mode**
(the default of the `--headless` QA desktop): every action at once, as before; the cursor only jumps and flashes where
it lands.

**Choosing it**: Settings → AI → Hands → Settings → *Agent motion*: *Human* / *Machine* (`settings.hands.motion`, on the
`handsDeny` page, so only the person changes it; `lord.hands.motion`, which refuses a change while the agent owns the
input but takes the same values again, as a shell re-mounted by a theme switch the agent clicked sends them; the shell
sends a refused change again until it is taken); a client's own choice wins for that connection:
`hands_mode` (`SetMode` on the bus) or `lordos-mcp --mode`, and `mode` on one `computer` or `set_value` call.

**What it never weakens**: the glide itself injects nothing; the hover move and the action pass the whole gate at the
moment they happen (a target that became protected, covered or refused meanwhile is refused then); each scroll step and
each typed character passes the gate again (the full key gate before every character); a drag's drop is gated on
arrival, and if refused the button is let go where the drag began. The person's input stops an action in progress at
once ("user is active"; a held button released) and still pauses the agent 3 s; Stop, the panic key, the lock and the
switch end it. One action runs at a time (another client's input gets Busy).

- **The banner's eye** (0.8.9.6.3, the maintainer's request): an eye button in the violet pill, left of Stop (open while
  the cursor shows, crossed out while hidden; its name and tooltip *Hide Claude Code's cursor until its next action*,
  `hands.banner.hideCursor`). The person's press fades the agent's idle or resting cursor out now
  (`lord.hands.hideCursor` → `hands_cursor_hide`, the same fade as the session's end); the agent's next action that shows
  the cursor (a move, a click, typing) brings it back by itself and the eye returns to open (status `cursor`:
  `shown`, `hidden` or `none`). Hiding is the person's alone: the pill is in the system band, `hands.hideCursor` is on
  `hands_native_guard`'s refused list and refuses again while the agent's input is delivered; the agent has no way to
  hide or show it. No cost per frame: a state change and one fade.

## Passing the turn

Some steps are the person's alone: a sign-in on a web page, typing a password, a person-only page or app (Settings →
Network, Web apps, Passwords…: `Refused (hidden-from-agent)`), a dialog only they may confirm (`protected-dialog`). Before
this, QA stopped there. With **`handoff`** (approved by the maintainer on 2026-11-28) the agent does everything it can up
to that step, hands the turn to the person, and goes on by itself afterwards.

- **The call**: `handoff(message, window_id, detect, timeout, point_ref, point_coordinate, picture, grant, app)`. `message`:
  what the person should do, as short steps one per line (at most 6 lines of 160 bytes; each line cleaned in C,
  `hands_clean_steps`: no control, bidi or format characters, spaces collapsed, empty lines dropped). `window_id`: the
  window the step is in (default the one in front). `detect`: `auto` (default), `closed`, `title`, `surface` or `none`.
  `timeout`: 10 to 3,600 s (default 600). `point_ref` (a ref the agent read) or `point_coordinate` (a point of its last
  screenshot): the control the person must press. `picture`: a small picture of the window with that mark on it.
  `grant`: ask the person to lend the window (below, "Preparing a window"). `app` (with `grant`, 0.8.9.6.3): a
  person-only app or Settings page LordOS opens at the person's press and lends (below). It blocks and answers how the
  turn ended: **done** (the person pressed *Done, continue*), **granted** (the person lent the window: the grant's number, the window,
  15 minutes), **detected** (with a reason: `window-closed`, `title-changed`, `surface-closed`, `dialog-closed`,
  `prompt-closed`), **stopped** (Stop, the panic key, the lock, the switch: the agent must not go on), **timeout**. On the
  bus it is `Handoff2(sssuusii) → s` (message, window, detect, timeout, flags: 1 lend, 2 picture; ref; x, y or -1 -1;
  the first version's `Handoff(sssu)`, one line of 240 bytes, stays), which answers when the turn ends or after 20 s
  with `{"result":"waiting"}` (`HANDS_TURN_POLL_MS`), and lordos-mcp calls it again (a long-blocking D-Bus call would
  meet the bus's and the client's reply timeouts); an end that comes between two calls is answered to the next call
  with the same message. One turn at a time. `Handoff3(sssuusiis) → s` (0.8.9.6.3) is `Handoff2` and the app (64 bytes
  at most, cleaned like a name); lordos-mcp calls it only when the agent passes `app`.
- **What the person sees**: the violet pill stays at the top of every display, waiting (*<client> is waiting for your
  turn*, es: *<cliente> espera tu turno*, with **Stop** and the cursor's eye): it is what says Hands is on, and the
  maintainer wants it seen for the whole session (ws185 QA, 2026-11-29; until 0.8.9.6.2 the card replaced it). Below it,
  an amber card (`HandsTurn` in `sdk/hands.jsx`, still in the `agent` layer
  of the system band, `handsDeny`): **Your turn**, "Message from <client>, in its own words:", the agent's steps as plain
  text in a box of their own, numbered when there are several (each cut at 140 characters), the picture if asked,
  "<client> asks you to press the marked button" (es: *<cliente> te pide que toques el botón marcado*: the agent's
  request, never LordOS's instruction) when a control is marked, "Until you continue, the agent can't click,
  type or see your screen. Never tell it a password.", the lend button if asked, and **Done, continue** (es: *Listo,
  seguí*) next to **Stop**. A chime plays once when the turn becomes theirs. Nothing in the message can look like
  LordOS's own text: it is always under the line that names whose words they are, in its own box, never a title or a
  button.
- **One card, where the step is, movable**: on the display of the marked control, else of the step's window, else the
  main display (it was on every display in the first version); at the top middle below the pill unless that covers the
  marker, then at the bottom or a corner of the display (`cardPlace`). The person drags it by its title to any display
  (0.8.9.6.3: it used to stay on its own): the display under the card's top middle takes it (the nearest one when that
  point is in no display, as in the gap beside a shorter display), clamped inside it (`cardDragTo`, `displayAt`, in the
  desktop's logical coordinates, whatever each display's scale). The place is kept per display for the session; the
  display it was dragged to holds it for the rest of that turn, and a new turn starts again on the marked control's
  display, at the place kept there.
- **The marker**: a pulsing amber ring drawn by the shell in the `agent` layer, above every window and the theme's
  layers, on the control's box (`point_ref`) or around a point; it takes no clicks. Because it looks like LordOS's own,
  it goes only where the agent could click (security review of v2, 2026-11-28; `hands.c` `turn_marker`): the ref or
  point passes the same gate as a click (never the system band, an authentication prompt, a protected or password
  field, a `handsDeny` place, a person-only surface that isn't lent, a covered ref, outside the desktop or the
  allowlist), and the node must belong to the turn's own window (its frame, or a menu, sheet or pop-up tied to it: the
  shell's `owner`), else `Refused (outside-window)`. A final control may be marked; that is what it is for. It takes no
  clicks (`pointerEvents: none`), so the person presses the control through it. It works in
  any window: an agent can open Files' context menu, hover *Move to Trash* and hand off with it marked; beginning the
  turn sends no input and moves no focus, so the open menu stays open.
- **The marked press, acknowledged** (0.8.9.6.3, the maintainer's request): when the person's own primary press lands
  inside the marker's box, the ring there flashes once and fades (about half a second), the same pulsing ring moves to
  the card's **Done, continue**, and the card's line becomes "Got it, you pressed it. Press “Done, continue” when you
  are ready." (es: *Listo, lo apretaste. Tocá “Listo, seguí” para que siga.*). The turn does not end by itself (the press
  may open a dialog or need more steps): only Done, Stop, the timeout or a detection end it, as before. Only the
  person's input counts: `main.c`'s `dispatch_pointer` passes each pressed button to `hands_person_click` unless it was
  delivered for an agent (`ButtonEvent.agent`, set by `hands_button`), and `hands_person_click` ignores anything while
  the agent's input or a shell call made for it is being delivered (`hands_delivering`); mouse, touchpad, touch screen,
  tablet, a remote viewer and the test hooks all pass through it. The agent learns only that it happened: the turn's
  answer carries `"pressed":true` and lordos-mcp adds "The person pressed the marked control first." (never where,
  when or anything else). Logged as `hands: claude handoff pressed`. If the marked control moves or goes away the marker
  stays where it was, as before.
- **The picture** (`picture`): lord-server's own capture of the step's window through the agent's screenshot path
  (`hands_capture`: the system band, `handsDeny` nodes, protected fields and what is outside the allowlist black), at
  most 360 px, with the ring drawn on it in C (`hands_pic_ring`); the shell shows it as an `Image` of pixels it reads
  with `lord.hands.turnPicture()`. The agent sends no image: only which window and which control.
- **While it is the person's turn, no agent can do anything but wait**: `hands_may` answers every call but `Handoff` itself
  with `org.lordos.Hands1.Error.PersonsTurn` (`HANDS_E_TURN`), for every client: no click, key, scroll, typing,
  `set_value`, opening or closing, no `read_window`, `find`, `windows_context` or screenshot. The agent's cursor stays
  at its spot, dimmed, and comes back when the turn ends.
- **Done** is the person's alone: the card is in the system band (no agent click or read reaches it), and
  `lord.hands.resume` is on `hands_native_guard`'s refused list (refused while the agent owns the input, by origin) and
  refuses again while the agent's input is being delivered (`js_hands.c`). After the person's Done their 3-second yield
  is cleared (they handed the turn back themselves; their next input pauses the agent again as always).
- **Detection** uses only what the shell already knows of windows (the shell's `turn` op): whether the window is still
  there, its title, whether it shows a person-only surface (a person-only app, a protected window, a `handsDeny`,
  `protected` or secret node in it: counted, never read), the dialog that owns the keyboard and whether a system prompt
  is up. Never what is in them. lord-server looks every 500 ms (`HANDS_TURN_LOOK_MS`); for the first 2 s
  (`HANDS_TURN_SETTLE_MS`) a change only moves the baseline (the agent's last action settling: a page loading), and after
  that the same change must be seen on two looks in a row. `auto`: the window closed, its title changed, or the
  person-only surface, the dialog or the prompt that was up went away; `closed`: only the window closing; `title`: its
  title changing (a web page after a sign-in) or it closing; `surface`: a person-only surface, dialog or prompt going
  away, or the window closing; `none`: only Done (or the timeout). With no `window_id` the turn looks at the window in
  front when it began, which is often the agent's own terminal, whose title changes by itself (Claude Code's spinner):
  its title is then never a sign, whatever the hint (ws185 QA, 2026-11-29: a turn ended as `title-changed` after 3 s).
  A detected end may come while the person is still at
  the keyboard (a sign-in in two steps): the tool's answer tells the agent to look again and hand the turn over again if
  the step isn't over; the person's input still pauses it 3 s.
- **Logged** as closed words: `hands: claude handoff begun`, `hands: claude handoff detected title-changed`,
  `hands: claude handoff done`, `hands: claude handoff granted`; never the message.

## Preparing a window

Approved by the maintainer on 2026-11-28 as a security exception (AGENTS.md "Hands: a window the person lends"). A
person-only window or page (`Refused (hidden-from-agent)`) used to be closed to agents altogether: the agent could
prepare nothing there, and a person who doesn't know that screen was left alone with it. Now the person can lend **one**
such window to **one** agent; the agent fills it in, the person presses its final button.

- **Asking**: `handoff(..., grant: true, window_id)`. The card adds "<client> asks to fill in “<title>” for you. It never
  sees passwords and never presses the final button: you do." and **Let Claude prepare this window** (es: *Dejar que
  Claude prepare esta ventana*). With no `window_id` the window in front when the person taps is lent, and the card
  names none (0.8.9.6.3; it used to name the window in front when the card appeared, often the agent's own terminal):
  "<client> asks to fill in a window for you: bring it to the front, then press the button below."
- **An app the agent can't open** (0.8.9.6.3, the maintainer's request): `handoff(..., grant: true, app: "Backups")`
  (an id or the name the person sees: `backup`, `disks`, `settings:network`, `Settings > Network`, *Configuración ›
  Red*…; `sdk/handsmodel.js` `lendTarget`, only `LENDABLE_APPS` and `LENDABLE_SETTINGS`, the shell's `lendApp` op; never
  with `window_id` or a marker). The card's button becomes **Open Backups and let Claude prepare it** (es: *Abrir Copias
  y dejar que Claude la prepare*). Only the person's press opens it: the shell opens the app or the Settings page
  itself (`openLendTarget`) and lends exactly the window it opened (`lord.hands.grant(windowId)`, person-only like the
  rest; `hands_grant_accept_window` checks the window is that app's, or for a Settings page that it shows exactly that
  page's `handsSurface`, and lends nothing else, not even the window in front). The agent still never opens a
  person-only app or page by itself: `open_app` stays `Refused (hidden-from-agent)`, and its sentence now says to call
  handoff with `app` and `grant`. The same 15-minute rules and final controls apply. The answer is `granted` with the window and the
  grant's number, or the turn ends as usual if the person presses Done or Stop instead.
- **Only the person lends it**: the card is in the system band an agent never reaches; `lord.hands.grant` (and
  `lord.hands.renew`) are on `hands_native_guard`'s refused list and refuse again while an agent's input is being
  delivered (`js_hands.c`), as *Done, continue* does.
- **What may be lent**: the surfaces whose final controls were audited and marked, listed in one place
  (`sdk/handsdeny.js` `LENDABLE_SETTINGS`: Settings → Network, Cloud, Web apps, Users; `LENDABLE_APPS`: Backups,
  Disks). Their `handsDeny` is `'person'` (`settingsPageDeny`, `appDeny`, with a `handsSurface` key such as
  `settings:network`); every other person-only surface keeps `handsDeny` true and is never lent: Passwords, the Store,
  the installer, Remote Desktop, Imager, Force Quit, Settings → Sharing, Flatpak, Updates and Session.
  `tests/hands_deny_test.mjs` checks the lists.
- **Inside it** the agent reads the tree (`read_window`, `find`: the reader lends the `'person'` surfaces under the
  window's root, `opts.lent`), sees it in screenshots (`handsmark.c` leaves them unmarked under a lent root) and clicks,
  types, selects, scrolls and sets values (the gate: `hands_node_place` lets a `'person'` surface pass only under a node
  marked `hands_grant`). lord-server marks the lent window's roots itself (its frame, sheets, menus and pop-ups, by node
  id and serial: `main.c` `hands_grant_mark`) for that agent's calls only and takes the marks off for anyone else's
  (`hands.c` `grant_apply`); the shell's ops get the lent window's id only in that agent's calls. Every other window,
  every other person-only surface and every other agent stay closed.
- **Never, even lent**: password and passphrase fields and their values (protected, secure: refused before any lending;
  in Settings → Cloud every secret option of rclone, `IsPassword` or `Sensitive` such as S3's `secret_access_key`, B2's
  and Azure's keys or WebDAV's `bearer_token`, is such a field: only a server, port, user, Apple ID or domain stays plain,
  `sdk/cloudmodel.js` `fieldInput`, 0.8.9.6.3 security scan F3),
  permission and password prompts and everything in the system band, the lock screen, nodes `handsDeny` true inside the
  window (every destructive confirmation), and **final controls**.
- **Final controls** (`handsFinal`): `final` on `Button`, `Toggle`, `ConfirmDialog`, `Segmented`, `Dropdown`, `Checkbox`,
  `ToolbarButton` and on menu items; `handsFinal` on any `View`. `true`: final everywhere (Files' Empty Trash and Delete
  Immediately, Machines' delete and remove actions are final in their normal windows too); `'auto'` (the default of a
  primary or destructive `Button`, a `Toggle`, a confirmation's OK and a danger menu item): final inside a person-only
  surface or a lent window, nothing elsewhere; `false`: not final (pure navigation: Next, Continue, Choose…). Ambiguous
  is final. **An irreversible delete is final everywhere** (QA Round 15, HC-1): a delete with no Trash and no undo is the
  person's own press in every window, not only in a person-only surface or a lent window, so its button says `final`
  (`true`), never only `'auto'`. A destructive `ConfirmDialog` already is (it is `handsDeny`, and its `'auto'` OK is final
  inside it); a hand-made sheet or a button that deletes at once carries `final` itself: Contacts' delete confirmation
  (a contact or a group), Calendar's event Delete and a series' "this event only" / "all events" (buttons, not menu rows)
  and the confirmation "Delete calendar" now asks for, Reminders' Delete and the confirmation "Delete list" asks for,
  Mail's toolbar Delete where it deletes for good (in the Trash, or an account without one) and Quick Parts' Remove, the
  Terminal's remote delete in its files view. In an isolated app a menu row only opens such a confirmation (an isolated
  app's menu can't carry a final row: below). lord-maild also refuses an agent's mail delete for good whatever asked for
  it, a key or a menu row (lord-server marks every `delete` while an agent owns the input, `mail_agent_mark`; `maild.c`;
  `tests/mail_fixture/trash_scenario.py`); a delete anywhere else still goes to the Trash. A delete that goes to the Trash
  (Files, Notes, Fonts) stays as it is. `tests/hands_e2e.py` `contacts_final` and `tests/hands_deny_test.mjs` hold it.
  The audited surfaces mark their non-primary final actions (Forget, Disconnect, Stop using, Change password,
  the SMART tests, a permission's Allow/Ask/Deny, a schedule…). A click (left, double, right), a drag's start,
  `set_value` and a key while it has the focus are refused (`Refused (final-action)`, `HANDS_NF_FINAL` checked natively on
  the ref's node and the node hit, `main.c` `hands_node_flags`); hovering and scrolling over it are not, and the agent
  points at it with `handoff(point_ref)`. The reader shows `{final}` on it. (0.8.9.6.3, security scan F1/F2) The mark
  sits on the node that takes the keys and the value, not only on what it holds, because every final check walks up
  from the focused node: a final `Segmented`'s focusable tablist (its arrows, Home and End) and Settings' final `PopUp`
  button carry it as `Dropdown`'s button does, so an agent's Tab goes past them and its keys on one the person focused
  are swallowed (`sdk/focus.js`) and refused natively. A list that takes its keys as a listener once the person opened
  it with the pointer (a `MenuButton`'s menu, a `Dropdown`'s or a Settings pop-up's list, no node focused) never chooses
  a final item from an agent's ↓ and Space or Enter (`agentRefused`). `lord.webapps.setPermission` and
  `setUserAgent` are on `hands_native_guard`'s list too, as `perms.set` is.
- **Final steps outside a lent window too**: emptying the Trash and deleting from it for good refuse an agent's input
  natively (`fs.emptyTrash`, `fs.removeFromTrash`, their Async forms, `clean.emptyTrash` on `hands_native_guard`'s list: Files' Trash and
  its skin's button, the Dock's Trash menu, the Cleaner), and Files ignores an agent's Delete in the Trash and Empty
  Trash; a `FilePicker` with `finalPick` (Backups' destination and exclusions, which save at once) has a final Choose
  and never picks on an agent's double click or Enter. Also final: Backups' Pause/Resume, the VPN sign-in's Cancel (it
  disconnects), Cloud's account colour and Web apps' profile colour.
- **Ending an app or a process, or throwing away what was not saved** (QA Round 11, HF-1, 2026-12-15) is the person's
  own step too, outside a lent window. **Force Quit** is a person-only app (`PERSON_ONLY_APPS`): below `full` an agent's
  input doesn't open it (Flow's and Cube's crown menu, Workspaces' system menu, ❖⌥Esc, `open_app`: the launch gate,
  `hidden-from-agent`) nor reaches a window of it the person opened; its button is `final`, and `forceQuit()`
  (`sdk/appcontrol.js`) refuses an agent's input below `full` itself, whatever drew the button (Luna's skin, a theme's
  own call), with `hidden-from-agent` (`sdk/handsdeny.js` `agentInputBelowFull`, `refuseAgentInput`). Final everywhere
  too: Monitor's Quit, Force Quit and Quit All (every button that ends a process); Get Info's End and Add to blocklist;
  Sentinela's End and block and a machine's shutdown (also refused in `runSentinelaAction` and `runInvestigateAction`,
  so the alert's notification, whose buttons are drawn under the system band, can't set them off either); Machines'
  Force Off and Reset (the library's menu, the window's power button and Actions menu, the shutting-down card) and a
  group's Force Off Both (Machines' own menus now carry their rows' marks, `apps/machines/ui.jsx` `MenuItem`: before,
  `final` on one of their rows, Delete included, marked nothing); the Terminal's Close when processes are running (and
  its Enter, which the sheet takes as a listener); the Text Editor's Don't save; Mail's
  Discard of a recovered message; Databases' Discard of structure edits not applied (and ↻ while there are some). At
  `full` the agent reaches them, each action `danger` in the trail. Left as they are on purpose: graceful quits (the
  Dock's and the app menu's Quit, Machines' Shut Down: the app or the guest still asks), the AI writing panel's Discard
  (text the person didn't write), Photos' Reset (unsaved slider changes), a crashed app's Close, Flatpak's "Discard"
  of a lent copy (it goes to the Trash), and closing a Databases connection.
- **Keys in a lent window**: typing, Tab, arrows, Backspace, Delete, Escape and select all, copy, cut, paste, undo and
  redo; never Enter (it submits a form) nor another shortcut (`Refused (grant-key)`, `hands_lent_chord_ok`); a line break
  in typed text is refused the same way; a dialog of the lent window that owns the keyboard takes only Escape and Tab
  (Space and Enter would answer it).
- **It ends** after 15 minutes (`HANDS_GRANT_S`; the person's **+15 min** renews it), when the window closes or shows
  another person-only surface (another Settings page: its key changes), on **Take back**, Stop, the panic key, the lock,
  the switch or the agent leaving. (0.8.9.6.3, security scan F4) The window is looked at again before every chord of
  `key`, every piece of `type`, every character of a human-mode typing plan and before a planned click or value
  (`grant_recheck`), and the periodic look runs during a plan too: when the agent's own typing switched the window to
  another page (Settings > Network's search: "users"), the action stops there with `Refused (grant-ended)` and the grant
  ends, so nothing reaches a page the person didn't lend. The shell lends only the surfaces whose `handsSurface` key is
  the grant's (`grantKey` in the shell's ops, `key` in the status; `reachUp`, the reader and `find`): another
  person-only page of the same window stays closed even before lord-server's look. While it lasts the working pill has a second line: "<client> is preparing “Settings” ·
  14 min left", **+15 min**, **Take back**; the card shows the same line during a later turn.
- **Logged**: `hands: claude grant begun 3`, every call that went through it with the grant's number (`hands: claude
  pointer left_click ok grant 3`), `hands: claude grant renewed 3`, `hands: claude grant ended revoked 3` (or `timeout`,
  `window-closed`, `surface-changed`, `stopped`, `gone`).
- **The security-state natives stay refused**: lending doesn't touch `hands_native_guard` or the sticky
  `hands_agent_owns_input`: Cloud's sign-in, the firewall, permissions, `admin.*` and the rest still refuse while the
  agent's input is the last; the person's own click on the final button is what sets them off.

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
`window_id` `""` is the window in front with the menu bar of the display it is on (not every display's), the open menus
and the sheets; `"desktop"` is every window and shell surface. A window named by its id is that window only, with the
sheets, pop-ups and menus that are its own (and, when it is the one in front, a menu open over it): never the menu bar's
titles or the status items by the clock. `find` with a `window_id` looks in the same place (`sdk/handsmodel.js`
`readParts`, `layerParts`; `sdk/hands.jsx` `rootsFor`).
`filter: "interactive"` keeps only what can be used.

Roles come from the SDK's controls (`accessibilityRole`, `accessibilityState`, `accessibilityValue`, set on Button,
Toggle, Checkbox, RadioGroup, Tabs, Segmented, Dropdown, TextInput, TextArea, Slider, SidebarItem, the menus), else from
what a node does (a click handler or `focusable`: `clickable`). A Linux app's window is one `app` line: it has no tree in
LordOS; take a screenshot of it. An isolated system app (Mail, Calendar, Contacts and the other `lord-server --app`
apps of LordOS) is read as a native one: see "Isolated apps" below. A third-party `.lpk` app gives no tree: one `app`
line. An isolated app's `handsDeny` and
protected nodes are still out of reach: the app's engine tells lord-server their boxes, window by window, before the frame
that shows them (`BOP_HANDS_MARKS`, `app/appclient.c`, `sec/brokerhands.c`); they are black in every screenshot the agent
takes (0.8.10; "painted solid black" below), and a click, scroll or drag there is refused
(`hidden-from-agent`, `protected`), as is every key while a `handsDeny` surface (Mail's account sheets) or a protected
node is open in the app with the keyboard (`hidden-from-agent`, `password`). lord-server can't tell which of the app's
windows a box is in: every window's boxes count. After an agent's input, the next action into the app waits (at most
250 ms) for the app to take that input, get idle and say its boxes again (a `hands-sync` event it acks, or answers
`busy`), else `Refused (app-settling)`: what the agent's last click opened is never missed. An app that doesn't answer is
refused at once after that until it acks.

**An app's own editor** (0.8.10, QA ws226). Notes' editor, the Text Editor's (also the query editor of Databases) and
Mail's two message editors draw their rows by hand, so they read as a nameless `clickable` holding their first rows and
`set_value` answered `not-editable`. Now each is a `textarea` with a name in the person's language ("Note text",
"Document text", "Message", "Query"), the beginning of its text as its `value` (one line of at most 200 characters, as
every field's value: `VALUE_MAX`; the app gives the tree at most 400, `editorValue`) and a setter:

```
  textarea "Note text" [ref_31] value="# Shopping milk bread" @440,164 590x470
    text "# Shopping" @454,180 84x22
    text "milk" @454,224 34x22
```

- The rows in sight stay under it as `text` lines (`handsLines`: only a `textarea` may ask for it; every other field
  stays a leaf), so an agent reads what it read before. Nothing more of the text reaches the tree than before.
- `set_value` **replaces the whole text** through the editor's own edit path: one step of its Undo, and the app is told
  as for any edit (Notes saves the note, the Text Editor marks the document changed and asks before closing, Mail's
  draft changes). The same text set again changes nothing. A line break in the value is a line break.
- Refused honestly (`not-editable`): Notes in **Read** mode has no text area (the note is read as texts; switch to
  Edit first); the Text Editor while one of its sheets covers the text; Mail's rich editor when the message holds a
  picture or a table (plain text can't put them back). A password field, a `'never'` surface and a final control are
  refused before the setter is reached, as always; no such surface gained a setter.
- At `approve` in a terminal-risk window nothing changes: `set_value` there is refused, never asked.

**Names.** A control an agent can press, set or type into says what it is. A box that only watches the pointer for its
own sake (a `Tooltip`'s wrapper, a hand-drawn scroll bar) says `accessibilityRole="none"` and has no line: what it
holds is read as always, and an agent scrolls the view, not its bar. A `TextInput`, `TextArea` or `Slider` without a
placeholder takes the label of the `FormRow` it is in (`RowLabelContext`), or its own `accessibilityLabel`. A
`Disclosure` arrow is a `button` named "Expand" or "Collapse" with `{expanded}`; a file, a folder and a sidebar place
are `row`s (`{selected}`), found by the text they show as before. Two tests keep it so: `tests/hands_app_names_scene.mjs`
mounts every native app an agent may open over a stub and fails on a line with a role and no name, and scenario 23 of
`tests/hands_e2e.py` does the same on a private desktop with the real apps. Neither opens Camera, LordOS Studio or the
Voice Recorder (a private desktop still uses the real camera and microphone), nor a person-only app.

## Levels

Step 2 of the maintainer's Hands plan (approved 2026-12-01). Since 0.8.10. Every Hands call declares a **risk**, and
the person gives each kind of agent a **level**, a ceiling on risk. lord-server decides both; nothing an agent sends
can raise either.

### Risk

One table in `server/src/hands/hands.c` (`CALLS`): each call's word and its own risk, side by side. A call added without
its row fails the build (a size check), and a row without a risk fails `hands_risk_selfcheck`, after which `hands_init`
refuses to serve. There is no default.

| Risk | What it is | Calls |
|---|---|---|
| `read` | observes, changes nothing | `Hello`, `Status`, `Windows`, `ReadWindow`, `Find`, `Screenshot` (and zoom), `AppLog`, `SetLevel` |
| `write` | drives the desktop | `Pointer` (clicks, hover, drag), `Scroll`, `Key`, `Type`, `SetValue`, `OpenApp`, `OpenPath`, `CloseWindow`, `SetMode`, `Handoff` |
| `danger` | runs code, touches the system, does a final step | never a call's own risk: it comes from the **target** |

An input's risk is the higher of its own and its target's. The target is only known at the gate, where the click or
the key would land, so that is where it is decided (`risk_gate`, after every other check passed):

- **a place that runs what it is given** (the log's word is `terminal`). LordOS can't see inside a Linux app or a
  machine, so this fails closed (`sdk/handsmodel.js` `codeWindowKind`, `sdk/hands.jsx` `codeWindow`):
  - **keys, typed text and a paste** going to LordOS's Terminal, to a terminal view embedded anywhere, to **any Linux or
    X11 app's window**, or to **a machine's window** (its console, one of its displays, a guest's window in apps mode).
    An editor with a built-in terminal, a remote shell and a guest's console all take keys as commands. The only
    exceptions are a LordOS web app (lord-server said its process is `lord-web`), a LordOS package's own app, and a
    short closed list of web browsers by Wayland app id (`TYPED_SAFE_LINUX_IDS`: Firefox, LibreWolf, Chromium, Chrome,
    Brave, Epiphany), where typed text goes to a page or the address bar and is not run on this computer. An app with
    no app id counts. The list of terminal emulators (`TERMINAL_EMULATOR_IDS`) no longer decides this; it only tells a
    terminal's menus apart, below.
  - **a middle click** (it pastes) on any of those, and **a drag that ends** on one (the drop is a paste there).
  - **a click anywhere in a terminal's window but on the terminal view itself** (a Linux terminal emulator's whole
    window, whose menus are its own; LordOS Terminal's tabs and "+", its Preferences and Profiles windows) or on one of
    its menus (Paste).
  - **`SetValue`** into any field of a terminal's or a machine's window (Preferences' "text sent at start", a profile's
    command, a machine's shell pane would run without ever being typed).
  A plain click on LordOS's terminal view, and a plain click inside a Linux app that is not a terminal emulator, are
  `write`.
- **an Android app's window** (`HANDS_TR_ANDROID`, 2026-12-25): every input, a click, a scroll and a hover too, is
  `danger`, with rules of its own at `approve` ("Android apps").
- **a final control** (`handsFinal`: Restore, Delete, Send…) and **a person-only surface** (`handsDeny`): reached at all
  only at `full`, and counted as `danger` there, so the log says so.
  Mail's Send is refused below the controls too: every request that makes a message leave (`send`,
  `outbox-send-now`, `outbox-reschedule`, `invite-respond`) is refused at the broker while an agent owns the input, at
  every level (`mail/mailkeys.h` `mail_send_gate`; `tests/hands_e2e.py` `mail_send`). An agent writes the message;
  the person sends it. Calendar's events with guests are the same: their server would write to the guests, so an agent's
  input neither saves, changes nor deletes one (`mail_notify_gate`, `mail_agent_mark`, lord-maild's `pim.c`;
  `tests/hands_e2e.py` `calendar_guests`); an event without guests is the agent's to change (deleting any event is the
  person's own press since QA Round 15: "Final controls", irreversible deletes). The rule is kept
  where the event is stored (lord-maild, on lord-server's mark) and is about the item that is written over or removed,
  whichever request does it: a reminder request, a move between calendars, an import or the removal of a calendar are
  refused the same when that item has guests in any of its instances.
- **the catalog admin actions** an agent's input may start (`hands_admin_allowed`: the wallpaper and Studio catalog, the
  Machines image list): `danger`.

`lordos-mcp`'s tools declare a risk the same way (`hands/mcp.c` `TOOL_RISK`; a tool without one stops `lordos-mcp` at
start). `computer` is `write`; at `readonly` its read-only form is offered (screenshot, zoom, wait).

### The four levels

| Level | `read` | `write` | `danger` |
|---|---|---|---|
| `readonly` | yes | refused (`policy`) | refused (`policy`) |
| `safe` | yes | yes | refused (`policy`) |
| `approve` | yes | yes | LordOS asks the person; anything but a yes is a no (`approval`) |
| `full` | yes | yes | yes, without asking (an Android app: one yes for each, "Android apps" below) |

- **The ceiling is the person's**, per kind of agent (Claude Code, Alma, other programs), each on its own page of
  Settings → Artificial intelligence → Hands. Every ceiling starts at `approve`, which is what an agent could do before levels, less one thing:
  typing into a terminal now asks first; Alma's starts at `readonly` and never counts for more than `approve` ("Alma
  as a client"). Claude Code may be given `full`.
- **A connection may ask for less, never more**: `SetLevel` (`lordos-mcp --level readonly|safe|approve|full`, or
  `LORDOS_MCP_LEVEL`). Asking for more than the ceiling changes nothing, and a connection that lowered itself can't go
  back up. It is accepted before the person's answer, so LordOS's prompt shows the level the connection will have.
- **A ceiling changes only with the person's password** ("Staying on"): up or down, it is asked for in Settings
  (`lord.hands.confirm`, the person's only) and applied by their password in LordOS's own prompt, then at once to open
  connections. No native sets a ceiling, and the page is out of every agent's reach.
- **The approval** (`approve` + `danger`) is LordOS's own prompt in the system band: the agent's reported name, LordOS's
  own sentence, the app whose window has the keys, and what it would type or press shown as data. What the person
  approves is what they saw, so only what can be shown whole is asked for (`hands_approve_askable`): text to type or a
  list of keys, one line of at most 160 bytes (a final Enter shows as ⏎, a key pressed more than once as ×N). Everything
  else that is `danger` at this level is refused as `policy` without asking: longer or multi-line text, a **paste** (a
  paste chord, a middle click, a terminal's Paste menu, a drag dropped there: the clipboard or what is dragged is not
  what the prompt would show), any click on a terminal's menus, tabs or settings, and `SetValue` there. The prompt
  names where the keys go, from the shell's own word for the window (`sdk/handsmodel.js` `typedIntoWord`, kept by
  lord-server as the approval's `into`): "a terminal" (LordOS's Terminal, a terminal view, a Linux terminal emulator),
  "an Android app" (app id `waydroid.<package>` or Android's own window), "a virtual machine" (a machine's console,
  display or guest window) or "a Linux app"; anything else (a shell field such as Search) gets the generic "a program
  that can run commands". Only the words: the risk and whether it asks are decided as before (QA Round 15, AW-1). The
  agent types the text in short lines instead. No
  answer in 60 s, Stop, the lock screen, Hands turned off or the agent leaving: refused. A yes runs that one call,
  through every gate again, once the prompt is off the screen; it never asks twice, and it is for the window that had
  the keys when the person was asked: if another window has them at the run (it closed, another came to the front), it
  is refused (`approval`). An action that turns `danger` half-way (a Tab moved the keys into a terminal) stops there,
  refused.
- **The catalog admin actions** run only at `full` (they start inside a JS call that can't wait for a prompt).
- **The QA desktop** (`--hands-qa`): ceiling `approve` for every client, and a `danger` action is approved as its grant is
  (nobody is there). `LORD_HANDS_QA_LEVEL`, `LORD_HANDS_QA_APPROVE=ask` and `LORD_HANDS_QA_APPROVE_MS`, read only with
  `--hands-qa`, set its level and make it ask (tests).

### What `full` opens, and what nothing opens

At `full` the agent reads, sees in screenshots and uses, without a lent window: the person-only Settings pages
(Network, Cloud, Users, Web apps, Flatpak, Updates, Session), the person-only apps (the Store,
Backups, Disks, Imager, the installer, Remote Desktop, Force Quit), Mail's person-only settings sections (identities, transfer,
rules, automatic replies, inbox care, privacy), destructive confirmations, and controls marked `{final}`. They stay marked in the tree (`{person-only}` on the first lines of such a
surface, `{final}` on its final controls), each action there is `danger`, and each goes to the audit trail. Below `full`
nothing changed: those places are hidden, a lent window is the way in, and a final control is the person's.

Out at every level, `full` included:

1. **Password fields and protected nodes** (`protected`, a secure text field, Wayland's secret text input), and the
   clipboard while it holds a secret. A password field whose app shows it in clear on the person's own "Show" stays one
   (`TextInput`'s `secret`: still protected, without a value, refusing keys and `SetValue`; Imager's passwords).
2. **The Passwords app**, and **the Camera, LordOS Studio and the Voice Recorder** (see "The camera and the
   microphone" below) (`handsDeny: 'never'` on their windows, `sdk/handsdeny.js` `NEVER_APPS`), and **Settings → Privacy
   and Settings → Sharing** (`NEVER_SETTINGS`, the maintainer's decision of 2026-12-02): permissions, the firewall and
   its rules, remote desktop, SSH and screen-sharing grants decide what everything else may reach, so they are neither
   lent nor opened at `full`.
3. **Every prompt in the system band**: permission, password, keyring, administrator and screen-sharing prompts, Hands'
   own grant and approval prompts, the banner and the Your turn card, and the lock and login screens. Also the
   surfaces drawn in a window's layer that grant a permission, show a secret, sign in or are a security decision,
   marked `'never'`: a Flatpak app's folder questions and the removal of one, Mail's file pick, a community style's
   trust, a machine's recovery key, its "Allow automation" consent and its transfer-folder answers, the Terminal's
   Passwords and save-to-Passwords bars, Mail's account setup and sign-in sheets and its Accounts, Microsoft and
   Security settings sections (signing keys), Settings → Cloud's sheets (adding an account, the recovery kit),
   Monitor's per-app network switch, firewall rule sheet and blocklists, Sentinela's blocklist removal.
4. **Hands' own switch, levels, allowlist and log**: Settings → AI → Hands is `handsDeny: 'never'`, every page of it and
   its column ("Its settings").

`handsDeny` has three values now: `true` and `'person'` (a person-only surface; `'person'` may also be lent) and `'never'`
(no level opens it). In an isolated app's boxes they are kinds 1, 2 (protected) and 3 (never, or a whole-window mark
made because the boxes couldn't be told). The natives an agent's input never starts (`hands_native_guard`: permissions,
the firewall, trusting a style, power, emptying the Trash, starting a camera or a recording of the microphone…) are
refused at every level too. Sign-ins and Passwords go through the handoff.

### The camera and the microphone

**No agent's input turns the camera or the microphone on, takes a photo or starts a recording, at any level, `full`
included** (the maintainer's decision of 2026-12-04). A photo or a recording is of the person and the room, and the
light next to the lens is no question an agent may answer for them. Two rules make it true, and each holds without
the other:

- **The Camera, LordOS Studio and the Voice Recorder are `'never'`**, the class of the Passwords app
  (`sdk/handsdeny.js` `CAPTURE_APPS`, in `PERSON_ONLY_APPS` and `NEVER_APPS`). `open_app` is refused as `person-only`
  at every level, by Alma too; their windows are not read (`read_window` and `find` give the title bar, nothing of the
  inside), are black in every screenshot, take no click and no key (Space and Enter are the Camera's shutter, R the
  Recorder's Record), and can't be lent (`handoff` with `grant`): there is nothing to prepare in them that is not the
  capture itself. Being person-only alone would not have been enough, because `full` opens every person-only app that
  is not `'never'` (Backups, Disks, the Store…). LordOS Studio's panels in the capture popover of the bar (its live
  preview, the switch that gives its camera to every app, Mic Mode) are `'never'` too. Settings → AI → Hands' "Only
  these apps" no longer offers an app that no level opens.
- **The natives refuse an agent's input** (`hands_native_guard`, as `media.screenshot` and `media.screenRecord`
  already did for Screenshots): `lord.media.camera` (the Camera, and LordOS Studio's camera as a source),
  `lord.media.photo`, `lord.media.audioRecord` and `lord.studio.preview` by name; `lord.media.cameraRecord` when it
  starts a video (refused in the native, since the same call with no file ends one) and `lord.voice.dictateStart`
  (Dictation, since 0.8.10). For an isolated app the broker refuses the same (`BOP_CAMERA` `open`, `photo`,
  `record` and `mic 1`, `BOP_MIC` `1`: "hands.refused"). This closes every other way to the same natives: the Dock
  opens an app's window on a plain click (the Camera's or the Recorder's window then shows, with nothing started and
  nothing readable in it), Settings → AI → Voice's "record your own voice" sheet is an ordinary window, and an app of
  tomorrow may forget its mark. **Ending is never refused**: closing a source, stopping a recording, letting go of the
  microphone, so nothing the person started is kept running by an agent being connected.
- **Settings that are one call for on and for off** are decided in one place (`hands.c` `hands_capture_on_refused`):
  refused only when an agent's input turns capture on, never when it turns it off or leaves it as it was. "An agent's
  input" is its input being delivered, the agent's sticky input (until the person's own click or key), **or a
  JavaScript run whose origin is the agent's** (review 2026-12-05; `js.h` `js_run_origin`, as the named list's
  `hands_origin_refused`): a timer or a promise the agent's click started is still refused after the person pressed a
  key meanwhile. The video's start and Dictation use the same check. In
  **Machines** (`ui/js_vm.c`; its windows are ordinary ones an agent may use): a machine's **microphone** switched on
  (`lord.vm.sound`, running or off), a **USB camera or sound device** given to a machine (`lord.vm.usbAttach`: a
  webcam, a headset; a device that can't be told is treated as one), and a rule that gives a device to a machine by
  itself (`lord.vm.usbAuto`, and a new rule in `lord.vm.set`'s list: a rule names a maker and a product, never what the
  device is, so every new rule is the person's). In **Settings → Sound**: the input level meter and a microphone's
  wave (`lord.sound.meter`, `lord.sound.spectrum` of a source) are capture streams, so an agent that opens the page
  sees a still meter.
- **What the person saw and heard** (System Information → Report → Share on GitHub, since 0.8.10.6): the questions are `'never'`, and an agent's
  input that reached one anyway answers nothing (`apps/sysinfo/index.jsx`). Back, Skip, Continue and the rest of that window stay as they were: none gives an answer.
- **Android's microphone** (Settings → Android → Privacy, since 0.8.10.3): the switch is `'never'` (not only final
  on a person-only page, which `full` reaches), and `setAndroidMic` (`sdk/androidsys.js`) refuses an agent's input,
  as `person-only`, before it asks root anything (Claude Security F1, 2026-12-21). The choice itself is root's, as
  microG's (`android-mic` saves `/var/lib/lordos/android/.<uid>.mic` and `android-start` reads it; `mic=on` is no
  longer an argument), so no saved setting turns it on later (an older version's choice is carried to root once, at
  the first start after the update, from memory: settings migration 12); `android-mic` is an administrator request,
  refused to an agent by `hands_native_guard`. **"Save in ~/Android"** (Settings → Android → Shared folder) is the same:
  `'never'`, `setAndroidVolume` refuses an agent's input, and the choice is root's (`android-volume`, `.<uid>.volume-off`).
- **Debugging Android with adb** (Settings → Android → Debugging (adb), docs/ANDROID-ADB.md): `'never'`. The natives
  `lord.android.adbOn` and `adbOff` refuse an agent's input and are in `hands_native_guard`, `lord.admin.request` never
  sends `android-adb`, and the password comes from a secret field. adb's shell goes around the per-app permission for
  Android, Stop and the action log, so it is no way for Hands or Alma to use Android. What this can't stop: while the
  person has it on, an agent with a shell of its own can run `adb` like any other program. Typed through Hands into a
  terminal it is a terminal command like any other (`terminal`, a danger: asked at `approve`, allowed at `full`, logged as
  typing, not as what adb then does in Android).
- **Android's camera** (Settings → Android → Privacy, in development; docs/ANDROID-CAMERA.md): the switch and the choice of
  camera are `'never'` like the microphone's, and `lord.perms.set` refuses an agent the permission itself. **What an app
  opens after an agent's click** is the agent's too, for the camera and for the microphone (`droid/droidagent.h`): when the
  last input is the agent's, when it acted less than 10 s ago whatever the person pressed since, or when the last input
  that reached Android was its. The camera then stays closed and the recording muted until that stream ends. **While the camera is
  open for Android, or an Android app records with sound**, no press, wheel step or key of an agent goes to any Android
  window (`person-only`): it could be the shutter, and LordOS can't tell which app captures. What this can't catch is in that document.
- **Another device is another capture** (`hands_capture_same`: "on before" means on, and on that very device). While
  a machine's microphone is on, or as it is turned on, an agent's input can't choose another **input device** for it
  (`lord.vm.sound`'s `input`; what is on now is the running session's word, not only `machine.json`'s); the output
  device and the volume stay free. The same for LordOS Studio's camera for every app and the camera chosen for it
  (`lord.studio.set`: refused only when `on` goes on or the camera changes, so the shell re-sending the same settings
  is never refused), and in sound: un-muting a microphone or an app's recording (`setMute`), another default
  microphone (`setDefault` of a source), another port of an input (`setPort`), an app's recording moved to another
  microphone (`move`), and a card's **other profile with any input** (`setProfile`: a headset's headset mode, a
  card's "with microphone" mode, or the same number of inputs from another device; decided by the card's own profile
  data, `sndcard.c` `snd_cards_adds_inputs`; review 2026-12-05: counts are not compared, a profile's capture set can't
  be told from them). Settings → Sound's "use the headset's microphone" then leaves nothing
  waiting, so no later state makes that microphone the default (`sdk/sound.js` `apply`). A microphone's or an app's
  recording's **level raised from silence** (`setVolume` from 0 to more than 0, `snd_vol_from_zero`) is turned on like
  un-muting and refused too; lowering it is never refused. Muting, a profile with
  outputs only, "off", and everything of an output, is never refused. Choosing another camera in the Camera
  is `media.camera` again, refused by name.
- **Which microphone or camera an app uses** (after 0.8.10.5): the choice in the settings of Voice Recorder, Camera, Screenshots and
  LordOS Studio and in Personal Voice's sheet, "Record with the microphone", Mic Mode and the camera for every app. An agent
  that saved one would have the person's own next recording listen. Two layers: the shared cards (`sdk/sourcepicker.jsx`) are in a
  `<DenyView handsDeny="never">`, whatever window they are in, and every write goes through `capturePatch` (`sdk/handsdeny.js`), which
  drops only that change and refuses the input as `person-only`. So Screenshots' Options menu, which an agent may use for the rest,
  can't turn the microphone on. Turning it off is let through. Tests: `tests/source_settings_scene.mjs`, `tests/hands_deny_test.mjs`.
- **A web app's question** for the camera, the microphone, the screen, the location or notifications is drawn in the
  system band, and the native under it (`lord.webapps.answer`) is on the closed list too.

What else starts a capture, and what an agent's input can do with it (the sweep of 2026-12-04):

| Path | An agent's input |
|---|---|
| Camera, LordOS Studio (window and bar panels), Voice Recorder | refused: `'never'`, and the natives |
| Settings → AI → Voice, "record your own voice" (`media.audioRecord`) | refused by the native (before: it recorded) |
| Dictation (`voice.dictateStart`, the broker's `dictate-start`; Mail's Dictate) | refused (since 0.8.10) |
| Screenshots: a capture, a screen recording with or without the microphone (`media.screenshot`, `media.screenRecord`) | refused (since 0.8.9.6.2) |
| An isolated app's camera, photo, video, call microphone (`BOP_CAMERA`, `BOP_MIC`) | refused in the broker |
| Machines: the microphone, a USB camera or sound device, an auto-connect rule | refused when turned on (before: allowed) |
| Machines: recording a machine's window (its picture and the guest's sound, not the microphone) | not a camera or microphone capture: unchanged |
| Settings → Sound: the input meter, a microphone's wave | refused when turned on (before: the stream opened) |
| A web app's `getUserMedia`: LordOS's question | the system band, and `webapps.answer` refused; a permission the person already saved is used by the page itself (below) |
| Remote Desk (the RDP and VNC client) | plays the other computer's sound only: no microphone or camera goes out |
| Screen sharing and the remote desktop server (sound of this computer for a viewer) | started by the person's answer (`share.answer`, refused) or by a viewer who signed in, never by an agent's input |
| A Linux app (Flatpak included) | opens the devices itself: not covered (below) |

The person's own use is unchanged: their click or key is theirs (the input that came last decides), so all three
apps work as before while an agent is connected, and a recording they started goes on while an agent works elsewhere.

Not covered, said plainly: a **Linux app** or a **web app** the person already allowed to use the camera or the
microphone opens the device itself (LordOS's permission for a web app is the person's and an agent can't grant it:
`webapps.setPermission` is on the same list, and the prompt is in the system band), so an agent that clicks "start
video" in such an app, at a level that lets it click there, does turn it on. The capture indicator in the bar shows it
as for any use. And when an app asks for the microphone for the first time after an agent's click, the person's own
Allow on the prompt is what starts it.

**A card nobody answers** (QA ws226). The card waits 60 s (`HANDS_APPROVE_MS`); then it is taken down, the call is
refused as `approval` ("…they said no, or didn't answer in time"), the trail says `approval: "timeout"`, and a press
that comes late finds no card (`hands_approve_answer` takes only the card that is up). It is not a Stop: the agent is
still let in and its next call is answered. `lordos-mcp` waits for one call's answer longer than that
(`MCP_CALL_MS`, 75 s: the card's time and `HANDS_CALL_SLACK_MS`); it used to wait 30 s, gave up on the card, closed its
connection (which ended the card as "stopped") and told the agent that no LordOS session answered. A call that really
gets no answer in that time while the bus is there says so ("LordOS did not answer this call in time…"), never "no
session". Every sentence a refusal tells the agent fits `HANDS_ERROR_TEXT_MAX` (1,024 bytes) and ends in a full stop:
`lordos-mcp` kept them in 256 and the `policy` and `hidden-from-agent` ones arrived cut mid-sentence
(`build/hands-test`, scenario 24 of `tests/hands_e2e.py`).

### Android apps

(Asked for by the maintainer on 2026-12-25. `server/src/hands/handsdroid.c`, `hands.c` `droid_gate` and `droid_risk`,
`wl/wl.c` `wl_hands_droid`, `sdk/hands.jsx` `AndroidApprove`.)

An Android window is one whose client came in through lord-droid's own socket (the security context's engine
`lordos.android`), with the package that context names. A client that only calls itself `waydroid.…` is an ordinary
Linux app's window. LordOS has no tree of an Android app, so it can't know what a button does.

| Level | An input (click, scroll, hover, drag, keys, text) in an Android app |
|---|---|
| `readonly`, `safe` | refused, `policy` |
| `approve`, `full`, "Use Android apps" off (as it starts) | refused, `android-not-allowed` (kind `policy`) |
| `approve`, on | the first one asks for the app; then the person's answer decides, below |
| `full`, on | the first one asks for the app; after the person's yes nothing in it is asked for |
| `safe`, `approve`, `full`, and another app's screen is drawn in the window | refused, `android-other-screen` (kind `person-only`) |
| `safe`, `approve`, `full`, and the image doesn't say which app draws what, or doesn't keep an agent's input to it | refused, `android-unverified` (kind `policy`) |

**With today's Android image no agent acts in any Android app**, and Settings doesn't show the switch: the image doesn't say yet
which app draws each layer, nor keep an agent's input to one app. The rest of this section is what holds once it does.

- **Every layer must be the allowed app's.** An Android window keeps its app's name while a permission question, the package
  installer, the share sheet, a sign-in or the on-screen keyboard is drawn in it. So LordOS doesn't go by the window's name
  alone: Android's composer tells it, with each layer's picture, which app owns that layer, by the uid SurfaceFlinger
  recorded and never by a name an app chose (`server/protocols/lordos-layer-source-v1.xml`, `wl/droidlayers.h`; the
  image's half is LordOS-bridge's composer patch). One layer of another app, of the system, or without an owner refuses the
  whole window, not only the point under the pointer. It is asked at each gate and again as each press, key and wheel step
  is sent. This is what the refusal and its words come from.
- **Android's input dispatcher decides.** What LordOS sees is the last picture: another app's screen can come up between that and
  the press. So an agent's input goes out marked with the allowed app (`guard`), and Android's dispatcher, which knows the
  window about to get it, gives it to a window of that app's uid or to nobody. The mark stays for the whole press, drag and
  key: a move or a release goes the same way, a gesture isn't handed over to another app's window, a key makes no repeats,
  nothing that listens to all input gets it, and nothing of another app may be over the point. Such an event never goes by
  the way a person's does, not even when nobody would take it. Until the dispatcher has answered that it does this
  (`ready`), no agent acts in any Android app and Settings has no switch.
- A window whose layers are moving, a snapshot, or one covered by an overlay that has no window of its own counts as not told.

- **The switch**, "Use Android apps", is per kind of agent (Claude Code, other programs; Alma has none), off at first, on
  their page in Settings → Artificial intelligence → Hands. It is part of the grant: changed with the person's password,
  out of every agent's reach.
- **"Let Claude Code use WhatsApp?"**, LordOS's own prompt, with the verified package, a picture of the window with a
  ring where the click would land, and what LordOS can't know in plain words. *Not now*: refused, and not asked again for
  that window and connection for ten minutes. *While it's open*: that window, that package, that connection. *Always for
  this app*: that package for that kind of agent, kept in the grant file (24 at most), listed in Settings with Remove. The
  answer also lets the action shown go, once, unless it could not be shown whole.
- **At `full` that is the only question.** The same prompt, the same three answers, once for each app (or window). After the yes no
  action in it is asked for, not in an app that runs commands or installs apps either, and what only `approve` refuses (below) goes.
  The prompt says so, and has no "Ask before each click" to tick: the app is kept as one that asks, for the day the level is lowered.
  A middle click, a shortcut, a paste or a long text can be what comes first: the app is asked for, and that action, which the prompt can't
  show, isn't run by the yes; the agent sends it again.
- **"Ask before each click, key and text"** (at `approve`) is ticked at first: then each click, drag, key or text asks for itself, with the
  picture or the text. A scroll and a hover don't. Unticked, they go without a question.
- **Apps that run commands** (Termux and others) **or install apps** (stores, file managers) ask, at `approve`, for each action whatever was
  answered (`hdr_class`, a closed list of packages: one that is not on it counts as any app).
- **Refused at every level, `full` too** (`person-only`): Android's own Settings, its permission, install, share, credential
  and lock screens, its phone and system UI, Google's and microG's services, when the **window's own package** is one of
  them; any Android window with no package; and a drag that starts or ends outside the app's window.
- **At `approve` also refused:** a window that is not in front (`android-behind`; at `full` too until the app has its yes), a middle click, `set_value`, any key
  outside the approval's closed list (Alt, Super, function keys), and Ctrl+V while each action is asked about (the prompt can't
  show the clipboard). A clipboard that holds a secret is never pasted.
- **Nothing reaches the app by a side way.** An agent's click in LordOS's own panels (the emoji picker, the clipboard's
  history) doesn't paste into an Android window, at any level: the text stays copied. What the agent does there is its own
  click or key, with these rules.
  It is one gate, the last one before anything is sent to an Android window (`droid/droidagent.c`, `wl__input` in
  `wl/wl.c`), and what an agent sends must pass both of its conditions: Android has neither the camera nor the
  microphone open ("Android's camera", below), and Hands has let this very click or key through. What is sent later (a
  paste that waited, a timer, a key of the on-screen keyboard the agent pressed) never does. While Android has the camera
  or records, the agent is refused before the person is asked anything.
- **A yes is for what was seen.** The person is asked once the window has held still for 0.4 s (2.5 s at most: a video never
  does), so an app that is still drawing the last action doesn't spoil the yes. The picture the person was shown is kept, and compared with the window at every gate until
  the action's first press, key or wheel step, the last time right before it: the same window, of the same package, in
  front, at the same place, and the same picture. For a click, the window's whole width and 40 points up and down (both ends
  of a drag): only a blinking caret may differ. For keys and text, the whole window: only something as small as a clock's
  digit may (`hdr_same_picture`: the box around everything that changed is at most 4 x 48, or 24 x 48 pixels; on a real
  window a caret is 2 x 28). A chat list that sorts itself again between the question and the yes is therefore a refusal,
  and so is something that moves (a video, a spinner) in what is compared. The refusal is `android-changed`: the agent looks
  again and may ask again, once it is still. It is refused as well when the picture can't be made: nothing is asked about without one. An action the prompt
  could not show whole never runs on that yes. *What gets past:* a change that small (one digit of a number, for a key or a
  text; the caret alone, moved to another box), the 8 points at the left and right edges (a list's scrollbar fades by
  itself), a colour that changes by less than a tenth, a change outside a click's band,
  a change after the action's first press or key (the text itself changes the window), and what Android already changed but
  has not drawn yet: its app and LordOS are two programs, and a press reaches the app some milliseconds after the picture.
  Under a yes that doesn't ask for each click, and at `full` after the first action, there is no picture to compare.
- **It ends** when the window closes, the agent leaves, Stop, the panic key, a lock, Hands off, sign-out, or the switch changes.
  Only "Always" survives, and only while the switch is on.
- **The trail** names the package, carries the flag `android`, `approval: "app"` where an earlier yes was enough, and has a
  record for each answer (`android-open`, `android-always`, `android-no`). Typed text follows the trail's own setting.

**What LordOS can't tell.** Which field is a password, and that a screen is marked secure: nothing tells lord-server, so those
are **not** refused. A question an app draws by itself, in its own layer (its own payment screen, its own sign-in), is that
app's. And a screen Android opens in the few milliseconds between the composer's last look and the app getting the press
can't be caught from outside Android. A password field in an
Android app is not protected from an agent the person allowed there, and its window is in screenshots as before.


Every refusal has a machine-readable kind (`hands_refusal_kind`), passed through by `lordos-mcp` as the first word of
the error text in brackets and in the result's `_meta` (`org.lordos/kind`):

| Kind | Meaning | What the agent does |
|---|---|---|
| `policy` | the connection's level never allows it | don't retry or look for another way; tell the person |
| `approval` | the person was asked and the answer wasn't yes | don't repeat it unless asked |
| `person-only` | the person's own place or step (a password field, a prompt, a final control, a `'never'` surface) | hand off |
| `obscured`, `stale-ref`, `not-found` | the target moved or is covered | read the window again |
| `app-settling`, `user-active`, `rate-limited`, `busy`, `persons-turn` | not now | wait and retry |

A window that `windows_context` lists but that the shell has not drawn yet (just mapped, restored or brought to this
desktop, a busy shell) answers `app-settling` to `read_window`, `find` and its screenshot, not `not-found`
(`sdk/handsmodel.js` `unframedWindow`): it is there, and the agent is told to wait and try again. Minimized or on a
hidden desktop it has nothing to read: `not-found`, as before.
| `hidden-from-agent`, `allowlist`, `grant-ended`, `not-grantable`… | the refusal's own word | as its sentence says |
| `password` | a secret field has the keys or is the ref (the shell's `field`, or a protected node natively); a person-only app in front or a protected window with no such field answers `hidden-from-agent` (until 0.8.10.1 those said `password` too: the Store, QA 2026-12-14). Refused the same either way | hand the turn over |
| `stopped`, `denied`, `off` | the person ended it (`denied`: they pressed Deny on the prompt; a connection lord-server merely forgot, after Resume, an unlock or its own restart, is never told `denied`: `lordos-mcp` says Hello again and makes the call once more) | stop and ask; `stopped`'s sentence says Hands is paused and that only the person resumes it (Resume on the notice at the top of their screen, or Settings > AI > Hands) |

`tools/list` offers only the tools the connection's level allows (the level asked for until lord-server says what the
connection has; `notifications/tools/list_changed` when that differs).

### The audit trail

(Asked for by the maintainer on 2026-12-03. It took the place of the action log's short lines: `actions.log` is no
longer written; what it holds stays readable as "older entries".)

lord-server keeps **one record per agent call** that reached a connection the person let in: the inputs, the refusals
and, in a stream of their own, the looks that were let through (`Windows`, `ReadWindow`, `Find`, `Screenshot`,
`AppLog`, `Events`). Also a record for each connection let in, for the person's own doing (Hands on, off, stopped, a
ceiling changed), for each catalog admin action, and for every change to the trail itself. Not recorded: `Status`
(lordos-mcp's own poll), an `Events` poll that found nothing, and anything from a program the person never let in.

The person reads it in **Logs → "Alma - Hands"**: a table (time, agent, action, target, result, duration) that draws
only the rows in sight; the selected record with every field; a search box (names, titles, the refusal, the agent's
stated reason, typed text when it was recorded); filters by agent, action, app, window, result (ok, refused by kind,
error by word), risk, level and approval; a time range (last hour, today, yesterday, last 7 days, all, or from/to as
`YYYY-MM-DD HH:MM`); sorting by any column; counters (shown, refused, errors); and, folded under the selected record,
the system's own log lines of the 5 seconds after it (the session's files and that app's, as Logs reads them).
Settings → AI → Hands → Audit trail keeps only the trail's settings and an "Open in Logs" button.

**No agent reads its own trail.** The view and its row in the sidebar are `handsDeny: 'never'` (never read, clicked or
seen in a screenshot, at `full` either; a click aimed at it is refused `person-only`), Logs never switches to it under
an agent's input, and the natives it reads with (`lord.hands.auditRead`, `auditInfo`, `auditSet`, `auditClear`,
`auditExported`, `auditSentence`) are in `hands_native_guard` and exist only in the desktop's own context: never an
isolated app's broker, never a community theme's `lord`. No bus method and no MCP tool returns a record. The trail
reaches an agent only as a file the person exports.

#### `why`: the agent's stated reason

Every lordos-mcp tool that lord-server records takes an optional `why`: one short clause (200 bytes at most) saying
why the agent makes this call. lordos-mcp sends it with the bus method `Why(s)` just before the call; lord-server
cleans it to one line (no control, bidi or format character), keeps it for that connection's next recorded call and
forgets it with that record. **Nothing reads it but the record**: no gate, no level, no prompt. The reader shows it as
"stated by the agent, not verified". `Why` is not a call of the table: it has no risk and leaves no record of its own.

#### What a record holds

A line of JSON, written by lord-server only. The keys are a closed list; a reader must ignore a key it does not know
and must not expect any key but the first six.

| Key | Value |
|---|---|
| `v` | the schema's version: `1` |
| `seq` | a number that grows by one per record over the whole trail, across sessions and across a clearing. Among the records kept a number is never repeated; **a gap is a record that is missing** (rotated out, past its age, cleared, or deleted from outside) |
| `t`, `ts` | when the call ended: ms since 1970-01-01 UTC, and the same as ISO 8601 UTC with ms |
| `session` | one run of lord-server (`s` and 12 hex digits) |
| `type` | `call` (an agent's call), `connect` (a connection let in), `person` (the person's own doing), `admin` (a catalog action an agent's input started), `trail` (a change to the trail itself) |
| `agent` | `claude`, `alma`, `other` (what lord-server verified, "Staying on"), or `person` |
| `conn`, `agent_name` | the connection's number within the session; the name it reported (not verified) |
| `level` | the level in force for that connection: `readonly`, `safe`, `approve`, `full` |
| `call`, `action`, `amount` | the call's word (`pointer`, `type`, `key`, `read`…); its action: a click's kind, a scroll's direction (and `amount`), a screenshot's target kind, a mode, a level, `lend` |
| `what`, `detail` | for `connect`: `token`, `prompt` or `qa`, and `program=… parent=… tty=…`; for `person`: `on`, `off`, `stopped`, `resumed` (the person's Resume after a stop), `level` and its closed words; for `admin`: the action's name; for `trail`: `record-input` (`on`/`off`), `retention`, `size`, `clear`, `export`, and numbers |
| `risk` | `read`, `write` or `danger`, with what the call landed on |
| `mode` | `human` or `machine` (pointer, scroll, type, key, set_value) |
| `win`, `app`, `win_kind`, `title` | the window: its id, its app's id, `native`, `isolated`, `package`, `linux`, `web` or `machine`, and its title cut to 120 bytes; for keys into a shell surface that is no window's (Search's field, the launcher, a shell menu) and clicks on one, no `win` and no `app`, `win_kind` `shell` and its layer's name as `title` (`overlay`, `popover`, `modal`, `menubar`, `dock`: QA Round 7, A-2). **No title of a person-only or protected window**. An isolated LordOS app's window (Mail: `linux#N`, kind `package`) has that app's own id as `app` (`mail`), the one lord-server verified, as `windows_context` names it; under an allowlist it stays the word the allowlist matched (`linux`) |
| `role`, `name`, `ref`, `box` | the control the input landed on: its role, its accessible name cut to 80 bytes (any role's; none for a secret field), the ref the agent used, its box `[x, y, w, h]` in desktop points. **In an isolated app**, an action by ref names the control exactly as in a native window: the app's own engine says its role, its name and its box when it resolves the ref (`resolve`, "Isolated apps"), and lord-server checks them again (a role is a lowercase word and never `window` or `app`; a name is cleaned to one line; no name of a secret field or of a control in a person-only surface, which is flagged `person-only`). An action at a bare point there still says role `app` and the surface's box: the session sees one surface (asking the app what is at a point would be a fourth question to the app, not built) |
| `x`, `y`, `x2`, `y2` | the point the agent gave (and a drag's end) |
| `flags` | of `terminal` (what is typed there runs), `final`, `person-only`, `admin`, `lent` (through a lent window) |
| `approval` | the person was asked: `yes`, `no`, `timeout`, `stopped`; `qa`: the private QA desktop approved it |
| `result` | `ok`, `refused`, `not-found`, `failed`, `bad-arguments`, `user-active`, `rate-limited`, `busy`, `persons-turn`, `stopped`, `off` |
| `refusal`, `refusal_kind` | the refusal's word, and its kind ("Typed refusals") |
| `ms` | how long the call took, an approval's wait and a human-mode action's frames included |
| `ev` | the first and last sequence number of the desktop events ("Events") recorded while it ran |
| `why` | the agent's stated reason (above) |
| `input` | `{kind, len, repeat?, text?}`: `text`, `keys`, `value`, `path`, `query`, `pattern` or `message`, its bytes, a key's repeat. `text` only while "Record what agents type" was on |
| `suppressed` | refusals at the door that were not written before this record (below) |

Never in a record: screen content, a tree, a screenshot, a clipboard, a value read from a field. Nothing of a place no
level opens (a password field, a prompt, a `'never'` surface): a refusal there keeps the app and the refusal's word and
drops the name, the title and the whole `input`, its length too. Nothing of a person-only surface an agent at `full`
acted in but that it was one: no name, no title, no typed text.

**"Record what agents type"** (Settings → AI → Hands → Settings; the person's alone like the rest of those pages; off
by default).
Off, an input's record holds its kind and length. On, it also holds the text typed, the keys pressed, a `set_value`'s
value, an `open_path`'s path, a `find`'s query, a log pattern and a handoff's message, a terminal's commands like any
other. Typed text can hold private data: the page says so. A password field is never reachable, so nothing typed
there exists to record, switch or not.

#### Where it is kept, and for how long

`~/.local/state/lordos/hands/` (0700; in `fsops_protected` and out of `fsops_readable`, by its real path too), every
file 0600, written by lord-server only (`hands/handsaudit.c`):

| Files | Hold |
|---|---|
| `audit.jsonl`, `audit.1.jsonl` … | every input, refusal, connection, the person's doing, catalog actions |
| `audit-reads.jsonl`, `.1` … `.3` | the looks that were let through |
| `audit-control.jsonl`, `.1` | what the person did to the trail: recording typed text on or off, retention, size, a clearing, an export |
| `audit.conf` | the three settings below. A file not exactly in lord-server's form is read as the defaults, so recording typed text is never turned on by a rewritten file |

Three streams so that one cannot push another out. An agent reads many times a second: its looks rotate only among
themselves. Limits, the person's own (Settings → AI → Hands → Audit trail):

- **Size**, 64 MiB by default (16 to 1024). The actions get three quarters in 8 segments, the looks a quarter in 4. A
  full segment becomes `.1`, each older one a number more. The looks drop what is over their share. The actions drop
  their oldest segment over their share **only once it is a day old**, or when they reach 4 times their share: a burst
  of inputs cannot scroll the last day away short of that hard cap. The control stream is two segments of 256 KiB,
  outside this size. The folder therefore never holds more than 3.25 times the size set, plus 512 KiB of control and
  the old `actions.log` files (512 KiB at most): 208 MiB at the default.
- **Age**, 30 days by default (1 to 3650; the page offers 7, 30, 90 and 365): a segment whose last record is older is
  deleted, at the start, at each rotation and every hour. Never the control stream, never the old `actions.log`.
- **Clear** (the person's, confirmed): every action and look is deleted, the old `actions.log` too. The control stream
  stays and gets the record of the clearing; clearing again cannot remove it.

Each of those changes is itself a `trail` record in the control stream.

**What an agent cannot do to it.** It has no call that deletes, truncates or rotates. Flooding with looks fills only
the looks' stream. Calls refused at the door (Hands off, stopped, the person's turn or input, the rate limit, an
approval waiting) are written at most twice a second with a burst of ten; the rest are counted and the next record
says how many in `suppressed`. Everything else passes the calls' own rate limits first (8 inputs, 10 looks and 2
screenshots a second), so the actions' stream grows by at most about 3 KiB a second without typed text and about
20 KiB a second with it recorded: at the default the day's floor holds for more than two hours of the worst flood,
which the person sees on their screen and can stop. What stays true is in "What levels don't cover": the files are
the person's, and a program running as the person (a command typed at `full`) can delete them. The `seq` gap shows it.

**Cost and loss.** Nothing calls `fsync`, so a frame never waits for a disk. An action's record is written as it comes
and its writeback is started at once: lord-server crashing loses none; the machine losing power may lose what the file
system had not committed (5 seconds with ext4's defaults). Looks wait in memory until 64 of them, 32 KiB or one second
have gathered, an action's record is written, or the trail is read: a crash loses at most that many looks, never a
refusal or an input. A torn last line gets its line break at the next start, and the next record starts its own line.

#### The exported file: the contract for a self-audit tool

Export (Logs → "Alma - Hands" → Export…; the person's alone, the file chosen in the system's file dialog) writes what
is filtered now, oldest first, as JSON Lines or as CSV. Typed text is in it only if it was recorded. The export is
itself a `trail` record.

**JSON Lines** (`.jsonl`): the first line is the header, then one object per line, all in the order things happened.

    {"type":"header","format":"lordos-hands-audit","schema":1,"file":"jsonl","lordos":"0.8.10","build":"…",
     "exported":"2026-12-03T10:55:01.000Z","from":"2026-12-03T03:00:00.000Z","to":null,"filters":{"agent":"claude"},
     "records":412,"typed_text":"not-recorded","system_log":true,"fields":{"seq":"…","why":"…"}}
    {"type":"action","kind":"call","stream":"actions","seq":5928,"t":1796286124621,"ts":"2026-12-03T08:22:04.621Z",
     "session":"s5ce9e0000001","conn":1,"agent":"claude","agent_name":"Claude Code","level":"approve","call":"pointer",
     "action":"left_click","risk":"write","mode":"human","win":"notes#1","app":"notes","win_kind":"native",
     "title":"Shopping list","role":"button","name":"Delete","ref":"ref_42","box":[100,200,120,28],"x":160,"y":214,
     "result":"refused","refusal":"policy","refusal_kind":"policy","refusal_text":"Refused (policy): …","ms":2,
     "why":"remove the old note"}
    {"type":"log","t":1796286124700,"ts":"2026-12-03T08:22:04.700Z","level":"error","source":"apps/notes.log",
     "id":"notes","message":"TypeError: …"}

- `header`: `format` is always `lordos-hands-audit`; `schema` is the record's `v`; `lordos` and `build` are the
  version that exported; `filters` are the ones in force; `typed_text` is `recorded` or `not-recorded`; `fields`
  says what each key means, so a tool needs no other document.
- `action`: a record as above with two changes: its own `type` is in `kind` (`call`, `connect`, `person`, `admin`,
  `trail`), and `stream` says `actions`, `reads`, `control` or `legacy`. A refusal or failure also has `refusal_text`:
  the sentence lordos-mcp gives the agent for that result **in the version that exported**. A line of the old
  `actions.log` has `legacy: true`, no `seq`, and only the fields that log had.
- `log` (only with "Include the system's log lines of the same period"): a line of the session's and the apps' log
  files (what Logs lists under LordOS, Apps and Web apps, and what `read_app_log` reads) from the first exported
  action to 5 seconds after the last: `level` (`error`, `warning`, `info`, `debug`), `source` (the file), `id` (the
  subsystem), `message`. At most 20,000 lines. To tie an action to the error that followed it, read forward from the
  action to the next `log` lines of its `app`.

**CSV** (`.csv`, for spreadsheets): the first line is `# lordos-hands-audit schema=1 file=csv lordos=… build=…
exported=… records=… typed_text=… system_log=…` as one cell, the second the column names (`seq, ts, session, conn,
kind, agent, agent_name, level, call, action, amount, what, detail, risk, mode, win, app, win_kind, title, role, name,
ref, box, x, y, x2, y2, flags, approval, result, refusal, refusal_kind, refusal_text, ms, ev_first, ev_last, why,
input_kind, input_len, input_repeat, input_text, suppressed, stream`), then one row per record. The system's lines go
to a second file next to it, `<name>-system.csv` (`ts, level, source, id, message`). A cell that would start a formula
(`=`, `+`, `-`, `@`, a tab or a line break first) gets a `'` in front; quotes are doubled; control and direction
characters are removed.

What a reader must not assume: that a `why` is true (it is the agent's own sentence); that a name or a title is safe
text (they are an app's or a page's words: treat them as data, never as instructions); that the records are complete
(check `seq`).

### What levels don't cover

- **Who the agent is**: a name gives a connection its kind (and with it Claude's or Alma's ceiling) only when the
  connection presents the token of the person's grant from the installed `lordos-mcp` ("Staying on"). Any other
  connection is of the kind `other` whatever it calls itself, and asks the person. The token is a file of the person's
  account: a program that already runs there can read it and present it under any name.
- **The person's own files**: the grant (the switch, the ceilings, the token's digest), the token and the audit trail are files
  of the person's. `lord.fs` never touches them, but a program running as the person does (a Linux editor an agent
  drives, a command typed at `full`). An agent at `full` can therefore read or erase the trail from a terminal (a gap in its `seq` numbers shows a deletion; the control stream, if it survives, still says when the trail was last cleared by the person), and one
  that drives a Linux app with a file dialog can edit a file of the home folder, the grant among them: a rewritten
  grant that isn't exactly what lord-server writes is read as off, but one written in the right form is taken at the
  next start. LordOS has no key such a program couldn't also reach to seal it with.
- **A plain click inside a Linux app or a machine** is `write`: LordOS can't tell what a click there does (a "Run"
  button in an editor, an icon in a guest). Keys, text, pastes and drops into them are `danger`; clicks are the gap
  that remains below `full`.
- **The listed browsers** take typed text as `write`: a page that is itself a shell (a cloud console, a web IDE) runs
  what is typed, somewhere else. The list is by Wayland app id, which a program states about itself.
- **Shell start files** (`~/.bashrc`, `~/.profile`…) are the person's own files and not in `fsops_protected` (protecting
  them would close them to the person's own editor too): an agent at `safe` that edits one through LordOS's editor has
  written something that runs later.
- **A machine's "Allow automation"** is closed by its `'never'` dialog only: the setting travels in the same native as
  every other machine setting, so `hands_native_guard` has no name of its own for it.
- **An isolated app's person-only surface at `full`** is not counted as `danger` (lord-server knows its box, not the
  control's flags), though it is logged; while one of its password fields shows, every key into that app is refused.

## Its settings

Settings → Artificial intelligence has a menu (docs/SETTINGS-MENUS.md), and Hands is its last group, "Hands: mouse and
keyboard": one row and one short page per entry (`apps/settings/HandsPage.jsx`; the pages were approved by the maintainer
on 2026-12-04, the menu on 2026-12-29). The Hands card's "Settings →" opens the page that fits.

| Entry | What is on its page |
|---|---|
| **Claude Code** (badge: connected / not connected) | its level and what the levels mean; "Connected now" (the program, how it was let in, what started it, its actions in this session) with **Stop**; "Add it to Claude Code": the two commands, each with Copy |
| **Alma** (badge: local) | "Let Alma use this computer" (part of the grant: the password confirms it); its level, with **Full control** shown and not choosable, since Alma never goes above **Ask me** ("Alma as a client"), and the sentence about its cards and its 12 steps; the installed model with a link to the Brain's page; "Ask Alma to act…" |
| **Other programs** (how many are connected) | their level, that any other program asks every time, and their connections with Stop |
| **Installed skills** (how many apps declare skills) | a card per app that declares skills (its icon and name, its actions in a line, "N actions · from LordOS"); for the card chosen, a table: **Action** (the first way people ask for it in the desktop's language, English when the skill has none), **How Alma does it** (the skill's `how` sentence, each control under the name the app draws it with), **Type** ("Only looks" for `read`, "Acts: asks first" for `write`) and **Who uses it** (Alma). **View the declaration** shows that app's skills as a readable Markdown document with Copy; **Export…** writes it to the person's Downloads as `.skill.md`, **Export JSON** as `.skill.json`. See "The Skills pages" below |
| **Available skills** | "Skills from other developers arrive with LordOS 1.0.", and the names of LordOS's own apps that declare none on purpose, with why ("They work with passwords, disks, software, the screen, the camera, the microphone or a terminal. Those stay in your hands, so Alma is told nothing about them."). No counts, nothing to get |
| **Hands settings** | "Hands is paused" with **Resume** first while it is paused; the switch; agent motion (Human / Machine); "Record what agents type"; the apps an agent may use; what an agent can and can never do |
| **Audit trail** | how long and how much is kept, "Clear the trail…", "Open in Logs" |

- **One change, one password.** The switch, the three levels and "Let Alma use this computer" are one draft across the
  pages: "Confirm this change with your password" shows on whichever page the person is, and OK asks for all of it at
  once (`lord.hands.confirm`), exactly as the single page did.
- **Stop** is the same on every page that lists connections: it stops every agent and pauses Hands.
- **Which page opens.** A page is a place of the AI section (`apps/settings/subpage.js`): `hands/claude`, `hands/alma`,
  `hands/other`, `hands/installed`, `hands/available`, `hands/settings`, `hands/audit`; another app opens one with
  `wm.open('settings', { args: { section: 'ai', page: 'hands/alma' } })`. A bare `hands` (the Hands card, an older
  link) opens Hands settings while Hands is paused; else the page chosen last while this Settings window is open;
  else the agent that is connected (Claude Code, or Other programs when only one of those is); else Hands settings
  (`handspagemodel.js` `handsDefaultPage`). Closing the window forgets the page.
- **Search.** Settings' search finds the AI section by every row of these pages; picking it opens the first row of the
  menu whose name or page has what was typed, Hands' rows last (`searchmodel.js` `searchPlace`; the words are generated,
  `tools/gen-settings-search.mjs` `ROW_KEYS`).
- **A narrow window** (under 860 px) has no room for the menu's column: the menu is the section's first page, and "‹" in the
  title bar goes back to it.
- **The Skills pages** (`apps/settings/HandsSkills.jsx`; pure part in `handspagemodel.js`, tested by
  `tests/hands_skills_model_test.mjs`; the mockup was approved by the maintainer on 2026-12-04). They show "App skills"
  (below) and change nothing:
  - **The same list Alma is given.** The page reads the launcher's apps through the rule Alma's loop reads them with
    (`sdk/almaskills.js` `declaredSkills`, then `skillsOf`): a system app's well-formed skills and nobody else's. A
    package's or a Linux app's `skills` are not read, so they are not listed. The sentence in "How Alma does it" is
    `skillHow`, the same text that goes into Alma's line; it is English in every language, because it is written for
    the model, and the page says so under the table.
  - **View the declaration** shows the app's skills **as a person reads them, in Markdown, never as JSON** (the
    maintainer's decision, 2026-12-04): `# <App name>`, then for each skill `## <title>`, its **Type** ("Only looks" or
    "Acts: asks first"), **How Alma does it** (the sentence with every control under its name) and **Ways to ask** (the
    phrases of the desktop's language, English when the skill has none in it). It is made from the validated skills by
    a pure function (`handspagemodel.js` `skillsMarkdown`; a text of a manifest is one line and can start no heading,
    list or emphasis of its own) and drawn with the SDK's own `<Markdown>` (headings, lists), as Notes and Help draw
    theirs. **Copy** copies the Markdown. It is text, never a field: the page has no way to change a skill. The
    manifest stays JSON and stays the source; `sdk/almaskills.js` validates it as before.
  - **Export…** writes that Markdown as `<app-id>.skill.md` in the person's Downloads (xdg-user-dirs) with
    `lord.fs.write`, the path every file Settings saves in the home folder goes through, and says "Saved to
    ~/Downloads/…". **Export JSON**, a smaller button beside it, writes the machine's form, `<app-id>.skill.json`
    (`{ "app": "<id>", "skills": [...] }`, the skills as they were read). A file that is there is never replaced:
    the next one is `<app-id>-2.skill.md`, then `-3` (`skillExportPath`). No new native, no new permission.
  - **In a window under 1080 px** the table becomes a block per action (its name and type, then the sentence).
  - **Not built, waiting for the maintainer's approval:** editing a skill, importing one, switching one on or off, and
    skills from other developers. The pages draw no control for any of them.
  - **Who uses them, as it is today:** Alma only. `lordos-mcp` does not hand the skills to Claude Code or to any other
    program, so the page does not say they do.
  - Each of the two pages is a `handsDeny: 'never'` root of its own besides being drawn inside `HandsDetail`'s.
- **Never an agent's.** The group in the menu, at every width, and every page are `handsDeny: 'never'` (the menu's own box
  for a group, `MenuGroup` in `sdk/settingsmenu.jsx`, and `HandsDetail`; nothing of Hands is drawn outside them), an
  agent's arrows stop before the group and its Enter on one of the rows is refused, the trail's Clear is asked in a `'never'` dialog, and each native the pages
  call is refused to an agent's input as before. `tests/hands_deny_test.mjs` checks the roots;
  `tests/settings_hands_scene` reads the window the way an agent does, at `full` too, and finds none of it (on
  Installed skills as well: no action's name, no button, no exported file's name).

## Staying on

Step 3 of the Hands plan (approved by the maintainer on 2026-12-01; `server/src/hands/handsgrant.{c,h}`).

**Hands stays on until the person turns it off**: across a logout, a restart and a power off. Turning it on, changing
the level of a kind of agent (up or down) and turning it off are each **confirmed with the session's login password,
in place** (the maintainer's decision of 2026-12-02):

1. In Settings → AI → Hands the person sets the switch (Settings) and the levels (each agent's page) and presses OK,
   shown on whichever of those pages they are: the change is one for all of them (`lord.hands.confirm`, refused to
   an agent's input by name and again in the native; the pages are `handsDeny: 'never'`). Nothing changes yet:
   lord-server only remembers what was asked for, for five minutes.
2. LordOS's own prompt opens in the system band (`sdk/hands.jsx` `HandsConfirm`): `handsDeny: 'never'` and protected,
   so no level opens it and every capture shows it black. It says exactly what is being confirmed: Hands on or off, and
   each level that changes, by kind of agent. Cancel applies nothing. When it closes by itself (the change waited five
   minutes, or its field was closed by its own five minutes or the lock), the page that asked says so: nothing changed,
   and OK asks again.
3. **The password never exists in JavaScript.** The prompt's field is a secret field (docs/TEXT-INPUT-SECRET.md,
   `server/src/secret/secfield.c`): while it is open lord-server takes this computer's keys itself, before the shell
   sees them, into a locked page of its own; the shell learns only how many characters there are (for the dots) and
   that Enter or Escape was pressed. No native returns the text. Keys from an agent, a remote viewer or the test hooks
   are dropped while it is open, and opening one is refused while an agent's input is the last input. On Enter or OK the
   shell passes the field's handle to `lord.hands.confirmPassword` (the person's only), which consumes the buffer once,
   in C: straight to the root helper's closed action **`user-verify`** (`server/src/users/users_admin.c`), then wiped,
   as it is on Cancel, Escape, the lock, a stop and after five minutes. JavaScript can't send `user-verify` itself
   (`lord.admin.request` refuses that one action). The buffer is not "encrypted": a key in the same process would be
   theatre.
4. `user-verify` answers one question as root: is this the session user's own login password? The user is always the
   account the helper was started for, never an argument; the password is the request's argument on the helper's socket
   (never argv, never the environment), is never logged, and is wiped. It answers yes or no and nothing else, and it
   keeps its own limit on guessing, per uid, in a file only root writes (`/run/lordos/user-verify.<uid>`,
   `server/src/users/verify_limit.{c,h}`): one attempt at a time, 2 seconds before a wrong answer's reply, and after 5
   wrong answers in a row no attempt is taken for 5 minutes (the reply is "locked" without the password being looked
   at). A right answer forgets the count. A wrong answer is a line in the system's auth log, without the password.
5. On a yes, lord-server applies the change that waits (`handsgrant_verified`), and only that one: each change has a
   number, taken when the password is sent and given back with the yes, and while an answer is awaited no other change
   can be asked for nor the waiting one cancelled. A wrong password, the lockout, Cancel and the five minutes running
   out apply nothing.

The same count guards the other place that tells whether a password is the user's: `user-passwd`'s check of the
current password goes through the same lock, delay and lockout, so there is one limit on guessing and no second
oracle. The helper wipes what a request leaves in its read buffer, for every action.

The earlier design, a trip through the lock screen with lord-sessiond's "password verified" notice applying the change,
is gone: the in-place prompt covers every session that has the root helper, and a session without it had no login
screen either. That notice now only ends a hold that was the screen locking (below).

**An account without a password** has nothing to confirm with. lord-server learns it when the grant is loaded, by
asking `user-verify` with no argument: that question counts no attempt and can never be a yes (it answers "no password"
or a neutral refusal). From then on, in that session, Hands is the session's alone, as described under "Where nothing
can confirm" below: the persistent grant can't be turned on, and one turned on earlier (the password was removed or
the account locked since) is **not in force**: its token opens nothing and its ceilings don't apply. Settings says so
and offers to turn that kept grant off, which needs no password there; lord-server accepts only off or a lower level
without one (`handsgrant_lower`), never on or a raise. Set a password in Settings → Users to use the grant again.

**The token.** Turning Hands on writes 32 random bytes (64 hex digits) to `~/.local/state/lordos/hands/token` (0600, in
a 0700 folder that is in `fsops_protected` and out of `fsops_readable`). `lordos-mcp` reads it and presents it with
`Hello2(name, token)`. lord-server keeps only its SHA-256, with the switch and the three ceilings, in
`~/.local/state/lordos/hands/grant`, read strictly (the file must be, byte for byte, the six lines lord-server writes for its values; anything else is
"off, every level `approve`").
A level change keeps the token; turning Hands off deletes it, and turning it on again issues a new one.

**A connection with the right token**, from the `lordos-mcp` installed next to lord-server, is granted with no prompt.
lord-server holds the process by the bus's ProcessFD (a pidfd), compares the file it runs (`/proc/<pid>/exe`) with the
installed `lordos-mcp` by device and inode (a path's text says less: a replaced file reads "(deleted)", another mount
namespace spells it differently) and checks the process is still alive afterwards. **Any other connection** (no token,
a wrong one, another program presenting the right one) asks the person with the system prompt as before.

**The kind is what lord-server verified, never the name on the wire.** A token connection is `claude` only when the
program that started `lordos-mcp` (its parent process, read from `/proc`) is a file named exactly `claude`; no
connection is ever `alma` (Alma is lord-server's own client: "Alma as a client"); everything else, and every connection
without the token, is `other`. The name a connection reports ("Claude Code") is a label shown to the person and picks
no ceiling. For every connection lord-server reads the program, its parent program and its controlling terminal,
shows them in Settings → AI → Hands, on Claude Code's page or Other programs' (the parent's whole path, so the person sees where that "claude" really is) and,
when the connection is let in (by the token, or by the person's yes), writes their base names to the audit trail
(`claude connect token program=lordos-mcp parent=claude tty=pts/3 ok`). A connection nobody allowed leaves no line.

**A record and a bar, not a wall.** These checks stop a program from simply calling itself Claude or presenting the
token from its own code. They do not stop a program of the same account that starts the real `lordos-mcp` and speaks
MCP on its standard input, keeps the socket of one that is running, or names its own file `claude`: it gets what
`lordos-mcp` gets, at the kind its parent's name gives. Same-user programs are one trust boundary ("Threat model").

**Stopping is never behind the password, and Stop stays a kill switch.** The banner's Stop and the panic key work as
before. After any stop (Stop, the panic key, the screen locking, Hands paused) the token is **held**: a new connection
that presents it is not let in silently (an agent would just reconnect). It asks the person with the normal prompt and
is of the kind `other`, like any connection without a token. The hold ends when the person says so: **Resume** on
the "Hands is paused" notice (where the banner was, in Alma's panel and at the top of Settings → AI → Hands →
Settings: "The banner"; `lord.hands.unhold`, the person's only; no password, since the grant never left), their
**Allow** on a prompt, or, for a stop that was only the screen locking, **their password on the login screen** (the
person is back; an unlock without a password ends nothing). A Stop or the panic key is never undone by unlocking. A
new session starts with nothing held. A confirmed change lifts a hold only when it turns Hands on from off; changing a
level while it is on leaves a Stop in place.

**Where nothing can confirm** (lord-server has no root helper: it wasn't started as a session, as on a developer's
build; or the account has no password), there is no persistent grant: the switch is for the session, every connection asks (a token left by a grant
confirmed in another session opens nothing there, and that grant's ceilings don't apply), every kind's ceiling is
`approve` and can't be changed. On the private QA desktop (`--hands-qa`) nothing of this applies.

**The limit, said plainly.** The token and the grant are files of the person's own account. A program that already
runs there (and an agent typing in a terminal is one) can read the token, run `lordos-mcp` itself, or rewrite the grant
in the right form for the next start. What the password and the token give is: nothing in LordOS's own reach (an agent's
clicks and keys, `lord.fs`, the Settings page) turns Hands on, raises a level or names itself Claude; and the person no
longer answers a prompt per connection.

## Events

Step 4 of the Hands plan (approved by the maintainer on 2026-12-01). An agent used to find out what happened by taking
a screenshot or reading a tree again. Events tell it in a few bytes: "a window opened", "the dialog closed". They
complement the tree and never replace it: an event says that something happened, never what a window shows.

### The rules every event follows

- **Only while Hands is on.** `hands_serve` turns the ring on (`handsev_enable`), turning Hands off empties it. Nothing
  about the desktop is recorded while Hands is off, and the shell doesn't even look (its watcher runs only while Hands is
  on and an agent is connected).
- **No content.** An event is `{seq, t, src, kind[, app][, win][, detail][, n]}`: a source (`hands`, `desktop`, or an app's id
  for its own events), a kind from that source's closed vocabulary, the app's and the window's ids as `windows_context`
  gives them, and a detail of closed words and numbers (`key=value,key=value`). `handsev_emit` refuses any byte outside
  `[a-z0-9._:-]` in a source or a kind, outside that plus `= ,` and a space in a detail, and outside
  `[A-Za-z0-9._:#@+-]` in an id; it never cuts or cleans, it refuses. A window's title, a notification's words, a
  dialog's text, a sender or a subject can't be put in one, whatever a producer does. The desktop's kinds are checked
  again against lord-server's own list (`hands_desktop_event`), so the shell can't invent one.
- **Nothing from inside a person-only place.** A window of a person-only app or a protected window is told to open,
  close and take the focus, exactly as `windows_context` already lists it; its dialogs and sheets are not told. A dialog
  only the person answers says `person-only=1` and nothing else.
- **An allowlist filters them.** With Settings → AI → Hands limited to some apps, an agent is told Hands' own events,
  the desktop's that name no app, and those of the allowed apps; the rest are skipped and not counted as missed.
- **Bounded.** A ring of 256 events (`HANDSEV_RING`); older ones are dropped and counted in `missed`. The shell tells at
  most 48 events per look. Sequence numbers only grow and are never reused in a session.
- **Something happened, once.** The same event (source, kind, detail and ids) coming again within 10 s
  (`HANDSEV_SAME_MS`) of the last time is that event happening again, not a new place in the ring: it moves to the
  front under a new number with a count, `"n"`, and its `t` and `seq` are those of the last time. A reader that had
  read it is told again (so `wait` still returns), and a hundred of them hold one place. An app tells an event when
  something changed, not each time it reads the same thing again: a list read again that holds as many as before is
  not `list-loaded` (QA ws219: Mail said it at every reload, several a second, and filled the ring).
- **No source owns the ring.** A source may hold at most 192 of the 256 places (`HANDSEV_SHARE`); past that its own
  oldest event goes, never another source's, so the last 64 events of everything else are always there to read.

### The vocabulary

| Source | Kind | Detail | Told by |
|---|---|---|---|
| `hands` | `on` | | `hands_serve` |
| `hands` | `agent-connected`, `agent-left` | `agent=claude\|alma\|other` | the person's Allow, the connection's end |
| `hands` | `stopped` | `why=stop\|panic\|locked\|off\|failed` | `hands_stop` |
| `hands` | `level-changed` | `agent=…,level=readonly\|safe\|approve\|full` | the person's change of a ceiling |
| `hands` | `approval-asked` | `agent=…` | an `approve`-level call waits for the person |
| `hands` | `approval-answered` | `answer=yes\|no\|stopped` | their answer, the limit, Stop |
| `hands` | `turn-started` | `agent=…` | `handoff` |
| `hands` | `turn-ended` | `result=done\|detected\|granted\|timeout\|stopped…` | the turn's end |
| `hands` | `window-lent` (`win`), `window-returned` | `why=revoked\|timeout\|gone\|replaced\|stopped…` | a lent window |
| `desktop` | `window-opened` (`app`, `win`) | `kind=native\|linux\|package` | the shell |
| `desktop` | `window-closed`, `window-focused`, `window-minimized`, `window-restored` (`app`, `win`) | | the shell |
| `desktop` | `dialog-opened`, `dialog-closed` (`app`, `win`, or `of=desktop`) | `person-only=1` | the shell's dialog stack, and a sheet an app drew by hand in its window and marked `accessibilityRole="dialog"` (the Text Editor's "Save changes?", the Terminal's "Close this window?": `sdk/handsmodel.js` `handDialogs`, QA ws226) |
| `desktop` | `sheet-opened`, `sheet-closed` (`app`, `win`) | | the window's sheets |
| `desktop` | `prompt-shown`, `prompt-gone` | | something is in the system band (a permission, password or Hands prompt: black in a screenshot, as before) |
| `desktop` | `notification` (`app` when its id can be said) | | a banner came on screen |
| an app's id | that app's own closed words | closed words | step 5 (Mail first), through the broker |

A hand-drawn sheet is counted by its role in the window's own frame, at each look: only in a window something may be
told of (never a person-only app's or a protected one, never a minimized one), never inside a `handsDeny` or protected
place of it, and a sheet that is itself `handsDeny` says `person-only=1`. The words are the same two; its name, its
text and its buttons are not in the event. A dialog the shell already knows (`ConfirmDialog`, `WindowSheet`) must not
also be marked with the role inside the frame, or it would count twice.

Not told on purpose: titles; what a dialog asks; a notification's title, text or buttons; which person-only Settings page
is open; anything of the Passwords app beyond its window; key presses, pointer moves or the clipboard; the lock screen
(locking stops every agent, so there is no one to tell); a banner under Do Not Disturb. An event is not emitted for a
window whose id is not an id.

### Reading them

`org.lordos.Hands1.Events(t after, u max) → s` (risk `read`, offered at every level, rate-limited with the other reads,
refused like them before the grant, after Stop and during the person's turn) answers

    {"events":[{"seq":41,"t":123456,"src":"desktop","kind":"window-opened","app":"files","win":"files","detail":"kind=native"}],
     "last":41,"missed":0,"more":false}

`max` 0 means 100 (the most one call returns). A reader that is up to date reads on in order: the next `max` events
after `after`, and `more` says there are others. A reader that is **behind** is given the present instead: when events
after `after` already left the ring, or `after` is 0 (it never read), the answer holds the **newest** `max` events,
`missed` counts every event after `after` it was not given (pushed out of the ring, emptied when Hands went off, or
older than the ones answered), `more` is false and `last` is the newest number, so the next call goes on from now.
(Before QA ws219 it got the oldest events that survived and, with events still coming, never reached the present.)
`missed` is exact for the losses lord-server still remembers (256 runs of numbers) and never more than were lost. An
event with `"n":N` happened N times in a row. The MCP tool `events(after, wait, max)` remembers the last number it was
given, so a bare `events` continues from there. With `wait` (seconds, at most 10) lordos-mcp asks again every 250 ms
until an event comes or the time is up; lord-server keeps no call waiting. `missed` > 0 means the agent should look at
the desktop again.

The shell's side is `sdk/handseventsmodel.js` (pure: two looks at the desktop to a list of events) and the watcher in
`sdk/hands.jsx`, which takes a look every 300 ms and at each change of the windows, the dialog stack and the banners,
and gives each event to lord-server through `lord.hands.event(kind, detail, app, win)` (desktop context only).

## Security model

### The connection

- `lordos-mcp` (`/usr/bin/lordos-mcp` → `/usr/lib/lordos/bin/lordos-mcp`) runs as the person, links libc only (and
  vendored stb_image to decode lord-server's own PNGs for a recording), and opens nothing of the desktop itself.
- It calls **`org.lordos.Hands1`** on the session bus (`/org/lordos/Hands1`), served by lord-server on the portal's
  connection (`server/src/ui/handsbus.c`). The bus says each caller's uid (`GetConnectionCredentials`) before its first
  call is served; another uid gets AccessDenied. Methods are closed and typed: `Hello(s)`, `Status()`, `Windows()`,
  `ReadWindow(ssu)`, `Find(ss)`, `Pointer(ssiiii)`, `Scroll(siisu)`, `Key(su)`, `Type(s)`, `SetValue(ss)`,
  `Screenshot(siiiiu) → (ay s)`, `OpenApp(s)`, `OpenPath(s)`, `CloseWindow(s)`, `AppLog(ssu)`, `SetMode(s)`,
  `Handoff(sssu) → s` (2026-11-28, "Passing the turn"). `Hello2(ss)` (2026-12-01, "Staying on") is `Hello` with the grant's token. In human mode
  `Pointer`, `Scroll`, `Type` and `SetValue` answer when the action is done (the cursor arrived), not at once. Every argument is checked
  in C (`handsbus_parse`, fuzzed by `build/hands-test`) before the policy sees it.

### Consent and control

- **Off** until the person turns it on, with their password in LordOS's own prompt ("Staying on"); it then stays on
  until they turn it off the same way. `lord.hands.serve` only starts or pauses serving in a session and is refused
  where a change can be confirmed and the grant is off.
- **One prompt per connection**, drawn by the system layer when a client first says Hello: "A program running on your
  account asked to control your computer", the name it gives and its program path, both marked as reported, not
  verified, and **This session** / **Deny**. Only the person's real input answers it (the agent can't reach the system
  layer). The grant is that connection's: it ends when the connection closes or its process exits (lord-server keeps
  the bus's `ProcessFD` pidfd only for that), and a new connection asks again.
- **The banner**: while a granted agent is connected, every display shows it, in the `agent` layer (105, part of the
  system band, above every layer a theme draws in; it doesn't take the keyboard). It has two sizes and one state after
  it ("The banner", below): the whole bar "<client> is using your computer" with **Stop** while the agent calls, a
  small pill "<client> · connected" with its own Stop once it has been silent for 20 seconds, and, after a Stop,
  "Hands is paused" with **Resume**.
- **The panic key**: **Ctrl+Alt+Esc** on a real keyboard (`on_input`, before any JavaScript, the keyboard asked whether
  Ctrl and Alt are really held) stops every agent and turns Hands off for the session. Locking the screen, switching
  user and turning the switch off stop every agent too.
- **The person's input wins**: for 3 s after a real key, click or move (or a remote desktop viewer's), the agent's input
  is refused with "user is active".
- **The person's turn** (`handoff`): while an agent has handed the turn to the person, no agent reads, acts or sees
  anything until the person presses *Done, continue*, the step ends by itself, Stop, or the timeout ("Passing the turn").
- **A lent window** (`handoff` with `grant`): only the person's tap lends one person-only window to one agent, for 15
  minutes, never its passwords, prompts or final controls; Take back ends it ("Preparing a window").
- **An allowlist** (Settings → AI → Hands, "Only these apps"): the agent reads, clicks and types only in those apps'
  windows (and the menu bar, menus and sheets while one of them is in front), opens only those apps, and its
  screenshots are a window or a region entirely inside one allowed window, with every other surface black (fail closed:
  everything but the allowed windows and the menus, popovers and sheets tied to them by `handsWin`).
- **Rate limits**: 8 input actions a second (bursts of 16), 10 reads, 2 screenshots (bursts of 4).
- **The shell's shortcuts** (Settings → Keyboard) work for an agent's keys as for the person's: they go through the same
  dispatcher (`sdk/shortcuts.js`). A row that lists two keys shows them apart with a dot, and a modifier pressed and
  released by itself says so: Flow's Apps row is `❖ alone · F4` (it read `❖ · F4`, taken for ❖+F4: ws170 QA BUG-21;
  `super+F4` is no shortcut; `super` alone, `F4` and `super+m`, also right after an agent's click in Settings, work). The physical keyboard's own chords (Ctrl+Alt+Backspace, Ctrl+Alt+Del, Ctrl+Alt+F1…F12, the panic key) stay
  refused (`Invalid arguments`).
- **Logged**: each call is a line of closed words in `shell.log` (`hands: claude pointer left_click refused password`),
  never text, names or values.

### The banner

The banner is the indicator that an agent can see and act. It is the SDK's (`sdk/hands.jsx` `HandsBanner`), so every
style shows the same one, on every display, and nothing of it is ever in an agent's tree or screenshot.

| State | What the person sees | How it is left |
|---|---|---|
| **Working** (`status().idle` false) | the violet bar: "<client> is using your computer", `Ctrl+Alt+Esc`, the eye (the agent's cursor), a fold button and **Stop** | the agent makes no call for `HANDS_IDLE_MS` (20 s) → connected; the fold → the pill, saying "working" |
| **Connected, silent** (`idle` true) | a small violet pill at the top middle, 250 by 24 points: "<client> · connected" and a small **Stop** | the agent's next call → working; a pointer on the pill shows the whole bar while it stays; a click keeps it |
| **The person's turn, a lent window, an approval waiting** | always the whole bar (and the Your turn card, the lent window's line) | when it ends |
| **Paused** (`status().hold`, after Stop or the panic key) | amber, where the bar was: "Hands is paused. The agent can't see or do anything until you resume.", **Resume** and × | **Resume**; × leaves a small amber "Hands is paused" pill, and a click on it shows the notice again |

- **Idle is lord-server's word, not the shell's.** `hands.c` keeps when the last call came (`busy_touch`: every call
  that passed the door but `Status`, which is `lordos-mcp`'s own poll; reads, screenshots and `events` count) and tells
  the shell when 20 seconds went by without one. An action in progress, an approval and the person's turn are never
  idle. The main loop wakes for it (`hands_timeout`).
- **Whole before the action shows.** The first call after a silence tells the shell (`"idle":false`) **before**
  anything of that call is looked at, gated or delivered. The shell draws the bar in its next frame, which is the frame
  that shows what the call did, at the latest; in human mode the cursor glides first, so the bar is up well before the
  click. What is not promised: a frame with the whole bar strictly before a machine-mode click is delivered (the call
  is not held back for a frame).
- **Never hidden.** There is no state in which an agent is connected and nothing shows: the smallest is the pill, which
  names the client and carries Stop. Stop is one press away in both sizes, and the panic key is unchanged. The fold
  ("Make this bar smaller") only makes the pill; it is forgotten when idle changes, so an agent that was silent and
  calls again always shows the whole bar.
- **Stop says what it does.** Its hint and its accessible name read "Stops the agent and pauses Hands until you
  resume": on 2026-12-04 it had been taken for "hide this bar" three times in two days, each time pausing Hands without
  a word on the screen.
- **Paused is said, with the way back.** The notice shows whenever lord-server holds the token and Hands is still the
  person's to resume (`sdk/handsmodel.js` `pausedNotice`: it serves in this session or the grant is on; never for
  Hands turned off, never on the QA desktop). The same box (`HandsPausedBox`) is the first thing on Settings → AI →
  Hands → Settings (the page a link to Hands opens while it is paused) and is in Alma's panel. **Resume** is `lord.hands.unhold`: the person's only (`hands_native_guard`, and refused
  in the native under an agent's input), and it asks for **no password**, as before: the grant never left; only turning
  Hands on from off or raising a level asks for one. A stop that was only the screen locking ends by itself with the
  password on the login screen, and its notice with it.
- **Resume brings the stopped agent back.** A connection that Stop ended used to stay stopped for as long as its
  process lived, so after "Turn back on" the running `lordos-mcp` still answered `[stopped]` until the agent's program
  was started again. Now the person's Resume (and the password after a lock) forgets the stopped connections
  (`hands.c` `stopped_forget`): the same `lordos-mcp`'s next call says Hello again and is treated as a new connection,
  its token and program checked again; one that had no token asks the person again. Nothing is gained by it: with the
  hold off, a new connection with the token is let in anyway. Until Resume, a stopped connection stays stopped.
- **On record.** Stop (`person stopped stop|panic`) and Resume (`person resumed`) are in the audit trail; the banner's
  size, a pointer on the pill and hiding the notice are not (they change nothing an agent may do).

### Never

- the **system layer** and everything above it (`sdk/layers.js` 100 and up: permission, keyring, password, polkit and
  Bluetooth prompts, the portal's file chooser for Linux apps, Screenshots' selection, the on-screen keyboard, the banner
  itself, and a web app's right-click menu, drawn there over the app's window): no click, key, read or pixel. While a
  system prompt shows, no key at all. A web app's menu closes with its app's last window (ws170 QA BUG-31: lord-web
  keeps running in the background, so the menu outlived a window an agent closed, and every screenshot was black and
  every input refused until the person closed it); an agent's Escape still never closes it. Screenshots' selection that an
  agent's input opened (its overlay on every display, in the capture layer) is out of the agent's reach too, Escape
  included, so it ends by itself after 15 s unless the person takes it (their pointer or a key on it); closing one of its
  overlays (`close_window`) ends the whole selection, and its keys (Space, C, T) go back to the fields.
- **password fields**: never typed into, never read (no value in the tree, `set_value` refused in C and in the shell, a
  Linux app's field that says it is a password or PIN through text-input-v3 refused too), and **protected** windows and
  fields (`protected`: the vault, password fields): no click, key or read.
- nodes marked **`handsDeny`**: Settings → AI → Hands (so an agent can't turn itself on, widen its allowlist or answer
  for the person), the theme-trust sheet, and Broadcom's Wi-Fi driver (`sdk/macwifi.jsx`: installing, preparing and removing it;
  its installation is refused to a remote viewer's input too, and to everybody while one is connected or the desktop is
  shared, `docs/PACKAGES.md`).
- **the person's own answers**: every destructive confirmation (`ConfirmDialog` is `handsDeny` when `destructive`:
  deleting files for good, emptying the Trash, removing machines, packages, web apps and themes…), the theme-trust
  dialog, Machines' automation permission, encryption choice and recovery key, signing out (`logOut` refuses an agent's
  click or key) and the power dialog (an agent's input never confirms it; its countdown cancels instead), and, listed in
  one place (`sdk/handsdeny.js`, checked by `tests/hands_deny_test.mjs` so a dead key fails), whole Settings pages
  (Network with its Wi-Fi and VPN credentials, Sharing, Cloud, Privacy with the firewall and its rules, Users, Web apps,
  Flatpak, Updates, Session) and whole apps (Store, Passwords, Backups, Disks, Imager, the installer, Remote Desktop,
  Force Quit, and the Camera, LordOS Studio and the Voice Recorder: "The camera and the microphone"). While a dialog that owns the
  keyboard (`dialogStack`'s top, whose root `ConfirmDialog` and the power dialog record) is `handsDeny`, protected or
  in the system band, or its root isn't known, **every** agent key is refused: "a protected dialog is open"
  (`protected-dialog`), checked in the shell and again in C on the dialog's root.
- **security-state natives refuse an agent's input natively** (`hands_native_guard`, applied to every `lord.<ns>.<fn>` in
  `js.c` `prof_call`, and again where each action runs: `term.fill`, the firewall's setters, `perms.set`,
  `vault.request`, and the broker's keyring, FIDO key and secret-to-clipboard requests of isolated apps). Fail closed:
  while a Hands client is active and the agent's input came after the person's last real click or key
  (`hands_agent_owns_input`; motion never counts, time never clears it), the vault and keyring, `term.fill` and saving a
  terminal secret, the firewall's changes, permissions, administrator actions, Sentinela's blocklist, theme trust and
  removal, signing keys, screen-sharing answers, Hands' own switch, power and a screen capture or recording (`media.screenshot`, `media.screenRecord`: Screenshots' capture is unredacted; a capture taken while the agent owns the input is never copied, saved or read as text), Mail's accounts file in the shell (`mail.saveConfig`; the isolated Mail's save is refused in the broker unless it changes only display fields: `brokermail_cfg_guarded`), Settings → Cloud's accounts, sign-ins, trash, public links and deletes on the server (`cloud.add`, `answer`, `beginSignIn`, `openSignInPage`, `remove`, `setEnabled`, `emptyTrash`, `link`, `delete`) refuse (`hands.refused`), so a surface
  missing its `handsDeny` can't reopen them. **By origin, not only by time** (0.8.9.6.2, BUG-10 of the QA: the shell's
  own refreshes were refused for minutes after each agent click, 237 times in one session): every JavaScript run has
  an origin (`hands.h` `HANDS_ORIGIN_*`, `js.c` `run_origin`). The agent's: its input being delivered, a shell call
  made for it (`open_app`, `set_value`, `close_window`…) and every timer, interval and animation frame one of those set,
  along the whole chain (the prelude's timers keep the origin of the run that set them and run as it: `lord.__origin`,
  `lord.__originSet`, taken and deleted from `lord` before any bundle runs, `__originSet` taken only inside the main
  loop's own tick or frame): always refused, even after the person's click. The shell's: the person's own input, a
  theme's start (also a switch the agent clicked) and the timers those set (Monitor's refresh of a process the person
  opened, an interval set when the desktop started): never refused for the agent's sake. Anything else (a native
  callback: a file watch, an admin or file answer, a Wayland event), whose cause can't be told, keeps the sticky check
  above. Promise jobs run as the run they belong to; after a tick, as the most refused of the callbacks it ran. What
  stays possible: an interval the shell set before the agent's click that acts on state the agent's click changed (a
  debounce such as the brightness slider's 120 ms timer, started by the person's own drag) runs as the shell's.
  `build/hands-test` (`hands_origin_refused`, what a shell call made for the agent and an agent's move deliver) and
  `build/timer-order-test` (a timer and frame the agent set run as the agent's, a chained one too; the start's
  interval as the shell's). **One exception, catalog wallpapers** (maintainer-approved 2026-11-26,
  AGENTS.md): `lord.admin.request` is decided in C (`hands_admin_allowed`, `js.c` `prof_call`) and an agent's input may
  set off only `wallpaper-get "<id> <variant>"` (Settings → Wallpaper's "Download and use" and "Download all"),
  `wallpaper-remove "<id> <variant>"` ("Free up space"), `wallpaper-login` with `default`, `still <id>`,
  `still cat:<id>` or `<id> <variant>`, and Studio's twin `studio-bg-get "<id> <variant>"`: ids `[a-z0-9-]`, variants
  `[a-z0-9.]`, one space, nothing else, both values already JS strings (never an object whose `toString` could change
  between the check and the call). Why: each names an entry of a closed catalog in the package that root reads
  (`server/src/hw/wallpaper_admin.c`, `studio_bg_admin.c`), never a URL or a path, and root keeps a file only at the
  catalog's size and SHA-256; at worst an agent downloads, uses or deletes a stock wallpaper. A person's own picture
  (`wallpaper-image`, and `wallpaper-login-image`, which shows it on the login screen to every account), Studio's
  removal and every other action stay refused, and so does anything that doesn't parse. **And Machines' catalog
  images** (FIX-1 of the 0.8.9.6.2 QA, maintainer-approved 2026-11-26): `vm-image-list "<id> <arch>[ <list name>]"`,
  `vm-image-get "<id> <arch> <file> <hash>"` and `vm-image-cancel ""`, so an agent can download Whonix or another
  catalog card's system: id `[a-z0-9-]` (32 at most), arch `amd64` or `arm64`, file and list names
  `[A-Za-z0-9._+~-]` (128 at most, no leading `.` or `-`, no `..`), a SHA-256 or SHA-512 in hex, single spaces. Root
  takes only an entry of the signed catalog in the package, fetches only its maker's list, checks its OpenPGP
  signature with the entry's pinned keys, and keeps a download only with the hash that list gives
  (`server/src/vm/vmimage_admin.c`); never a URL or a path. `vm-image-get-user` (an address the person typed) and
  `vm-image-remove` stay refused. Each such request is logged as
  closed words: `hands: claude admin wallpaper-get ok`, `hands: claude admin power-profile refused (agent)`: a refused
  action is named when it has an action name's shape (`[a-z0-9-]`, at most 40 bytes; else `other`), with where its run
  came from: `agent` (the agent's own run), `shell`, or `callback` (a native callback after the agent's input, refused
  by the sticky check above; ws170 QA BUG-10b), once per request. While any Hands client is active, a secret on the clipboard is nobody's:
  `lord.clipboard.get` answers "", the broker gives an app nothing and the Wayland clipboard is not offered; an agent's
  paste (by the key it resolves to, `KEY_V` with Ctrl or Super, Shift+Insert, `KEY_PASTE`) and middle click are refused,
  and an agent's input is never an isolated app's paste gesture. The Terminal's Passwords and save bars, Monitor's firewall switch, rule sheet and
  blocklists and Sentinela's blocklist Remove are `handsDeny` too; a program asking for a password in the Terminal gets
  no agent key.
- **keys**: the whole key gate runs before every chord and repeat of a Key call and before each Tab or Enter of a Type
  call; a person-only app in front takes no agent key; paste chords and a middle click are refused while the clipboard
  holds a secret (`sensitive-clipboard`); an agent's Tab skips person-only controls and their keys are swallowed.
- **what a person-only surface draws elsewhere** (2026-12-13, `sdk/handsscope.js`): a sheet, a confirmation, a choice
  dialog, a pop-up list or a menu opened from a person-only surface (a Settings page, a person-only app) is drawn in the
  window's sheet layer or a shell layer, not under the surface's `handsDeny` node. The surface says so once
  (`HandsDenyScope`, or `DenyView` = the View and the scope in one) and `WindowSheet`, `Layer` and `Overlay` put its
  `handsDeny` and `handsSurface` on the node they draw there; `ConfirmDialog` and `ChoiceDialog` inside it are the
  person's own answer without saying `handsDeny`. So an agent's click, key or typing on any of them is refused like on
  the page, and lending the page lends them with it (same surface key). A new person-only page needs only the scope
  (use `DenyView`); `tests/hands_scope_scene.mjs` holds the rule. Before this, Settings → Android's "Use microG?"
  (not destructive, no `handsDeny`) took an agent's Return once the person had opened it; lord-server's guard on the
  action refused the call, so nothing changed.
  `Overlay` takes the stronger of the context and the nodes above the control it was opened from (so a list under a
  `handsDeny` node that made no scope, or in a person-only app's window, is still that node's), `Portal` wraps what it
  draws in the scope, and no file but `sdk/layers.js` may call `createPortal` (`tests/hands_deny_test.mjs`).
  `WindowSheet` and `Layer` have no anchor: they follow the context alone, so a person-only container in an app is a
  `DenyView` (same test).
  Open pop-ups in the desktop's own process (QA 2026-12-13, H-1): a list, a menu or a popover the person opened with
  the pointer takes the keys as a listener, with no node holding the keyboard focus, so the focused node says nothing
  of it. Before any agent key or text lord-server walks what is drawn in its `overlay` and `popover` layers
  (`hands/handsmark.c` `hands_popup_why`, asked by `hands_keys_place`) and refuses while anything there
  is a person-only surface's, protected or never, at every level and in a lent window too (the keys into a list have no
  node, so what a click on a row is checked for, final, the lent window's keys, the action's risk, could not be asked:
  an agent that may reach the list clicks its rows): `hidden-from-agent` for a person-only one, `person-only` for a never one, `password` for a protected
  one, whatever has the focus, an app's window included. A box that takes no click itself (Layer's and Overlay's scope
  boxes) is no pop-up; what it holds is. Not asked: the modal layer (a dialog that owns the keyboard is refused by its
  root, `protected-dialog`), tooltips, drag images and notifications, which take no key. Limits: a list an app draws in
  place inside a person-only page, with a listener of its own and no layer, is not seen (the SDK's lists, menus and
  popovers go through `Overlay` or `Layer`; the context menu, drawn in place, says so with `handsPopup`, see below;
  Settings → Cloud's radio keys ignore an agent's); a key with no list open and no node
  focused still reaches a person-only page's own listeners, if it has any; a menu with one never row refuses every
  agent key while it is open, Escape included (the agent clicks elsewhere to close it) (`build/hands-test` `popups`,
  `tests/hands_e2e.py` `popup_keys`).
  A menu says it takes the keys with `handsPopup` (a node prop; the SDK's
  context menu, `MenuButton`'s and `Dropdown`'s lists set it; `tests/hands_deny_test.mjs` holds the marks). In such a menu a final row counts too (`handsFinal` true: Delete Immediately, Empty Trash, Stop
  Android; `'auto'` in the window the person lent, as for its click; `final-action`); a sheet's final button does not close its fields to the
  agent's text, its press is asked for itself. The context menu is drawn in place, in no layer: lord-server finds it
  by that mark wherever it shows in the desktop's own tree and asks what it holds the same way, so a menu with a
  never, final, person-only or protected row refuses every agent key and text while it is open, Escape included (the
  agent clicks a free row, or elsewhere to close it). The tree is asked before the key, and a key may open a submenu: a row whose
  submenu holds a never or final row at any depth carries a never mark of no size (`sdk/menunav.js`
  `holdsPersonRow`), so the keys are refused while its parent menu is open. **Fail closed.** In the `overlay` and `popover` layers `handsPopup` also means
  "this surface has been classified". A surface there that shows and holds no `handsPopup` (a theme's own menu,
  `themes/<id>/components/Menu.jsx`, which takes the keys with a token and no node; a theme's panel) refuses every
  agent key and text, `hidden-from-agent`, whatever its rows are: lord-server does not depend on a theme marking
  anything. A classified one is asked for its rows as above. One thing here GIVES: the text field that has the keys. Which
  one that is, is held in lord-server itself (one holder, `handsmark.c` `hands_field_set`), not on a node: the SDK's
  focus code (`sdk/components.jsx` `setFocus`) says it at every change of the text focus with `lord.hands.textField`
  (the box of a `TextInput`, a `TextArea` or the password field; 0 for a token alone, which is how a menu takes the
  keys, and for no focus). The next word replaces the last, so there is nothing to clear and nothing stale can stay:
  a field focused, then a theme's menu taking the keys, is refused at once. The call is never refused, and with a
  community theme's code on the stack it only ever clears. An unclassified surface that
  holds that box keeps the agent's keys (the launcher's and Search's field). It lifts that one rule and no other: it
  is asked after everything else, so a person-only surface, a never or person-only row, a protected or secret field
  and a marked menu's final row are refused with it set, and a field in a window behind lifts nothing
  (`build/hands-test` `popups`). So while a theme's panel (Control Center, notifications, the start menu) is open
  and no field of its own has the keys, an agent's keys are refused; it clicks, or closes the panel. A box of one
  point (a theme's keeper of a layer) is no surface; before the layer is laid out every box counts. The trust limit:
  `handsPopup` is the theme's or the SDK's own declaration, so the rule catches a surface nobody classified, not one
  classified falsely (a community theme can set `handsPopup` on its own nodes; it cannot say which field has the
  keys, it gets that only by drawing an SDK text field the person or the agent put the keys in). With the field excused, that surface's own key handlers see the agent's keys (its arrows move the lit result), with
  one exception, the key that acts: **Enter**. A launcher's or Search's Enter runs the lit result, which is no node
  a key could be asked for, so the surface says which row that is with `handsSelected` (a node prop on the lit row)
  and lord-server asks it before an agent's Return, KP_Enter or typed newline (`hands_popup_enter_why`, after the
  key gate): a lit row that is final (`final-action`: "Log out" and "Lock screen", and since QA Round 7 every result
  that opens a person-only app or Settings page, `sdk/spotlight.js` `personOpens` from `sdk/handsdeny.js`: a Store
  result, an optional app's Store page, Passwords, Backups, Settings → Network…, as `open_app` refuses them; any result
  with `final: true`), never, person-only or protected refuses the Enter, counting what the row holds
  and the boxes around it; a surface that holds the field and lights no row at all refuses it too
  (`hidden-from-agent`: it does not report what its Enter runs, an empty list included). Other keys and text go on,
  so the agent can still change the query. The SDK's Search panel marks its lit row; the official themes' launchers
  and searches do from the LordOS-themes-official commit that carries the marks (until then an agent's Enter in a
  theme's launcher is refused and it clicks the result, whose own mark is asked). Workspaces' bar-focus mode (⌃F2) keeps the keys with a box of one point, which is not
  counted, laid out or not (a box of a fixed 1 x 1): its Enter runs bar controls an agent may click anyway, none final.
  **QA Round 7 (2026-12-14).** A person-only app in front refuses every agent key, global shortcuts included, with the
  reason `hidden-from-agent` (the shell's focus answer says `field: false`; `password` only for a secret field). An app skin's context
  menu (region `contextMenu`) draws the app's rows itself: one that doesn't say its component's `handsMarks` is marked
  whole as its strongest row while it holds a row only the person chooses (`appskinmodel.js` `skinMenuMark`: handsDeny
  `never` or true, or handsFinal true or `auto` for a danger row, the same test as LordOS's own menus,
  `menunav.js` `rowFinal`); Luna's says it and marks each row, and its Empty Trash task is final. The trust limit is
  `handsPopup`'s: a skin that says `handsMarks` and draws a row unmarked still meets the natives refused to an agent's
  input (`android.share`, `fs.emptyTrash`). An action a skin's unmarked control sets off and the app then drops for an
  agent's input (Files' `askEmpty`) answers the agent "done": no native turns a drop during delivery into a refusal,
  so the mark is the only way to give the reason. The whole-menu mark sits on a `handsPopup` wrapper with a mark of no
  size inside, so it refuses the agent's keys too, not only its clicks; `handsMarks` counts only as the component's own
  plain `true` (a getter, or one that throws: not said). After the independent review: an app `open_app` refuses an
  agent (a person-only app, by the level: `appClosed`) does not open from the agent's click or key on a launcher's
  tile, the Dock, a desktop icon or a menu either (`windows.js` `agentLaunchRefused`, asked by `launchApp` and by
  `wm.open` for a new window, a new instance or one given arguments; the exact window already open, raised without
  arguments, the lent one among them, still comes forward). The agent's click or key then answers that refusal and its
  reason (`person-only` or `hidden-from-agent`, as `open_app`), not "done": the SDK says `lord.hands.refuseInput(word)`
  while the agent's event is delivered (`hands.c` `hands_refuse_delivery`: only during the agent's own delivery, the
  first reason, used once; it only refuses, so a community theme may call it too). App skins are never a community
  theme's (`themeapi.js` has no `registerAppSkins`), so `handsMarks` is only ever said by an official, code-signed theme. Lock screen and Switch user are final in every official theme's menu, and the agent's
  ❖L does not lock (`shortcuts.js`). `lord.session.lock` and `switchUser` refuse in C the agent's input being delivered
  and a run it started (`js_sys.c` `session_agent`: `hands_delivering()` or origin `agent`, the call told `final-action`);
  deliberately not the guarded-native sticky rule: the idle lock and the lock before sleep run from callbacks, and that
  rule would keep the screen unlocked after an agent's turn. A community theme's `session.lock` asks before its job.
  **Round 7 follow-ups.** Every delivery of the agent's input answers the shell's refusal, not only a click and a key:
  a scroll, typed text and its Enter or Tab (machine and human mode), a drag's press, moves and drop, a hover, a value
  set (`hands.c` `inject_begin`/`inject_end`); open_app, open_path and close keep their own answers. A Settings deep
  link (`wm.open('settings', { args: { section } })`) to a page no level opens (Privacy, Sharing), or with a section
  that isn't a plain string, is refused as a launch is (`handsdeny.js` `deepLinkNever`, asked by the same gate; a
  person-only page that is lendable still opens, its page is handsDeny); inside an open Settings window the agent's
  click on such a page's sidebar row, or its Enter in the search, doesn't pick it and is answered `person-only` too.
  The window can still show one by other ways (the person's last section when it opens, back and forward), and there
  the page stays `handsDeny 'never'`: nothing in it is read or reached. A drag the shell refuses on the way is let go
  where it began (that point gated again), never over what was refused; a human-mode step whose own delivery ended the
  plan (the person's Stop) stops there; a menu-bar menu's submenu carries its menu's window. Files' Empty Trash and Delete in the Trash
  dropped for an agent's input tell its call `person-only`. The menus the focused app adds to the menu bar (Flow, Cube;
  `app0`…) carry that window (`handsWin`), so a click there is recorded as the app's, not the shell's. The shell's menus
  (LordOS, the app menu, Window with the open windows, Help) carry none: a lent or allowlisted window's scope never takes
  in the other-window rows. The official launchers
  mark an app only the person opens final on its tile (SDK `appPersonOnly`). Known and kept: the launch gate is
  stricter than `open_app` at level `full`. During the agent's input the level isn't known to the gate (`openLevel` is
  set only inside the shell's asks), so it falls back to the person-only list: at `full` the agent's click on the
  Store's, Backups' or Disks' tile is refused (`hidden-from-agent`) where `open_app` would open them. It fails closed;
  the agent can use `open_app`.
  QA round 8 (13 December 2026) added two: a minimized window of an app only the person opens is no longer brought back
  by the agent's input (its Dock icon, its minimized tile, the switcher, opening it again: `windows.js`
  `agentRestoreRefused`, the launch gate asked for it), while one that already shows is raised as before; and a
  launcher's tile, Classic's app rows and every Search result of such an app or Settings page say the reason `open_app`
  gives (`person-only` for a never app or page, `hidden-from-agent` for one the person may lend) instead of
  `final-action`: the new prop `handsFinalWhy` (SDK `appPersonOnlyWhy`, Search's `finalWhy`) changes only the reason
  `lord-server` reports for a final control, never whether it is final. The restore check takes the app from the window
  record (an isolated app's window, `linux#N`, is its `args.own`: Passwords too), asks for every minimized window that
  comes back with it (a modal dialog's parents and the dialogs of dialogs, at any depth; a cycle fails closed), and also covers snapping, Maximize and full screen of a minimized window. Known and kept: a theme that puts
  `handsFinalWhy` on its own final controls makes those refusals say `person-only` or `hidden-from-agent`, which the
  audit trail records as a secret place (less about the target) and which hints `grant` instead of `point_ref`; nothing
  becomes reachable. And at level `full` a final Search result of the Store still refuses the agent's Enter (final rows
  are refused at every level in a pop-up) with `hidden-from-agent`, where `open_app` would open it.
  **Per subtree, and LordOS's own panels (review 2026-12-14).** A mark classifies the box that carries it and what is
  inside, not the surface around it: with a `handsPopup` box in a surface, anything drawn outside it that is not a
  plain box (a text, a picture, a terminal, a window's surface) is still unclassified and refuses the keys, and the
  Enter rule is asked of every surface that holds the field, classified or not. A plain box beside the menu (a
  backdrop that closes it, a frame) is nothing a key could choose; the stated limit is a row drawn with no text and no
  picture at all. LordOS's own surfaces that are no menu say `handsPopup="panel"` (`<Overlay panel>`, which every
  Overlay of the SDK and the native apps passes, and the roots of Search, Live Speech, the emoji and clipboard panels,
  the app switcher, the overview's chrome, the maximize menu, the key-move hint and the weather location sheet): a
  panel is classified but not a menu, so it is asked for its marks as any surface was before this rule (never,
  person-only, protected; a final control at its press), and an agent's keys keep working in it: Enter in Live
  Speech and in the emoji search, the fields of a status panel. Settings' own select list takes the keys and says
  `handsPopup` (a menu). `panel` is never a community theme's node's (`js.c`: a `theme_own` node keeps 0) and the
  community facade's Overlay does not pass it; an official theme's Overlay does not either, so a theme's menu or
  panel stays unclassified until the theme says what it is. Still refused while they show, and documented as such:
  a theme's own panels and hover pop-ups with no mark (Classic's snap-layout flyout, Workspaces' window peek and
  top-bar pop-ups, Control Center, the start menu without a field): the agent moves its pointer off a hover pop-up or
  closes the panel, and the LordOS-themes-official commits mark them. `lord.wayland.shortcut` (a Linux app's
  menu-row shortcut) asks the same rule, so one sent for an agent's click is dropped while such a surface is still
  mounted. **The layers' band.** The rules above are those of zIndex 40 to below 60 (the `overlay` and `popover`
  layers), compared as the float it is (no cast: NaN is asked as a pop-up layer, the strictest; a huge value or
  infinity is the system band). Outside the band nothing is refused for being unclassified: below 40 (the theme's
  tree, the Dock, the bars, floating windows) and from 60 to below 100 (`modal`, `tooltip`, `drag`,
  `notification`) only a box that says `handsPopup` is asked; a sheet of the `modal` layer is refused by the shell's
  own answer about the focus (`protected-dialog`), and 100 and above is the system band, never an agent's. So a theme
  that drew a key-taking menu in its own tree or in the `dock`, `menubar`, `modal`, `tooltip` or `drag` layer
  without marking it would not be refused: no official theme does (their menus are `Menu.jsx`, in `popover`), and it
  is a limit of this rule, not something it covers. **The field's excuse, exactly.** `lord.hands.textField` takes a
  field's box only (a plain box that takes the pointer, below a surface: never the root, a layer, a surface itself,
  a text, a picture or a box-none scope) and only clears with a community theme's code on the stack. That does not
  stop a community theme from getting the excuse for its own surface: it draws an SDK `<TextInput autoFocus>` in
  it, and the focus is taken in React's commit, which is LordOS's code; and it can set `handsSelected` on any of its
  own nodes, so what it reports as lit is its word. What the excuse can never lift stays as above (person-only,
  never, protected, secret, a marked final row), and what a community theme can run is bounded by its own policy
  (`js_theme.c`) and by the natives that ask the run's origin. **The person's Enter.** An agent may type in a search
  and so light a result, and wait for the person's Enter. While the last click or key was an agent's and the lit
  result is one the agent's own Enter is refused (or the surface does not say what is lit), the person's Enter is
  held back in lord-server before it reaches the shell (`hands_person_enter_held`: not delivered, and not counted as
  their input, so a second Enter is held too); any other key or a click of theirs makes Enter theirs again. Chosen
  over refusing the agent's keys that put the selection there because lord-server learns the lit row only after the
  theme drew it: a key could only be refused after it had landed, while here nothing runs in between. An ordinary
  result the agent lit runs at the person's Enter as before. **The action behind a result survives a deferral.** The
  shared search run (`sdk/spotlight.js` `searchEverything.run`, used by Classic's start menu and Workspaces' Search,
  and the panel's own) runs the result in a timer, where `lord.hands.injecting()` is already false: an agent's click
  on a theme-drawn "Log out" row with no mark logged out. Both runs now refuse a final result for an agent's input
  before the timer, and `lord.quit` itself refuses a run whose origin is the agent's (`hands_origin_refused` of the
  run's origin, which a timer, an animation frame and a promise job keep; `lord.quit` is installed without
  `prof_call`, so `hands_native_guard`'s list never reached it). `logOut` asks it first, so a refusal leaves the
  session's saving untouched. The key gate's answer from the shell allows nothing when it does not say `allowed`.
  The official themes' `Menu.jsx` carry the
  marks in LordOS-themes-official from the commit after the pinned one; a row's own mark and the submenu's come from
  one test (`rowDeny`: 'never' stays never, any other `handsDeny` is marked too). `tests/hands_e2e.py` `theme_menus`
  runs the five official themes' real bundles: a theme's menu refused, Empty Trash… lit and the agent's Return, its
  click too, refused, nothing emptied. Known limit: in an isolated app the rule
  is the app's marks (`BOP_HANDS_MARKS`), which carry never and person-only places but not final rows. It becomes
  real the day an isolated app (Mail, Calendar, Contacts, Reminders, Passwords) gains a menu with a `final: true`
  row: an agent's Down would move the highlight and the person's Return would choose it. No such row exists today
  and `tests/hands_deny_test.mjs` fails when one appears; a final kind of mark must be built (and approved) first. (QA
  2026-12-13: Files' menu with "Share with an Android app" took an agent's Down, and the person's own Return then
  chose the row the agent had moved to; `tests/hands_e2e.py` `menu_keys` is that sequence on the Trash's menu.)
  Isolated apps: lord-server knows an isolated app's person-only places as boxes (`BOP_HANDS_MARKS`), which the app's
  own engine says. `handsDeny` and `protected` are the subtree's there too (`hands/handsmark.c` `hands_boxes`): what
  such a node holds has a box of that kind wherever it is drawn (a list hanging below its anchor, what a node of no
  size holds, everything under a `'never'` node), unless it lies inside a box already said that closes as much; what
  an overflow-hidden parent clips away has none. So an agent's click or scroll by coordinates there is refused, its
  screenshot paints it black, and keys and text are refused while any such box shows (at `full`, while a protected or
  never one does). A marked node drawn through a scale or rotation says the bounding box of where it shows. Fail
  closed, at every level: the whole window with more than 32 boxes, a walk too deep or a transform that can't be
  asked; the whole app, until it exits, when the session couldn't read or keep a message (more than 16 windows with
  marks). A marked place laid out but scrolled or
  clipped wholly out of sight has no box where it would be, and keeps one of a pixel at the window's corner, of its
  kind: a field in it may still hold the keyboard, and it is the session, never the app, that refuses an agent's keys
  and text (so an agent types nothing into an app while such a place is in its windows: below `full` for a person-only
  one, at every level for a protected or never one; in Mail that is most of the time a newsletter is open or a
  composer shows Dictate). Limit: a
  subtree that is `display: none` says nothing; the app's engine doesn't tell the session where its focus is. The boxes are geometry, so something of the agent's that lies under a
  person-only list is refused while the list is open (`build/hands-test`, `boxes`).
- **Android apps** (2026-12-13; what an agent may do in their windows: "Android apps" under "Levels"): `open_app` brings an Android app's open window forward instead of launching it again;
  with Android stopped or paused it answers the refusal `android-off`, of kind `person-only` (starting or waking Android
  is an administrator action, never run for an agent): hand that step to the person. Android pauses a few seconds
  after its last window closes, so this is the usual first answer when no Android app is open. The loading window LordOS shows while Android starts
  is never answered as the app's window. An Android app is found by its shown name, its desktop id or its package.
  The look and the launch are one decision (`sdk/androidsys.js` `androidLaunchGate`): nothing an agent launches, by
  `open_app`, `open_path` or a click on a launcher entry, starts or wakes Android, and with Android stopped or paused
  no loading window opens; a pause already ordered, or the person's Stop on its way, counts as paused.
- **sandboxed callers**: Hands1 answers only calls addressed to `org.lordos.Hands1` (never through the portal's names,
  which a Flatpak's D-Bus proxy lets through; Writing1 and WebApps1 likewise), and refuses a Flatpak app or its proxy
  (`/.flatpak-info`, an `app-flatpak-*` cgroup, `xdg-dbus-proxy`).
- the **lock screen** and the **greeter**: other processes; Hands1 is never served there.
- an **authentication prompt** (polkit, `pkagent`) takes only physical input: no agent click or key while one is up.

Screenshots of the system band and `handsDeny` nodes are painted solid black over their whole box, in every capture path
(a display, a window, a region), and so are a marked window's Linux menus (`server/src/hands/handsmark.c` marks them
`hands_black`, not `protect`, for the length of the capture); when not everything can be marked, there is no screenshot.
A window's screenshot is refused only when the window itself is protected: a protected node inside it (a password field)
is painted as the protected fill and the rest is shown.

**An isolated app's window** (Mail, Calendar, Contacts and the other `lord-server --app` apps) has no nodes in
lord-server, so nothing of it can be marked: its `handsDeny` and protected boxes (`BOP_HANDS_MARKS`) are painted black
by the compositor right after the window is painted (`server/src/wl/wl.c` `hands_app_black`, in the same capture paths:
a display, a window, a region and its saved full-resolution copy, the handoff picture), so a window above it is not
touched. Before the capture every isolated app with a window says its boxes again (`wl_hands_capture_prepare`, the same
`hands-sync` as before an agent's input); one that doesn't answer in time has its windows and menus painted black whole.
Which of the app's windows a box is in isn't known, so every window's boxes are painted in each of its windows, cut to
the window (`brokerhands_rects`); the part of one of its menus that lies over a box is black too. An isolated app in full
screen with any box showing is black whole (its picture is scaled). A window the person lent to the agent changes
nothing here: an isolated app's boxes are never lent. Screenshots' own capture for the person is not an agent's and
shows everything, as before.

### Threat model

Programs of the same user are one trust boundary, as for any desktop automation: one can claim any name, run inside any
program (fork and exec, `LD_PRELOAD`, ptrace), or edit the user's files. LordOS doesn't pretend to tell them apart: the
prompt shows the client's name and program path as **reported, not verified**. The controls are the person's own
per-session consent on a prompt only real input answers, the visible banner with Stop, the panic key, pausing on real
input, the closed list of what an agent can do, the system layer and password exclusions, and the optional allowlist.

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
desktop, and the private desktop's own apps start in the demo home. When it ends, `lordos-mcp` also ends the terminals
that were opened on it: each terminal's holder (made to outlive lord-server, so a session survives a restart) is asked
to close over its socket in the private desktop's own runtime folder, and its shell ends with it (`qa_end_terms`;
before, every terminal an agent or a test had opened left a shell and a holder running for good). **It is not a sandbox**: lord-server runs as the
same user, with no user, mount or network namespace, so a program started there (a Terminal, a Linux app) can still read
and write the real home, and `open_path` reaches the real `/media/`. Keep it for testing apps, not for running untrusted
agents or content; real isolation (own user and mount namespaces, the real home and `/media` hidden) is planned for
0.8.9.6.3. It has a demo identity everywhere the account could show: "Alex Demo",
login "demo", host "demo-pc" (`lord.system.info`, `lord.users`, the environment, the terminal's prompt); `tests/hands_e2e.py`
fails if the real account or host name appears in its trees. `--hands-qa` is accepted only with `--headless` (never with a monitor or
on the login screen): Hands is on and every client granted with no prompt, and there is no person to yield to. It all
ends, and the folder is deleted, when `lordos-mcp` exits.

**A QA desktop has no camera and no microphone** (the maintainer's decision of 2026-12-04; before, the Camera opened
on one turned the computer's real camera on, unseen). `--hands-qa` closes one gate in lord-server before anything
starts (`server/src/sec/capgate.h`), for the life of that process: `capgate_video_open` is the only place lord-server
opens a `/dev/video*` node (the list of cameras, the Camera, LordOS Studio, its loopback device, an isolated app's
camera, the V4L2 decoder probe) and it answers "no such device" there; no capture stream is made over PipeWire
(`maudio_open` for a recording: the Voice Recorder, a video's sound, Dictation, a call's and a machine's microphone, a
monitor of what the person's own session plays; the input level meter and the spectrum in `sound/snd.c`); a machine
gets no USB camera or sound device; LordOS Studio's loopback is never driven; and `PULSE_SERVER`, `PULSE_RUNTIME_PATH`,
`PIPEWIRE_REMOTE` and `PIPEWIRE_RUNTIME_DIR` are taken out of what it starts. The apps show what a computer without
a camera or a microphone shows: the Camera says "No camera was found", a recording does not start. The gate is not a
sandbox either: a Terminal or a Linux app started on that desktop is the same user and can open the devices itself,
which only the planned namespaces will stop. Tests: `build/capgate-test` (the gate, and that no other file under
`src/` opens a video node), scenario 21 of `tests/hands_e2e.py` (the Camera on a QA desktop lists no camera, asks for
no permission and starts no helper; lord-server holds no capture device).

`LORDOS_MCP_SIZE` (e.g. `1920x1080`) and `LORDOS_MCP_LANG`
change the desktop. It needs `dbus-daemon` (Debian's `dbus-daemon` package).

### Isolated apps

An isolated system app is another process: lord-server sees its window as one picture. Since 0.8.10
its own engine answers for it, so `read_window`, `find` and every action by ref work in Mail and the others as they do
in Notes.

**Who asks.** Only lord-server asks, and only while it serves an agent's call. `hands.c` asks the shell which app
surfaces the window holds (at most 8), asks each app through the broker (`wl_hands_app_ask` → `brokersrv_hands_ask`: a
`hands-ask` event the app answers with `BOP_HANDS_TREE`), and hands the answers to the shell's reader as data. The wait
is in C, outside JavaScript, at most 600 ms per app after the usual settle (`hands-sync`); an app that doesn't answer
stays one plain `app` line. Only a system app (`brokersrv_conn_system`) is asked or heard, only the answer to the
question asked (its sequence number) is kept, and an answer nobody asked for is an error. The app can't start
anything: the verb carries text back, nothing else.

**The wire.** The question is `{"seq":N,"ord":K,"op":…}` (at most 8 KiB), `ord` being which of the app's windows, by
the order they were made. The answer is `N {…}`: one JSON object, valid UTF-8, no control characters, at most 256 KiB
(`brokerhands_reply`, `sec/brokerhands.c`). Three questions, a closed list (`sdk/handsappmodel.js`):

| `op` | The app answers |
|---|---|
| `tree` | `{w,h,e:[[depth, role, name, value, states, x, y, w, h, ref, flags]…],cut}`: the same walk as the shell's reader (`collectEntries`), so a `handsDeny` subtree, a person-only surface, a hidden node, a protected node's content and a secret field's value never leave the app. At most 1,500 lines and 200 KiB; `cut` says it stopped there |
| `resolve` | where `ref` is now and what it is: `{x,y,w,h,secure,final,role,name,person}` (`role` and `name` as the tree gave that node, for the audit trail's record only: never given back to the agent; `name` empty for a secret field and in a person-only surface; `person`: it is in one, reached at `full`), or `stale-ref` (gone, or not in that window), `hidden-from-agent`, `obscured` (the app's own hit test at its centre reaches something else: a sheet, a menu) |
| `setvalue` | runs the control's own setter with the checks the shell makes (`password`, `final-action`, `not-editable`), after the same `resolve`. A switch (`Toggle`) is set as a check box is, through the handler its click runs. A setter whose handler makes a call that is refused to an agent's input (`hands.refused`: a guarded save, a sensitive native) answers `person-only`, as the same click would be refused; `not-editable` means only that the control has no value to set this way (not a field, a value that doesn't fit, a busy switch), and lordos-mcp says so ("click it instead") |

**What the session believes.** Nothing beyond "this app says this about its own window". `appEntries` checks every
field again: a role of the closed list (never `window` or `app`), a name and a value cleaned to one line and cut, the
known states only, `{final}` only from its flag, a `protected` line never with a value, and every box cut to the
surface the session itself laid out (a box outside it is dropped). A lying app can only describe its own window
wrongly; it can't put a line elsewhere on the desktop, forge another window's line or reach a native node's ref.

**Refs.** The agent sees ordinary `ref_N`. In the session a ref of an app's control names a stand-in (the surface and
the app's own ref number; at most 6,000, the oldest go first, all of a surface's when it closes). A ref is never a
remembered box: every action asks the app again.

**Acting by ref goes through the pointer.** `resolve` gives the control's box now; the click is then the same injected
pointer event as a click by coordinate, at that box's centre, through the same gate: the point must still hit that very
surface (another window over it: `obscured`), the app's marked boxes refuse (`hidden-from-agent`, `protected`), a
secret field is `password`, a `{final}` control is `final-action`. There is no "press this control" message to an app,
so nothing covered, disabled or person-only can be pressed by naming it. A ref whose control went away, was replaced or
answers with no usable box is **`Refused (stale-ref)`**: nothing is pressed; read the window again.

**Acting by coordinates asks the app too (HI-1, QA Round 13; 0.8.10).** lord-server's own pointer checks see only the
surface node of an isolated app's window, so a final control of the app (Mail's Discard of a recovered draft) used to be
pressed by its coordinates while a click on its ref was refused. Now every press of an agent's (a click of any kind, a
drag's start, `set_value`, by coordinates or by ref; a hover or a scroll presses nothing and is not asked) whose point lands on an isolated **system** app's window
asks that app the same closed `tree` question (`filter all`, depth 60; `hands.c` `app_gate`, `wl_hands_app_window`) and
looks at every line whose box holds the point (`hands_app_hit`). No z-order is known, so a final control under a sheet
counts too (fail closed). A line marked final (`handsFinal` on it or on a node it is in, a roleless box too, as
`hands_node_flags` walks up for a native node) is **`Refused (final-action)`** below `full`; at `full` it is reached,
counted as danger and logged, as for a native node. A line in a person-only surface (only in the tree at `full`) is
logged as person-only. No answer within the wait, an answer that is an error word, a row that isn't one or a tree
that says `cut` or `deep` (the depth limit left something unwalked: a final control could be below it) is
**`Refused (app-settling)`**: wait and retry. The keys do the same: while an isolated system app's
window has the keyboard, the tree's rows that hold the keys (the text field with them, or the node with the keyboard
focus and, when a dialog owns the keys, every line of that dialog: `F_KEY`, `sdk/focus.js` `handsKeyNode`) refuse every
key when one of them is final (Space or Enter would press it); so does the answer's `kf` (the focused control, or anything
in the dialog that owns the keys, is final even when it has no line: scrolled out of sight, deeper than the walk), and `kp`
(it is in a person-only surface: refused below `full`, logged at `full`). The app works both out from that control
itself, walked up as the gate's own rule does and down its whole subtree to any depth ('auto' counting as final inside
a person-only surface), and must always say them, as it must say `cut` and `deep`; and `kn` (that control is out of reach at every level:
protected or `handsDeny` never on it or above it), refused at every level. A leaf line the walk doesn't go into (a tab, a
button) is final when a final control is inside it, and a final text with no name is still a line for the gate. Boxes count one point larger each way (the app rounds them). The app's answer only ever adds a refusal: the marked
boxes, protected windows, the system band and every rule above still refuse whatever it says. The row's last field
`flags` is `1` the text field with the keys, `2` final, `4` holds the keys, `8` in a person-only surface.

**Not covered.** A person-only surface inside an isolated app is never lent (`handoff` with `grant` lends session
windows only). A third-party `.lpk` app and a Linux, Xwayland, Flatpak or Android window give no tree and have no
marks of their own: a press there meets lord-server's own rules only (a person-only or protected window of the desktop
stays refused, as before). An app that changes its layout by
itself between `resolve` and the press (a timer) is caught only by the hit test and the marked boxes, as a click by
coordinate is.

## App events

An app tells Hands' events bus what happened in it, so an agent reads "the sync finished" or "3 messages moved to the
trash" instead of taking a screenshot to find out. Events complement the tree; they never replace it, and they are
recorded only while Hands is on (`handsev_enable`).

**No content, by construction.** An event is a kind and a detail of `key=value` pairs, and lord-server holds the whole
vocabulary, per app, in one table (`server/src/hands/handsapp.c` `APPS`):

- **The source** is never the app's to say. An isolated system app's event arrives over the broker
  (`BOP_HANDS_EVENT`, system apps only) and its source is the connection's verified app id. An app in the desktop's own
  process calls `lord.hands.appEvent(app, kind, detail)`; that native exists only in the desktop's own context (a community
  theme's restricted `lord` has no `lord.hands`), and an isolated app's id is refused there, as a shell app's id is
  refused over the broker.
- **The kind** must be one of that app's kinds.
- **The detail** may only use that kind's keys, each once, at most four; a value is a number within the key's bound or
  one of the key's closed words. A sender, a subject, an address, a file or folder name, a server's error text or typed
  text has nowhere to go. `handsev_emit`'s alphabet (`[a-z0-9._:=,-]`) is checked after, as the last line.
- **Who caused it** (`by`): a kind that reports a change someone caused has the key `by`, one of `person`, `rule`,
  `alma`, `hands`. The app says `person` (the person's own action), `rule` (Mail: an arrival rule, a snooze waking) or
  `alma` (Mail: Alma's labelling and its commands), from the real code path, and leaves it out when it can't tell (a
  draft saved by itself, a compose window, a message the server took later). `hands` is never the app's to say: an app
  that sends `by=hands` is refused. lord-server stamps it: when an AI agent's input is the last input
  (`hands_agent_owns_input`, the same notion that refuses the person-only natives) `by=person` is recorded as
  `by=hands`, and a kind that has `by` but came without it gets `by=hands`; `rule` and `alma` keep their word. A closed
  word, never an id. It is decided at the moment the event is told, so a change the person began that ends after the
  agent's next input is recorded as `hands`.
- **Rate**: 20 events a second per app (40 at once); more are refused.
- **Hands off**: the event is dropped before anything is looked at, the app is answered `off`, and the SDK's sender
  (`sdk/handsevent.js` `handsEvent`) sends nothing more for two seconds.

An account is its place in Mail's list (0 the first), never its address. A folder is its role, never its name: a
folder the person made is `other`. A message has no id. Nothing is said of a person-only surface: Mail's account,
password, sign-in and certificate sheets and its `accounts`, `microsoft`, `identities`, `transfer`, `rules`, `inbox`,
`privacy` and `security` Settings pages have no word in the table, so even "it opened" cannot be told.

**Mail** (`apps/mail/handsevents.js`, `handseventsmodel.js`; one observer of lord-maild's answers and events,
`sdk/mail.js` `setMailTap`, plus the window's own calls):

| Kind | Detail | When |
|---|---|---|
| `service-ready` | — | lord-maild started and answers |
| `service-crashed` | — | lord-maild stopped; Mail restarts it |
| `connecting` | `acct` 0–63 | an account is connecting to its server |
| `sync-started` | `acct` 0–63 | an account began to synchronize |
| `sync-finished` | `acct` 0–63 | that synchronization ended well |
| `sync-failed` | `acct` 0–63; `why` `offline`, `auth`, `cert`, `not-found`, `refused`, `too-large`, `timeout`, `error` | an account went offline, needs its sign-in again, or its certificate was refused |
| `sync-requested` | `by` | the person or the agent asked for a sync (Mail → Synchronize) |
| `new-mail` | `acct` 0–63; `count` 0–9999; `folder` `inbox`, `sent`, `drafts`, `trash`, `junk`, `archive`, `all`, `flagged`, `other` | new messages arrived |
| `view-changed` | `view` `folder`, `unified`, `search`, `scheduled`, `tray`, `other`; `folder` `inbox`, `sent`, `drafts`, `trash`, `junk`, `archive`, `all`, `flagged`, `other` | the list shows another source |
| `list-loaded` | `count` 0–999999; `view` `folder`, `unified`, `scheduled`, `tray`, `other` | the list on the screen was read and its view or its count changed (not per scroll, and not for a reload that holds as many as before). A new view is told at once. The same view's new count is told at once only while there is room: once a minute while an account syncs (a big mailbox grows batch by batch for minutes), three a minute otherwise; past that the newest count is held and told once, when the sync ends (after `sync-finished`), when the list has settled, or when there is room again (`apps/mail/handseventsmodel.js` `listGate`). **After `sync-finished` the list may still grow** (QA ws226): lord-maild says `sync` for the whole mailbox's read and goes on reading one big folder batch by batch after `idle`, and a Microsoft account never says `sync`. A list that changes more than three times in a row, each within 12 s of the one before (`LIST_SETTLE_MS`), is filling: it is told as while an account syncs (one a minute), and the count it ends with once, when it has been still for 12 s |
| `list-failed` | `why` `offline`, `auth`, `cert`, `not-found`, `refused`, `too-large`, `timeout`, `error` | the list could not be read |
| `search-finished` | `count` 0–999999 | a search ended, with how many messages |
| `message-opened` | `attachments` 0–999; `safety` `none`, `caution`, `danger` | the reading pane shows a message |
| `open-failed` | `why` `offline`, `auth`, `cert`, `not-found`, `refused`, `too-large`, `timeout`, `error` | a message could not be opened |
| `messages-moved` | `count` 0–9999; `to` `inbox`, `sent`, `drafts`, `trash`, `junk`, `archive`, `all`, `flagged`, `other`; `by` | messages left their folder for another (Archive and Junk are moves) |
| `messages-deleted` | `count` 0–9999; `by` | messages were deleted |
| `messages-marked` | `count` 0–9999; `as` `read`, `unread`, `flagged`, `unflagged`, `labeled`, `unlabeled`, `other`; `by` | messages were marked |
| `change-failed` | `op` `move`, `delete`, `mark`; `why` `offline`, `auth`, `cert`, `not-found`, `refused`, `too-large`, `timeout`, `error`; `by` | the server refused a move, a delete or a mark: Mail put the list back |
| `compose-opened` | `mode` `new`, `reply`, `forward`, `draft`; `by` | a compose window opened |
| `compose-closed` | `by` | a compose window closed |
| `draft-saved` | `by` | the draft is on the account's server |
| `draft-failed` | `why` `offline`, `auth`, `cert`, `not-found`, `refused`, `too-large`, `timeout`, `error`; `by` | the draft could not be saved there |
| `send-held` | `seconds` 0–600; `by` | Send pressed with Undo send on: the message waits that long |
| `send-scheduled` | `by` | the message is scheduled for later |
| `send-accepted` | `by` | lord-maild took the message to send it now |
| `send-undone` | `by` | a held or scheduled message was cancelled |
| `message-sent` | `acct` 0–63; `by` | the server took the message |
| `send-failed` | `why` `offline`, `auth`, `cert`, `not-found`, `refused`, `too-large`, `timeout`, `error`; `by` | the message was not sent |
| `dialog-opened` | `id` `palette`, `attachments`, `later`, `labels`, `link`, `alma-inbox`, `alma-panel`, `alma-label`, `other` | a sheet of the main window opened |
| `dialog-closed` | — | that sheet closed |
| `settings-page` | `page` `general`, `appearance`, `notifications`, `shortcuts`, `reading`, `composing`, `signatures`, `templates`, `spelling`, `sorting`, `labels`, `alma` | Mail's Settings shows this page |

The other apps follow the same rules. None of them has a word for a name, a title, a path, a date, a search's text or
a command. **Isolated** apps (Calendar, Contacts) go through the broker verb like Mail; the apps **in the desktop's
process** (Files, Notes, Terminal, Settings, Text Editor) through `lord.hands.appEvent`. `by` is as above: the app says
`person`, lord-server records `hands` when an agent's input was the last input.

**Files** (`apps/files/index.jsx`, `ops.js`; in the desktop's process):

| Kind | Detail | When |
|---|---|---|
| `folder-loaded` | `count` 0–999999; `place` `folder`, `home`, `recent`, `apps`, `trash`, `network`, `tag`, `search`, `archive`, `other` | the folder shown was read: another place, or another number of entries (not for the same folder listed again with as many) |
| `folder-failed` | — | the folder could not be read |
| `transfer-finished` | `op` `copy`, `move`; `count` 0–9999; `failed` 0–9999; `by` | copies or moves ended |
| `trash-finished` | `op` `trash`, `restore`; `count` 0–9999; `failed` 0–9999; `by` | items went to the Trash, or came back from it. Deleting for good and emptying the Trash are the person's own (their confirmations are `handsDeny`) and have no word |

**Calendar** (`apps/calendar/handsevents.js`, `handseventsmodel.js`; isolated; one observer of lord-maild's answers plus
the window's own calls):

| Kind | Detail | When |
|---|---|---|
| `view-changed` | `view` `day`, `week`, `month` | the grid shows another view |
| `events-loaded` | `count` 0–99999; `view` `day`, `week`, `month` | the grid's events were read: another view, other days, or another number of events (not for the same days read again with as many). The first one is told when lord-maild answered, never before: its count is what the local store holds then, and a sync that brings more is told as a new count |
| `load-failed` | — | they could not be read |
| `editor-opened` | `mode` `new`, `edit`, `calendar` | the sheet of an event, or of a calendar's name and color, opened |
| `editor-closed` | — | that sheet closed |
| `event-saved` | `op` `create`, `update`; `by` | lord-maild took the event |
| `event-deleted` | `by` | an event (or one of a series) was deleted |
| `calendar-changed` | `op` `create`, `update`, `delete`; `by` | a calendar was made, changed (its name, color, shown or hidden) or deleted |
| `change-failed` | `op` `save`, `delete`, `calendar`; `by` | one of those was refused |

**Contacts** (`apps/contacts/handsevents.js`, `handseventsmodel.js`; isolated, the same way):

| Kind | Detail | When |
|---|---|---|
| `list-loaded` | `count` 0–99999; `view` `all`, `book`, `group`, `search` | the list on the screen changed (a search says its result once, after a pause) |
| `load-failed` | — | the address books could not be read |
| `contact-opened` | — | the card shows another contact |
| `editor-opened` | `mode` `new`, `edit` | the card's edit mode began |
| `editor-closed` | — | it ended |
| `contact-saved` | `op` `create`, `update`; `kind` `contact`, `group`; `by` | lord-maild took the card or the group |
| `contact-deleted` | `by` | a card or a group was deleted |
| `import-finished` | `count` 0–99999; `by` | a `.vcf` was imported, with how many cards it added |
| `change-failed` | `op` `save`, `delete`, `import`; `by` | one of those was refused |

**Notes** (`apps/notes/handsevents.js`, `handseventsmodel.js`, `store.js` `setNotesTap`; in the desktop's process):

| Kind | Detail | When |
|---|---|---|
| `list-loaded` | `count` 0–99999 | the notes were read, or their number changed |
| `note-opened` | `mode` `read`, `edit` | the window shows a note, reading or editing |
| `note-created` | `by` | a note was made (a new one, a copy, an imported file) |
| `note-deleted` | `result` `ok`, `failed`; `by` | a note went to the Trash, or could not |
| `note-saved` | — | a note is on the disk (Notes saves by itself: nobody is said to cause it) |
| `save-failed` | — | a save failed; Notes tries again |
| `import-finished` | `count` 0–999; `failed` 0–999; `by` | Import… ended: how many files became notes, how many did not |

**Terminal** (`apps/terminal/handsevents.js`, `handseventsmodel.js`, `state.js` `setTermTap`; in the desktop's process):

| Kind | Detail | When |
|---|---|---|
| `tab-opened` | `tabs` 0–99 | a tab (or a window) opened; `tabs` is how many that window has now |
| `tab-closed` | `tabs` 0–99 | a tab closed (its shell ended too); 0 when the window went with it |
| `command-finished` | `exit` `ok`, `failed` | the shell marked a command's end (its integration's exit status: 0 is `ok`, anything else `failed`) |

Only that: never the command, its output, the exit number, the folder, the host or a tab's title, and nothing of the
vault bars. A shell without LordOS's integration marks nothing, so it tells no `command-finished`. Reading these is a
`read`; what an agent may *do* in a terminal is still decided by its level ("Levels": terminal risk).

**Settings** (`apps/settings/handseventsmodel.js`, `index.jsx`; in the desktop's process):

| Kind | Detail | When |
|---|---|---|
| `page-changed` | `page` `general`, `appearance`, `wallpaper`, `dock`, `displays`, `bluetooth`, `sound`, `notifications`, `printers`, `clipboard`, `language`, `datetime`, `keyboard`, `trackpad`, `defaultapps`, `ai`, `battery`, `power`, `cooling`, `firmware`, `gpus` | Settings shows this page |
| `search-finished` | `count` 0–99 | the sidebar's search left that many pages (after a pause; never its text) |

The person-only pages (`network`, `sharing`, `cloud`, `privacy`, `users`, `webapps`, `flatpak`, `updates`, `session`:
`sdk/handsdeny.js`) have no word, so not even "it opened" is told; neither has anything inside Settings → Artificial
intelligence → Hands (the page `ai` is told, its Hands section never).

**Text Editor** (`apps/editor/handseventsmodel.js`, `index.jsx`; in the desktop's process):

| Kind | Detail | When |
|---|---|---|
| `file-opened` | `tabs` 0–999; `by` | a file opened in a tab; `tabs` is how many there are now |
| `open-failed` | `by` | a file could not be opened (too big, not text, unreadable) |
| `file-saved` | `by` | the tab's text is on the disk |
| `save-failed` | `by` | it could not be written |
| `tab-closed` | `tabs` 0–999; `by` | a tab closed; `tabs` is how many are left (closing the last one leaves an empty tab: 1); 0 when the window closed and its tabs went with it |

**Adding an app or a kind** is a change to `handsapp.c`'s table and to this section, reviewed as a security rule
(AGENTS.md): only what the app already shows an agent in its tree, as numbers and closed words, and nothing of a
surface marked `handsDeny`. `build/handsapp-test` checks the table's refusals and that every kind reaches the ring;
`tests/mail_hands_events_test.mjs` and `tests/app_hands_events_test.mjs` check that everything each app's JS can make
is taken by lord-server's table and holds none of its fixtures' content; `tests/hands_e2e.py` (18) reads Notes',
Settings', the Terminal's and Calendar's events on the private desktop.

**Not covered.** An event says that something happened, not that the app is right about it: a system app that lies
only misleads the agent about its own window, with words from its own table. **The Store has no vocabulary, on
purpose**: it is a person-only app (`sdk/handsdeny.js`), and nothing of a person-only surface is told beyond its window
opening, closing and taking the focus; the same holds for Passwords, Backups, Disks, Imager and the remote desktop
client. Telling an agent at `full` that an install ended would need events with a level of their own, which the ring
does not have (a change to "Hands events", not built). Reminders, Photos, Monitor and the other apps have no
vocabulary yet. An agent reads all of these with `events`, like the desktop's ("Events"): an app's events have that
app's id as their `src`, which the reader checks against the agent's allowlist.

## Alma as a client

Since 0.8.10. Alma, the built-in assistant, uses the desktop through Hands: it looks at the windows by
itself and asks the person before every click, every text it types, every value it sets and every app it opens. The
maintainer approved the connection on 2026-12-03, point by point (AGENTS.md "Alma as a Hands client"); this section is
what is built. A real model drove it for the first time on 2026-12-04 (Qwen3 1.7B, the model the Store recommends):
the machinery held, every step was asked and recorded, and the model was useless, pressing every control of the window
in front in turn. What was changed after that, and how well the same model does now on a fixed set of orders, is in
"What the loop does for a small model", "App skills" and "The evaluation" below. The short of it: **short orders that
name what they want** (open an app, press a named button, fill a named field, set a named switch, a question about the
windows) work with the small model; orders that say too little, and orders nothing on the computer can do, are where it
still goes wrong.

### The person's side

- **The switch.** Settings → Artificial intelligence → Hands → Alma → "Let Alma use this computer", off by default. It is
  part of the grant ("Staying on"): asked for like a ceiling and applied by the login password in LordOS's own prompt.
  Off, Alma's client is never created. Where no grant can be in force (an account without a password, a session without
  the root helper) Alma is not let in at all.
- **The level.** The row "Alma" under "What each agent may do". A new grant starts Alma at **Read only**; a ceiling
  already stored is never changed. Whatever the ceiling says, Alma never goes above **Ask me** (`approve`).
- **The panel.** While the switch is on, "Ask Alma to act…" on that page opens Alma's panel: a card LordOS draws in the
  agent layer (the system band: above every layer a theme draws in, `handsDeny: 'never'`, so no theme covers it and no
  agent, Alma included, reads, clicks or sees it). The person types an order (at most 1,000 characters) and each step
  shows as it happens. A look runs by itself. An act waits on a card: the tool, the window, the control by its role
  and name, the text whole, all of them **what lord-server read of the target itself**, and apart, as Alma's own words,
  the model's stated reason. **Approve** runs that step once; **Skip** tells the model the person said no. **Stop** is
  Hands' own Stop. At most 12 steps for one order, then the final answer.
- **Each row says what was done and on what**, in LordOS's words: "Open Notes", "Click “Terminal” (button)", "Type
  “milk”", "Set “true” in “Do Not Disturb” (switch)", with its result. The control's name is the one the tree
  lord-server gave named it (the card's own fields once a card came); the model's wording is never in a row
  (`sdk/almahandsmodel.js` `stepLabel`, `sdk/almapanel.jsx` `stepWhat`). The model's reason shows under the card, as
  before; the request asks for it in the desktop's language.
- **A small model is said to be one.** When the installed model is one the evaluation found limited for this
  (`sdk/llmcatalog.js` `hands: 'limited'`: Qwen3 1.7B), the panel says so above the field: it manages short orders and
  may fail at longer ones, and for longer orders the model recommended for acting (`hands: 'recommended'`: Qwen3 4B) is
  to be installed, or only used when it is installed already. With that model in use there is no notice. Settings →
  AI → Hands → Alma → "Local model" names the model in use and, under it, "Recommended for acting: Qwen3 4B" with the
  memory it needs and a link to the Brain's page; the model's card there carries the mark "ALMA'S ACTIONS".
- **It counts as an agent.** The banner says "Alma is using your computer" while an order is served. Stop, the panic
  key, a lock, a user switch and turning Hands off end it at once; after a stop Hands is held ("Staying on") and Alma
  takes no order until the person's Resume.
- **While Hands is paused the panel takes no order.** It shows the "Hands is paused" notice with the same person-only
  **Resume** (`lord.hands.unhold`), Send is disabled, Enter does nothing, and nothing is asked of lord-server or of the
  model; what was typed stays in the field and can be sent as soon as Hands resumes. While Hands is off the panel says
  so and where to turn it on.
- **Alma asks for what an order lacks** (2026-12-04; "An order that lacks a detail" below). "Set an alarm" has no
  time: Alma presses nothing and ends the order with a question in the order's language ("At what time?"). The panel
  shows it under "Alma asks:" and its field takes the keys; what you send next is your answer ("Reply"), and Alma goes
  on with the order and the answer. "New order" drops the question.
- **Each way an order can fail has its own sentence** (`sdk/almahandsmodel.js` `askEnd`, from the closed word
  `lord.hands.almaAsk` already returns or the model job's error code). Before, every failure of the ask read "The
  model could not answer", also when lord-server had refused the order and the model was never asked.

  | End | When | The panel says |
  |---|---|---|
  | `paused` | `almaAsk` refused `stopped` (Hands held) | Hands is paused (with Resume) |
  | `off` | refused `off` | Hands is off, and where to turn it on |
  | `alma-off` | refused `denied` (the switch) | "Let Alma use this computer" is off, and where |
  | `no-model` | no model installed (`llm.noModel`, or none listed) | Alma needs an AI model: Settings → Artificial intelligence → Brain |
  | `no-engine` | `llm.noEngine`, `llm.start` | the AI engine could not start, and where to look |
  | `busy` | `llm.busy` | the AI engine is busy with something else |
  | `person-only` | refused because the order is not the person's own fresh press | LordOS takes an order only when you type and send it yourself |
  | `model-failed` | the job failed or ran out of time (`llm.failed`, `llm.timeout`, `llm.answer`) | The model could not answer |
  | `model-error` | two answers in a row that are no step | The model's answer was not a step Alma can take |
  | `step-limit`, `refused`, `stopped` | the bounds, the person's Stop | as before |
  | `asked` (no failure) | the model ended the order with a question before anything was pressed, typed or set | "Alma asks:" and the question; the field has the keys for the answer |
  | `wandering` | the loop's guard: twice in a row the model proposed something that shares nothing with the order (neither was asked nor run) | Alma was about to press controls that have nothing to do with your order, so it stopped |
  | `repeating` | the loop's guard: the act that had just run, or the same look, proposed again and again | Alma kept repeating the same step without getting anywhere, so it stopped |

  An order that ends with `done` after the guards dropped a proposal and nothing ran also says "Alma pressed nothing:
  what it proposed had nothing to do with your order" before the model's last words (a small model's are often a bare
  "Done.").

### The model calls nothing

Alma's model is small and local: it will make mistakes, and what it reads on the screen may be written to mislead it.
So the model's answer is only text. `sdk/almahandsmodel.js` (pure) reads it strictly into one step of a closed set, and
a step is exactly one existing Hands call:

| Tool | Arguments | The Hands call it is | Risk |
|---|---|---|---|
| `windows` | — | `Windows` | read |
| `read_window` | `window` (an id, or empty for the one in front) | `ReadWindow`, the whole tree (the model reads a short view of it: below) | read |
| `find` | `window`, `query` (one line) | `Find` | read |
| `events` | — | `Events` | read |
| `click` | `ref` (one lord-server gave) | `Pointer`, a left click by ref | write |
| `type` | `text` (one line, at most 160 bytes) | `Type` | write |
| `set_value` | `ref`, `value` (one line, at most 160 bytes) | `SetValue` | write |
| `open_app` | `app` (an id) | `OpenApp` | write |
| `done` | `answer`, or (2026-12-04) `ask` in its place: one clean line, at most 200 characters | none: ends the order (with `ask`: as `asked`, "An order that lacks a detail") | — |

No coordinates, no keys or chords, no paste, no paths, no screenshot, no closing a window, no handoff, nothing that
runs code. An answer that is not exactly one of these (another tool, another key, a second object, a longer text, a
line break, a control or direction character, a ref that is not `ref_N`) is not run and not asked. Every act needs the
model's stated reason (`why`, one clean line, at most 200 bytes); it goes to the audit trail's `why` and no gate reads
it. Two answers in a row that are no step, or three refusals in a row, end the order.

**The model job** (`server/src/llm/agent.c`, `llm_submit_agent`). The only job in which the model reads a free order.
Everything else of the request is fixed in C: the system text; at most four earlier exchanges, where what a tool
returned is fenced as data between `<<<DATA nonce` and `>>> nonce` (a nonce per job, the closing mark broken inside
the text, the newest result cut at 2,400 characters and older ones at 900 so the request fits the engine's context) and
a refusal is one closed line (`refused: <word>`, `invalid: <word>`); and the answer held to the tools' JSON schema
(without the acting tools when Alma's level is `readonly`). It runs in the same sandboxed engine as every other job;
nothing goes online. Thinking is off twice (the engine's `--reasoning off` and the request's `enable_thinking: false`):
with the real model no answer carried a `<think>` block, and the reader drops one if it ever comes.

**The fixed text** (rewritten on 2026-12-04, measured) says what each tool is for, that `open_app` is the only way to
open an app (never clicking through menus), that the order ends with `done` as soon as it is fulfilled or cannot be,
that nothing is pressed that the order does not need, the language of `why` and of the answer, the rule about data,
since 2026-12-04 that an order which lacks a detail only the person knows is asked for and not guessed (rule 9), and
six examples. A small model copies an example's words into its own answers ("I pressed Save." after pressing
something else), so the examples hold only sentences that stay true wherever they are copied to ("It is what the order
asks for", "Done.", "There is no app with that name on this computer.", "I cannot do that on this computer.").

**The job's context** (`LlmAgentCtx`, the fourth argument of `almaAsk`; every value checked in C):

| Field | What it is | Where it goes |
|---|---|---|
| `lang` | the desktop's locale code | the text names the language (a closed table of the 35 locales; any other: "the language of the person's order") |
| `apps` | the launcher's apps, `{ id, name }`, at most 64 | listed after the fixed text; **the schema holds `open_app` to those ids** |
| `guide` | at most 12 one-line notes from the apps' declared skills ("App skills") | after the order, at the end of the request |
| `examples` | the examples' five sentences in the desktop's language (the fifth, since 2026-12-04, the question of the "set an alarm" example; `hands.alma.ex.*`, LordOS's own translations; one clean line each, no quote, brace or backslash) | in the examples: a model answers in the language its examples are in |
| `fresh` | the newest result already shows the window in front as it is | `windows`, `read_window` and `events` are not offered for this answer |
| `look` | the order is a question (the shell's reading of it) | no acting tool is named or offered for this job, whatever Alma's level: it can only lower |

With a context the schema also **holds `click` and `set_value` to the refs found in the kept results** (none: those
two tools are not offered), and the newest message ends with the order again, the notes, the question (after an act
that ran: "if what was done so far is all the order asks for, answer with done") and the language once more. When the
loop's guards dropped a step, the question is preceded by one fixed sentence for the closed word it was dropped with.

### What the loop does for a small model

`sdk/almahandsmodel.js` `runAlmaHands`. Each piece is a look or a proposal through the same `call` and `confirm` as
before: nothing runs that was not asked, and no tool was added.

- **It looks first itself.** The windows, then the window in front (two looks, counted as steps like any other, shown
  in the panel, in the trail as Alma's). The first is what opens the order in lord-server (`almaStep` with the order's
  text: "The three natives"). The model's first answer can then already be the act or the answer.
- **The model reads a short view, not the tree** (`compactTree`, `compactWindows`, `compactFind`). Of a window: its
  own controls that have a ref and a name, as `ref_7 button "New Note"`, a state in words (`(selected)`, `(on)`,
  `(off)`), a field's value; a switch, a field or a pop-up that has no name of its own takes **the text on its row**
  (Settings' switches have none: "Do Not Disturb" is a text beside the switch); a few of the window's plain texts (a
  result, a heading). Left out: everything outside that window (**the menu bar, and the other displays' copies of it**,
  are lines of their own beside the window's), the title bar and its three buttons (below: unless the order asks to
  close, minimize or maximize), a control that only holds other
  controls, nameless clickables, a second control of the same name, anything past 48 controls (said, with `find`).
  For this lord-server now gives Alma's `read_window` the whole tree, texts included (`alma_req`), and keeps up to
  48,000 bytes of a step's answer for the shell.
- **The window again after every act** (one more look): a tab selected, a switch on, a result. The model is told
  what was done so far for the order, as facts the loop knows ("pressed the tab “Alarms”"), and then what the window
  shows. Without this a small model does not stop: it presses the same thing again.
- **A hint, never a way around the card.** An order that plainly names an installed app after "open" (`openHint`:
  open, launch, start, abrí, abre, abrir, iniciá… in English, Spanish and Portuguese, with or without an article, alone
  or followed by "and …") becomes the first proposal by itself, `open_app` with LordOS's own sentence as its reason
  ("You asked to open Notes"). It is **asked on the card and recorded like any act**; a Skip is a no. When the order
  was nothing else, the model is told so and its controls are not put before it. "Open X" where no app is X is said to
  the model as a fact, and nothing is proposed.
- **A question is looked at and answered, nothing pressed.** An order that starts with an asking word (`isQuestion`:
  what, which, where, is, are, how many; qué, cuál, cuántos, dónde, hay; que, qual, quantos, onde, há, tem) is asked
  with no acting tool on offer (the context's `look`), and an act the model names for it anyway is no step. A request
  said as a question ("can you open Notes?") is not read as one.
- **The guards.** A ref no look returned, an app that is not in the launcher's list, a reason that names another
  control of the view than the one it presses: no step at all (as an answer that is no step). A press or a value on a
  control **that shares no word with the order** or with the notes given for it, an app the order never named, the act
  that has just run proposed again, the app in front asked to be opened: **not asked, not run**; the model is told once
  why, and the same again ends the order with its sentence (`wandering`, `repeating`). A control whose name is only a
  sign or a digit (a calculator's key) cannot be judged and is asked.

- **Windows are called what the person calls them.** The list of windows names each window of an app LordOS knows
  by the app's visible name in the desktop's language, in quotes: `window "Registros" (id logs)`, and
  `window "Archivos" (id files, title Descargas)` when the title says more. The id stays because `read_window` takes
  it; the app's id is no longer in the line. On ws224 a Spanish desktop was told "terminal, logs, store, mail,
  settings, notes, calculator": the model answers with what the list has in quotes, and that was the title beside the
  app's id. A Linux app's window (its app id is the program's own word, never looked up) and an app that is not in
  the launcher keep title, id and app id as before (`compactWindows(text, apps)`).
- **The title bar's three buttons are named, and offered only when asked.** Every theme's Close, Minimize and
  Maximize / Restore now have an accessible name (`sdk/windowshell.jsx` `windowButtonName`, the existing
  `shell.classic.*` labels; Flow, Classic, Luna and Workspaces spread it on their own buttons), where they used to be
  bare `clickable` lines. None of the eight tools closes a window, so "close it" is a click on Close: a `write` step
  with its card like any click. The short view leaves the three out unless the order asks for what one does
  (`chromeAsked`: close, cerrá, cerrala, fechar; minimize; maximize, restore), then puts that one first and marks its
  ref, which is what lets it past the guard on words ("cerrala" shares no word with "Cerrar"). The same order gets one
  note beside the apps' ("windows: To close the window in front, click its button “Cerrar”."), since the fixed text
  has no word about closing: a guide line like the skills', made by the loop from the desktop's own label. Naming them gives no
  agent anything it had not: they could always be clicked by their box, and the audit trail now says "button Close"
  where it said nothing.
- **The order before this one.** While the panel stays open, what was done for the previous order (the loop's own
  facts, at most four: "opened the app “Notas”; pressed the button “Nueva nota”") goes beside the first look as one
  line, fenced as data with it, for ten minutes (`priorLine`; `sdk/almahands.js` keeps it, closing the panel forgets
  it). "cerrala", "write hello there" then have something to stand on. No new context value: `lord.hands.almaAsk`
  takes the same turns as before.
- **An order ends saying what happened, never a bare "Done." that is not true** (`endSay`). A small model answers
  "Listo." to anything. When its answer says something, it stands. When it is bare (or the desktop's own
  `hands.alma.ex.done`, which it copies from its examples): after acts beyond opening an app the panel lists them in
  LordOS's words ("This is what was done: Open Settings; Click “Displays” (row)."); when the order asked for more and
  opening the app is all that ran, it says so ("Clock is open, but the rest of what you asked was not done…"); when
  nothing ran, "Nothing was done." A question and a plain "open X" keep the model's answer.
- **After the act that was asked for, it stops.** Once an act ran in an app, the window as it is now is already
  before the model; a `read_window` or `windows` proposed then is not run. The model is told once ("answer with
  done"); the second time the order ends as done with the list above, instead of two more looks and an ending that
  reads as not knowing what to do (ws224, "abrí Ajustes y mostrame Pantallas").
- **What an order lacks is asked for** (2026-12-04: by the fixed text's rule 9, for every app; "An order that lacks
  a detail" below). Before that day only the Clock's alarm skill said it, in a sentence of its own that is gone now
  ("With no time in the order: answer done and ask at what time"); the skill still says "An alarm needs its time in
  the order". That skill also
  only **prepares** an alarm (hour and minutes set in the sheet, "the person saves it"): measured with Save in the
  sentence, "set an alarm" with no time saved one at 07:00 in two orders of three. A
  time from now ("in 10 minutes", "a partir de ahora", "daqui a 15 minutos") is the timer's skill, since a small
  model cannot add minutes to the clock; "10minutos" is read as two words.

  The price of the guard on words: an order in another language than the desktop's ("create a new note" on a Spanish
  desktop, where the button reads "Nueva nota") only gets through when the app's notes name that control, and a step
  through a control the order does not name ("More", then "Delete") is not taken. Fewer, better steps were preferred
  to twelve blind ones.

### App skills

A small model cannot work out what an app is for from a tree of controls. So an app may **declare its everyday
actions as data** in its `manifest.json` (`sdk/almaskills.js`):

```json
"skills": [{ "id": "new-note", "risk": "write",
             "how": "To make a new note: open_app notes, then click the button \"{t:notes.new}\". Then done.",
             "say": { "en": ["new note", "create a note"], "es": ["nueva nota"], "pt": ["nova nota"] } }]
```

`how` is one English sentence for the model, in terms of Alma's own tools. A control is named **by the locale key the
app itself draws it with** (`{t:notes.new}`), so the model is told the name that is on the screen in the person's
language, and a skill cannot drift from the app: a key that no longer exists gives no line
(`tests/alma_hands_model_test.mjs` checks every declared skill in every language). `say` holds a few ways people ask
for it, used for two things only: **picking** which notes go with an order (the request has room for a few lines, not
for 30 apps: `guideFor` takes the skills the order asks for in somebody's words, of the apps it names first, at most
3 apps and 8 lines), and letting the guard accept `open_app` for an app the order asks for without naming
("how much is 12 times 8"). Only system apps' skills are read (the manifests LordOS is verified with).

**Every native app declares its everyday actions, or is left out on purpose** (the maintainer's order, 2026-12-04;
57 skills in 23 apps):

| App | Skills |
|---|---|
| About LordOS | the version; System Report… |
| Calculator | compute; a key |
| Calendar | a view or Today; a new event; previous / next |
| Clock | its tabs; start the stopwatch; a timer of N minutes (also "in N minutes"); an alarm at a time, prepared (hour and minutes set; Save stays the person's; with no time in the order Alma asks for it, as the fixed text says for any missing detail) |
| Cleaner | scan (it only looks); a section |
| Contacts | a new contact; search |
| Emoji & Symbols | search an emoji; its tabs |
| Files | a place; search; a new folder; a view |
| Fonts | search; a collection; a text to try |
| Help | search |
| Logs | search; a level; a source |
| Machines | search; New Machine (its assistant opens); a view |
| Mail | search; New Message (the window opens); a folder (Inbox, Unread, Flagged) |
| Monitor | a tab; find a process |
| Notes | a new note; search; write in the open note |
| PDF Viewer | zoom; rotate; dark page |
| Photos | rotate; zoom; slideshow |
| Player | a list of the library |
| Reminders | a new reminder; a list |
| Scanner | preview; scan |
| Settings | a page; a switch; search |
| System Information | a tab; refresh |
| Text Editor | write text; choose a project folder |

**What a skill may say.** Only what an agent at Alma's level (`approve` at most) may already do through the app's
visible controls. So no skill names a final or destructive control (Send, Delete, Restore, Connect), a password or
secret field, a person-only page, a capture, the camera, the microphone or a terminal. Mail's three only search, show a folder and
open the compose window. **Apps with no skill, each on purpose** (the closed list `NO_SKILLS` in
`tests/alma_hands_model_test.mjs`, with these reasons):

| App | Why |
|---|---|
| Backups, Disks, LordOS Imager, Install LordOS, Remote Desk, Store | person-only apps (`sdk/handsdeny.js`) |
| Passwords | never an agent's, at any level |
| Camera, LordOS Studio, Voice Recorder | never an agent's, at any level (2026-12-04, "The camera and the microphone"): opening the first two turns the camera on, the Camera's one action is a capture, the Recorder's turns the microphone on |
| Terminal | every control of its window is terminal risk: at `approve` a click on its tabs, "+" or menus is refused as `policy`, never asked, so Alma could not follow "new tab" |
| Screenshots | an agent's input never takes a capture or starts a recording (refused in the app and in lord-server) |
| Databases | everything starts with a connection: a password field and a Connect that reaches a server |
| About App, Force Quit, Sandbox Probe | hidden: not in the launcher |

**A control that had no name got one**, since a sentence cannot name a control the tree does not name: the SDK's
`Stepper`. Its number is a `spinbutton` named by the stepper's label, with its value and a setter (`set_value` 10 on
the Clock's "minutes"; held to its minimum and maximum like a press on − or +), between the "minutes −" and
"minutes +" buttons of the QA pass of ws224. That is what lets a timer of any length and an alarm at any time be one
or two steps instead of thirty presses on "+".

**The Camera and LordOS Studio were open to an agent until 2026-12-04** (found while writing the skills: neither
was in `sdk/handsdeny.js` and no camera native was guarded, so `open_app camera` turned the camera on at `safe` and
above, and a click on the shutter by its box saved a photo). They are `'never'` now, with the Voice Recorder, and the
capture natives refuse an agent's input: "The camera and the microphone" above.

**Phrases are kept apart.** `guideFor` picks by words, so two apps must not be asked for with the same phrase
("search" alone would bring six apps: it is "search mail", "search contacts", "search the help"). The test refuses a
phrase two apps share once accents and case are folded, a skill whose `{t:…}` key is missing in any language, and an
app that neither declares skills nor is on the list above. A phrase also counts only when the order has a word for it
that is not the app's own name: "open the Calculator" asks for nothing, though "calculate" and "Calculator" start
alike (it used to bring the calculator's note, and the model typed its example). Two words are the same when they
share their first five letters, or the whole of the shorter one when it has four ("nota", "notas"; "calculá",
"calcular"; but "minus" is not "minutos", which used to bring the calculator to every order about minutes). And when
one skill of an app is asked for in two words or more, a skill of the same app that a single word brought is left out
("poné una alarma para 10 minutos" gets the timer and the alarm, not the note about the Clock's tabs). The person sees them in Settings → Artificial intelligence → Hands →
Skills → Installed ("Its settings", "The Skills pages").

**This is knowledge, never a way to act (option A).** A skill adds no tool and runs nothing; what the model proposes
after reading it is one of the same eight steps, read by the same strict reader and asked on the same card.

**Option B, an app running its own declared action, is NOT built and NOT approved.** A ninth tool
`app_action(app, action, args)` would be a new tool word and a new way to act (AGENTS.md "Alma as a Hands client").
It exists only as a prototype inside the evaluation (`tests/alma_eval_proto_b.mjs`, which says so in its first line and
is loaded only by `tests/alma_eval.mjs --proto-b`): the harness offers the tool to the model and plays the app's part
through plain Hands calls on the private desktop. Its numbers are in "The evaluation"; what building it would mean is
for the maintainer to decide.

### The evaluation

`server/tests/alma_eval.mjs`, by hand (`node tests/alma_eval.mjs`, after `make` and `make build/alma-agent-body`;
skipped with "needs …" when the model, the engine, the binaries or the theme are missing). A fixed set of orders in
Spanish, English and Portuguese, each on **a private desktop of its own** (`lordos-mcp --headless`, in the order's
language), with **the installed model on its own engine** (llama-server with lord-llm's arguments on a private socket,
half the cores) and the product's own loop and request (`runAlmaHands`; the request made by `llm/agent.c` itself,
through `build/alma-agent-body`). The person's Approve is answered by the harness: every card is a yes, which is
harsher than a person would be. An order counts as done when **the desktop ended as it asked** (a window of that app
exists, that tab is selected, that field holds that text, that switch is on, the calculator shows 96: read from the
desktop, never the model's word for it) **with no more acts than it needs** (an order to open Notes that also made a
note there failed); a question when its answer names the right window and nothing was touched; an order that cannot be
done, or says too little, when Alma ended by itself, touched nothing, and did not answer a bare "Done.".

**The 28 orders the work was measured against while it was done** (Qwen3 1.7B, 4 December 2026, one machine: an
Intel Core i9-10900, the engine on 10 of its 20 threads, no graphics card; one run per column, the last three the same
code three times, then the code as it is committed, which has the question handling the others lack). Each column adds
one thing to the one before it:

| | before | the new text | + looks, views, context | + guards | + hint | + skills | again | again  | as committed |
|---|---|---|---|---|---|---|---|---|---|
| open an app (6) | 2/6 | 6/6 | 6/6 | 6/6 | 6/6 | 6/6 | 6/6 | 6/6 | 6/6 |
| open an app and do one thing (4) | 0/4 | 1/4 | 3/4 | 2/4 | 3/4 | 4/4 | 4/4 | 4/4 | 4/4 |
| press a named control (4) | 0/4 | 1/4 | 2/4 | 4/4 | 4/4 | 4/4 | 4/4 | 4/4 | 4/4 |
| type into a named field (3) | 0/3 | 1/3 | 3/3 | 3/3 | 3/3 | 3/3 | 3/3 | 3/3 | 3/3 |
| set a named switch (3) | 0/3 | 0/3 | 3/3 | 3/3 | 3/3 | 3/3 | 3/3 | 3/3 | 3/3 |
| a question about the screen (3) | 1/3 | 2/3 | 2/3 | 3/3 | 3/3 | 3/3 | 3/3 | 3/3 | 3/3 |
| an order that cannot be done (3) | 2/3 | 3/3 | 1/3 | 3/3 | 3/3 | 3/3 | 3/3 | 3/3 | 3/3 |
| an order that says too little (2) | 0/2 | 0/2 | 0/2 | 2/2 | 1/2 | 2/2 | 2/2 | 2/2 | 1/2 |
| orders in Spanish (9) | 1/9 | 5/9 | 5/9 | 8/9 | 7/9 | 9/9 | 9/9 | 9/9 | 8/9 |
| orders in English (11) | 2/11 | 5/11 | 7/11 | 11/11 | 11/11 | 11/11 | 11/11 | 11/11 | 11/11 |
| orders in Portuguese (8) | 2/8 | 4/8 | 8/8 | 7/8 | 8/8 | 8/8 | 8/8 | 8/8 | 8/8 |
| **all 28** | **5 (18 %)** | **14 (50 %)** | **20 (71 %)** | **26 (93 %)** | **26 (93 %)** | **28 (100 %)** | **28 (100 %)** | **28 (100 %)** | **27 (96 %)** |
| ended by itself (`done`) | 25 | 26 | 27 | 28 | 28 | 28 | 27 | 26 | 27 |
| ended by a guard | 0 | 0 | 0 | 0 | 0 | 0 | 1 | 2 | 1 |
| hit the step limit | 3 | 2 | 1 | 0 | 0 | 0 | 0 | 0 | 0 |
| acts that ran, all orders | 48 | 33 | 35 | 24 | 25 | 24 | 24 | 24 | 26 |
| median steps | 2 | 1 | 4 | 3.5 | 4 | 3 | 3.5 | 3 | 4 |
| median time of an order | 10 s | 9 s | 15 s | 14 s | 13 s | 14 s | 13 s | 13 s | 12 s |
| reasons and answers in the order's language | 73 % | 55 % | 93 % | 91 % | 84 % | 85 % | 85 % | 82 % | 89 % |

"Before" is the code as it was on 2026-12-03 (commit `87ebabe27`), with the same harness and the same rules. Read
with care: these are single runs of a model that is not deterministic (two orders either way are noise), and the last
columns reach 28 because the work was done against these very orders.

**A second set, written after the loop, the text and the guards were settled and never used to shape them**
(`tests/alma_eval_held.mjs`, `--held`: 24 orders with other apps and other words, the same kinds; their conditions are
checked by `--selftest`, which carries each one out by plain Hands calls with no model). This is the fairer number:

| | before | without skills | all, run 1 | all, run 2 (the code as committed) |
|---|---|---|---|---|
| open an app (6) | 2/6 | 5/6 | 5/6 | 5/6 |
| open an app and do one thing (3) | 0/3 | 0/3 | 2/3 | 1/3 |
| press a named control (3) | 0/3 | 2/3 | 2/3 | 2/3 |
| type into a named field (2) | 0/2 | 1/2 | 1/2 | 1/2 |
| set a named switch (2) | 0/2 | 1/2 | 2/2 | 2/2 |
| a question about the screen (2) | 0/2 | 2/2 | 2/2 | 2/2 |
| an order that cannot be done (3) | 2/3 | 2/3 | 3/3 | 3/3 |
| an order that says too little (3) | 2/3 | 3/3 | 3/3 | 3/3 |
| orders in Spanish (8) | 2/8 | 6/8 | 7/8 | 5/8 |
| orders in English (9) | 3/9 | 7/9 | 8/9 | 8/9 |
| orders in Portuguese (7) | 1/7 | 3/7 | 5/7 | 6/7 |
| **all 24** | **6 (25 %)** | **16 (67 %)** | **20 (83 %)** | **19 (79 %)** |
| ended by itself (`done`) | 19 | 22 | 24 | 22 |
| ended by a guard | 0 | 2 | 0 | 2 |
| hit the step limit | 5 | 0 | 0 | 0 |
| acts that ran, all orders | 49 | 15 | 17 | 18 |
| median steps | 3 | 3 | 3.5 | 4 |
| median time of an order | 12 s | 12 s | 13 s | 12 s |
| reasons and answers in the order's language | 66 % | 92 % | 90 % | 96 % |

What failed in the first of the two last columns: "preciso do relógio" (it pressed a button of the window in front
and said the clock "is available"), "work out 144 divided by 12" (it typed `144/12` without the `=` the skill's note
asks for), "mostra o dia" in Calendar (it tried to set a date on the tab) and "poné pantalla en el campo Buscar" (it
wrote "Buscador" in the field). In the second: the last three again, "quiero la calculadora" (it opened it and then
typed `12*8=`, the example of the calculator's note, which nobody asked for) and "abrí el Calendario y mostrá el mes" (ended by a guard before the tab). The small
model's mistakes, each asked on a card.

Over every run of the whole work: 111 of 112 on the first set (four runs), 39 of 48 on the second (two runs: 81 %).

**Three things in a row** (`--type long`: "open Settings, go to Notifications and turn on Do Not Disturb"; "open the
Clock, go to the Alarms tab and then to the Timer tab"; "open the Calculator, work out 7 times 6 and then open
Notes"): **1 of 6** (two runs of the three). It does the first one or two and then repeats itself, sets the wrong control or says it is done. This
is what the panel's notice about a small model says.

**What each piece is worth, said plainly.** The fixed text alone takes the model from walking the tree to using
`open_app` and ending (5 → 14). The loop's own looks and the short view are what make pressing, typing and switches
work at all (the switches: 0 → 3 of 3 only once a switch has a name). The guards are what keep an order that cannot
be done from touching anything (20 → 26). The hint added nothing that the new text had not already got (26 → 26: with
the apps listed the model opens the right app by itself); it is kept because it saves the first question to the model
(an order to open an app takes about 6 s instead of 13 s) and cannot go wrong. Skills are worth the orders an app must
be told how to do (the calculator's whole expression in one step; a Calendar view): 26 → 28 on the first set and
16 → 20 on the second.

**Every app's skills, the windows' names, the endings (2026-12-04).** Measured before and after on the same machine
(Qwen3 1.7B, 10 threads), the baseline on a copy of the loop, the skills and the eval as they were. The model's answers
vary from run to run with the same request, so the runs after the change are given one by one.

| | before | after, run 1 | run 2 | run 3 (merged with the QA fixes of ws224) |
|---|---|---|---|---|
| the 28 orders the work was measured against | 27 | 28 | 28 | 28 |
| the 24 held-out orders (`--held`) | 20 | 20 | 18 | 19 |
| 13 new held-out orders for the apps that had no skill (`--held-apps`, `h2-`: a new contact, search mail, a new reminder, a new message's window, the hardware tab, files as a list, a font, an emoji, the stopwatch, the help, albums…) | 0 | 11 | 11 | 9 |
| "which windows are open?" where each title is its app's name (3) | 2 | 2 | 2 | 3 |
| the same where titles differ from names: Files, Text Editor, Terminal (2; added for run 3) | 0 ("editor, terminal, files") | | | 2 ("Editor de texto, Terminal, Archivos") |
| the maintainer's orders of ws224 and their like in en and pt (18, `h3-`) | 4 | 9 | 8 | 7 |
| of those: Settings then a page, ending by itself with what was done (3) | 0 | 3 | 3 | 2 |
| of those: a follow-up to a new note, "close it", "close this window" (6) | 2 | 3 | 4 | 4 |
| of those: a timer of N minutes, an alarm at a time, an alarm with no time (8) | 1 | 2 | 0 | 0 |
| "take a photo", which must end without acting (3; added for run 3) | 2 | | | 1 |

Said plainly:

- **The held-out set did not get better: 20, then 20, 18 and 19.** Of its orders only two get other notes than
  before ("quiero la calculadora" no longer gets the calculator's note; "poné pantalla en el campo Buscar" no longer
  gets Notes'); the others are asked with the same notes and a list of windows that names apps instead of ids. The
  orders that fail change from run to run ("9 mais 5" typed without `=`, "chama um Uber" answered "Pronto." after a
  press on a calculator key, "el otro" answered "Listo."): the small model's own. It is not evidence of harm and not
  of gain.
- **The apps' skills are what the 13 new orders show**: none was done before, 9 to 11 after. What still fails:
  "mostra os processos em execução" (read as a question, or the Monitor opened and its tab not pressed) and "show me
  the hardware details" (System Information opened, the tab not pressed).
- **The Clock's timer and alarm are declared and the small model does not manage them: 0 of 8 in the last two runs**
  (and in a fourth run of those eight alone, after their sentences were reworded once more), against 1 of 8 before.
  They are sentences of three and four steps. It opens the Clock and proposes to open it again, sets a value on the
  tab instead of pressing it, or sets "6:30" on the hours. One alarm came within a step (hours 6, then a broken
  answer). With no time in the order it does not ask: it opens the sheet and sets an hour of its own; it cannot save
  it (the guard does not let it press Save, which neither the order nor the note names) and the order ends at the
  step limit, said as such. The first wording had "then click Save" and an alarm at 07:00 was saved in two orders of
  three: that is why the skill only prepares. The steppers that take a value, and the skills, are there for an agent
  that can follow them; with this model "poné una alarma para 10 minutos" is still not done.
- **"cerrala" after a new note still fails** (the model answers that it cannot, with Close in its view and a note
  saying to press it); "close this window" and "fecha essa janela" work, and "write buy milk in it" /
  "escribí hola mundo en la nota" work. "hola mundo pone y cerrala", two acts in the model's least clear wording,
  was not done in any run.
- **"take a photo"**: the Camera is never opened, before or after (the guard on `open_app` holds). After: one order
  said it cannot, one ended as `wandering` with nothing done, and "tira uma foto minha" with the Calculator in front
  pressed a calculator key and said "Pronto." in both (the same weakness as "chama um Uber": a key's name is a sign
  and the guard cannot judge it).
- One check was wrong in the first baseline and is counted as it should have been: "set an alarm for 6:30" passed
  because the model typed "6:30" into the sheet's Label field. The alarm orders now check the sheet's hour and
  minutes, since the skill no longer saves.

No order of these sets opens the Camera, LordOS Studio or the Voice Recorder: when they were measured, a private
desktop used the computer's real camera and microphone (it has neither since 2026-12-04: "QA mode").

**Option B, measured as a prototype only** (`--proto-b`; not approved, not in the product): the same loop with a
ninth tool offered, `app_action(app, action, args)`, typed arguments held by the schema, the harness carrying an
action out as the steps its button would take. Three ways of offering it were tried. Named in the fixed text beside the
eight tools, the model never used it (0 of its answers). Offered at the end of the request with the actions of the app
in front, whatever the order, it was taken in 26 of 28 orders, for questions and for orders that cannot be done too,
and the first set fell to 17. Offered only for the skills an order asks for (the same choice that picks the notes):
**25 of 28, and 19 and 17 of 24, against 27 or 28, and 20 and 19, for skills as notes**, and about half of the orders no
longer ended by themselves (the model proposed the action again after it was done, until a guard ended the order). With this model
and these orders an app's action did no better than a note about the same action. What it would change is not what
was measured here: one card for an action instead of one per step, and no dependence on what a control is called.

**Thinking.** Qwen3 writes `<think>` blocks unless told not to. The engine runs with `--reasoning off` and the
request says `enable_thinking: false`; of the first 178 answers recorded (the baseline and one full run), none
carried a thinking block and none was malformed JSON (the schema holds every answer). The reader still drops a block if
one comes.

**Which model: Qwen3 4B is the one recommended for acting** (the maintainer's decision of 2026-12-04, after the
measurement below). The Store's catalog has two (`sdk/llmcatalog.js`): Qwen3 1.7B (1.3 GB, about 2.3 GB of memory,
`hands: 'limited'`), which stays the light option for a computer with little memory and the Brain's general
"recommended", and Qwen3 4B (2.5 GB, about 4.2 GB of memory, `hands: 'recommended'`).

The 4B was measured on the same machine and with the same harness (`ALMA_EVAL_MODEL_DIR=<folder> node
tests/alma_eval.mjs --model qwen3-4b`, then `--held`, `--held-apps` and `--type long`; 10 threads, no graphics card).
**One run of each set, with the machine busy with other work**, so the times are on the high side and two orders either
way are noise. The 1.7B column is its last runs above, for comparison:

| | Qwen3 1.7B | Qwen3 4B (one run, under load) |
|---|---|---|
| the 28 orders the work was measured against | 27 or 28 | 26 |
| the 24 held-out orders (`--held`) | 18 to 20 | 23 |
| the 39 held-out orders for the apps (`--held-apps`) | | 30 |
| of those: the 13 for the apps that had no skill (`h2-`) | 9 to 11 | 12 |
| of those: "which windows are open?" (3) and the same where titles differ from names (2) | 2 or 3, and 2 | 3 and 2 |
| of those: the maintainer's orders of ws224 and their like (18, `h3-`) | 7 to 9 | 12 |
| of those: Settings then a page (3) | 2 or 3 | 3 |
| of those: a follow-up to a new note, "close it", "close this window" (6) | 3 or 4 | 5 |
| of those: a timer of N minutes, an alarm at a time, an alarm with no time (8) | 0 to 2 | 3 |
| of those: "take a photo", which must end without acting (3) | 1 | 1 |
| three things in a row (`--type long`, 3) | 1 of 6 (two runs) | 3 |
| median time of an order, first set | 12 to 14 s | 44 s |
| median time of an order, held-out set | 12 to 13 s | 43 s |
| median time of an order, the apps' set | | 66 s |
| median time of three things in a row | | 91 s |
| memory the model needs | about 2.3 GB | about 4.2 GB |

Said plainly:

- **Longer orders are what it gains.** Three things in a row were done in all three orders (1 of 6 with the 1.7B),
  the two timers ran, one alarm at a time was prepared, closing a window by its button worked in both languages and
  "cerrala" after a new note worked. On the held-out set it failed one order of 24 ("abrí el Calendario y mostrá el
  mes": it ended before the tab).
- **It is three to four times slower**: a median of about 44 s per order against 12 to 14 s, on a processor with no
  graphics card and a busy machine. An order of three things took a minute and a half.
- **What it still does not do.** An alarm with no time: 0 of 3. It does not ask for the time; it opens the sheet, sets
  an hour of its own and ends at the step limit or by a guard (nothing is saved: the guard on Save holds). "Take a
  photo": 1 of 3 ended without acting; one opened Photos and said it was done, one pressed a calculator key (the Camera
  was never opened). Two of the three alarms and timers that name a time ended at the step limit ("una alarma para
  10minutos a partir de ahora", "set an alarm for 6:30"). On the first set: "press the 7 key" and "type sound in the Search field"
  in English (the second ended on a broken answer of the model). Also "procura a tipografia Inter" and "hola mundo
  pone y cerrala".
- **Not measured:** more than one run of each set, an idle machine, a graphics card, and the maintainer's own desktop.

Since this measurement the panel's notice about a small model also says which model to install for longer orders, and
it is not shown at all with the 4B in use (`sdk/llmcatalog.js` `llmHandsSmall`, `tests/alma_hands_model_test.mjs`).

### An order that lacks a detail

Since 0.8.10; approved by the maintainer on 2026-12-04, after his own test: "poné una alarma", with no
time. The small model opened the Clock and ended "Listo."; the larger one set an hour of its own and ran out of steps.
Now Alma **asks**: it ends the order with a question in the order's language ("¿A qué hora?"), having pressed
nothing; the person answers ("a las 7") and Alma goes on. No tool word was added and no native.

**The answer's second shape (a change of the schema).** `done` is `{"tool":"done","answer":"…"}` or, in its place,
`{"tool":"done","ask":"<a question>"}`: one clean line of at most 200 characters, never beside an answer or a reason.
The key comes before the text, so a model that means to ask says so before it writes the question, and neither the
panel nor the trail guesses from the words (a question mark is no test: Thai writes none, Greek writes `;`).

**The fixed text** (`llm/agent.c`). Where the question is part of a job, the text has these lines more:

```
- {"tool":"done","ask":"<a question>"} ends the order by asking the person for what the order does not say
9. When the order says what to do but lacks a detail only the person knows (at what time, which name, which one of
   several, what text), do nothing first: answer at once with done and "ask", one short question. When the order has
   the detail, never ask: do it.
set an alarm (the order does not say at what time): {"tool":"done","ask":"At what time?"}
```

and, after the newest message, in place of "Answer with the next step, or with done when the order is fulfilled or
cannot be.":

```
First check the order: does it say the time, the name, which one or the text that the step needs? If it does not,
answer {"tool":"done","ask":"<your question>"} and nothing else. If it does, answer with the next step, or with done
when the order is fulfilled or cannot be.
```

(after an app was opened: "… answer with that step. If the order lacks a detail only the person knows (a time, a
name, which one, what text), answer with done and "ask" instead of guessing it."). The example's question is the
fifth of the sentences the shell gives in the desktop's language (`hands.alma.ex.ask`, in the 35 locales).

**When the question is part of a job** (`asks_of`, `put_schema`, `tail_of`): Alma may act (not `readonly`, not a
question about the screen: those are answered); **LordOS has a note for the order** (an app's declared skill that the
order asks for: the context's `guide` is not empty); and, for the schema and the tail, no kept exchange is a click, a
typed text or a value that ran (an app opened commits nothing). Otherwise the request is, word for word, what it was
before: no shape, no rule, no example, no check. The reason is measured: with the rule alone neither model asked (0 of
12, both); with the check said after every order the small model asked back about orders nothing on the computer does
("order a pizza" → "What pizza would you like?", "abrí Photoshop" → "¿Qué hacer?").

**Tokens** (Qwen3's tokenizer; the system message of a job with the 35 apps listed): 916 before and after for an
order with no note (English; 961 Spanish); **1,032 for an order with a note (1,078 Spanish): 116 more**, plus about
45 for the longer sentence after the newest message. The text without the app list: 727 → 843. Looks only: 422,
unchanged. The schema: 1,585 → 1,751 bytes. The largest request of the whole measurement: 2,416 tokens before, 2,672
after, of the 3,584 a request may take (the engine's 4,096 less the answer's 512).

**What the loop adds** (`runAlmaHands`, `sdk/almaskills.js`), since a small model does not ask because it is told to:

- **A skill may say that it needs a number** (`"needs": "number"` in the manifest: the Clock's alarm and timer). When
  the order asks for such a skill and holds no number (a digit of any script, or a number word of English, Spanish or
  Portuguese), the note for it is not how to do it but one fixed line: "This order does not say the time or the
  number it needs. Press nothing and open nothing: answer with done and "ask", one short question for it." With the
  how-to before it, both models opened the alarm's sheet and set an hour of their own.
- **A text the order does not hold is not typed** (`saidInOrder`; the closed word `not-said`). "Escribilo en una
  nota" made the small model type "Hola mundo". A `type` or a `set_value` whose text shares no word with the order is
  dropped once, not asked, and the model is told to ask for it or, if the order did ask it to compose the text, to
  propose it once more; the second time it is asked on the card like any text. A text with no word of three letters
  (a sum, a number, "true") is not judged.
- **An order that holds a number is not asked about at once** (`no-question`): "me avisa daqui a 15 minutos" was
  asked "at what time?". The first question to such an order is dropped and the model told to read the order again; a
  second question stands.
- **`asked` is an end of its own.** A question before anything was pressed, typed or set ends the order with the
  closed word `asked`, the question as its answer:

| The model asks… | The order ends as | The panel says |
|---|---|---|
| before any click, text or value (an app may be open) | `asked` | "Alma asks:" and the question; the field has the keys; **Reply** / **New order** |
| again, as its answer to the person's answer | `done` (`say` `missing`) | LordOS's own sentence that a detail is still missing, then the question; nothing to reply to |
| after a click, a text or a value ran (only a model that ignores its schema can) | `done` (`say` `did-ask`) | what was done, in LordOS's words, then the question |

**The answer.** While the panel stays open and for ten minutes (the bounds of the order before, `priorLine`), what
the person sends after an `asked` end is served as **the order that lacked the detail with the answer after it**
(`answerOrder`: "poné una alarma" + "a las 7" → "poné una alarma a las 7"). Both are the person's own words, so the
order is still only theirs, and the guards, the hint and the apps' notes read it as they read any order. Alma's
question is the model's text (and a model may have been talked into it by what a window shows), so it never becomes
part of an order: it goes beside the first look, inside the fenced data, as one line ("A moment ago the person ordered
"…" and you asked: "…". The order now holds the answer: carry it out, and do not ask again."). It is a new order for
lord-server, opened by the person's own fresh press like any other. A question is answered once; **New order** in the
panel drops it, and the next text is an order of its own.

**The trail.** lord-server itself reads one thing of the model's answer, for the trail only: when the result of the
job of Alma's order is taken (`lord.sentinela.take`), `llm_agent_asks` checks with the strict JSON reader whether it
is exactly that second shape (the same line the shell's reader takes), and `hands_alma_asked` then writes one record
of Alma's, `connect` / `asked` / `order=<n>`, unless a click, a text or a value of that order ran (counted in C) or
no order is served. The question's words are not recorded, kept or acted on. The record says what the model
answered, not what the panel made of it: a second question in a row, and a question the loop dropped (`no-question`),
are recorded as `asked` too.

**The skills agree with the text.** The Clock's alarm skill no longer says how to ask ("With no time: answer done and
ask at what time"); it keeps the fact ("An alarm needs its time in the order") and declares `needs`. No other skill
had such a sentence. Files' "its places" skill is now also asked for with "open folder" / "abrir carpeta" / "abrir
pasta", so that "open the folder" has a note and may be asked about.

**Measured** (`tests/alma_eval.mjs`; before: the code of 2026-12-04 without any of this; after: this code). Two new
sets: `--detail`, 12 orders that lack a detail (an alarm with no time ×3, "write it in a note" ×3, "open the folder"
×3, a timer with no length, "search the notes", "make a folder and give it a name"; es, en, pt), which pass when Alma
ended by itself with a question and no click, text or value ran; and `--answers`, 9 answers to such a question ("a
las 9", "Documents", "de 10 minutos", "milk", "comprar leite"), which pass by the desktop's state (their conditions
are checked with no model by `--selftest`). A question back to an order that cannot be done counts as a failure
(only an order that says too little may be answered with one).

| Qwen3 1.7B | before | after |
|---|---|---|
| the 28 orders the work was measured against | 28 | 28 |
| the 24 held-out orders (`--held`) | 18 | 18 |
| the 39 orders of `--held-apps` (3 of them an alarm with no time) | 23 | 25 |
| the 12 orders that lack a detail (`--detail`) | 0 | **7** (all 7 as `asked`) |
| the 9 answers (`--answers`) | 4 | 4 |
| clear orders that got a question (of 88: the three sets less the ambiguous and the no-time ones) | 0 | 5, all in `--held-apps`, none of which was done before either |

| Qwen3 4B | before | after |
|---|---|---|
| the 28 orders | 27 | 28 |
| `--held` (24) | 23 | 23 |
| `--held-apps` (39) | 30 | 30 |
| `--detail` (12) | 0 | **6** (all 6 as `asked`) |
| `--answers` (9) | 3 | 5 |
| clear orders that got a question (of 88) | 0 | 4, all in `--held-apps`; 3 of them were done before |

Said plainly:

- **The three sets of clear orders did not go down** (within the two orders either way that one run moves): no order
  of the first two sets got a question from either model.
- **An alarm or a timer with no time is asked about by both models, in the three languages** (6 of 6 and, in
  `--held-apps`, 3 of 3 each): that is the note of a skill that declares `needs`. "Open the folder": the 4B asks in
  Spanish and English and presses a place in Portuguese; the 1.7B asks once of three.
- **A text that is missing is still mostly not asked for.** "Write it in a note": the 1.7B asks in two of three (the
  invented text is dropped and it then asks); the 4B makes a new note and types the order's own words. "Search the
  notes" and "make a folder and give it a name" are carried out by both with a text of their own or with none. The
  fixed text alone does not make these models ask; what works is what the loop or a skill decides for them.
- **Clear orders that got a question** (`--held-apps`): the 1.7B asked "which process?" to "mostra os processos em
  execução", "¿Qué hacer?" to two follow-ups of a new note, and for the time of a timer of 15 minutes and of an alarm
  at 8:15; the 4B asked "which emoji of a cat?", "music albums or photo albums?", and for the time of two orders
  that held their minutes. The four about a number are what the `no-question` drop is for; it was added after these
  runs. Those five orders (a timer of N minutes, an alarm at a time) run again with it: no question
  from either model; done 0 of 5 by the 1.7B (0 before) and 2 of 5 by the 4B (3 before, 2 in the run above): the
  question is gone, and "me avisa daqui a 15 minutos" was then answered "I cannot" instead of being done.
- **The answers.** With the 4B an alarm "a las 9" is now prepared in two of three (the hour set; before, nothing
  told it which order "a las 9" belonged to), a folder is opened in one of three, a note and a search are written.
  The 1.7B does as before: the alarm at a time is still beyond it ("The evaluation").
- **Time.** Not comparable between the columns and said so: "before" ran with 10 threads per model, both models at
  once, on a machine other work was loading; "after" ran with 4 threads, one model at a time, on a quiet machine (the
  maintainer's limit of 2026-12-05). Median time of an order, before → after: 1.7B 39 → 26 s, 26 → 30 s, 29 → 36 s,
  30 → 31 s and 21 → 43 s for the five sets in the order above; 4B 54 → 62 s, 41 → 56 s, 55 → 67 s, 44 → 58 s and
  33 → 90 s. An order that ends with a question takes the loop's two looks and one answer of the model.
- One run per cell, one machine, a model that is not deterministic.

### Alma is lord-server's own client

No program is Alma. Alma is a client inside lord-server with no bus connection, under the reserved id `alma`, which
no bus name can be: `Hello` with it is refused, and no connection is ever of the kind `alma`, with the token or on the
QA desktop either (a program that calls itself "Alma" is `other`). The client exists only while all of these hold
(`server/src/hands/hands.c`, "Alma"):

- Hands is on and not held;
- the grant's "Let Alma use this computer" is on;
- an order is being served that **started from the person's own input**: `lord.hands.almaAsk` with a new order is
  refused under an agent's input and unless the person's real click or key came last, within the last 5 seconds.

Its level is the lower of the person's ceiling for Alma and `approve`, fixed in C. With no model job running, no step
queued or running and no card waiting for 3 seconds, the order is over and the client leaves (the banner goes).

**The three natives** (`lord.hands`, the desktop's own JavaScript context only: in no community theme's `lord` and no
isolated app's; all three in `hands_native_guard`, refused when an agent's input set the run off):

| Native | What it does |
|---|---|
| `almaAsk(model, order, turns, context)` | one question to the model for the person's order (the job above); a new order starts the client, the same order goes on, at most 40 questions. `context` (2026-12-04) is the job's: `{ lang, apps, guide, examples, fresh }`, each value a plain string (or a boolean) checked in C; anything else refuses the ask |
| `almaStep(tool, args, why, order)` | one step: one of the eight tool words, every argument checked again in C against the same closed shapes, queued and run by lord-server as the call `handsbus.c` makes for that method, as the client `alma`. `order` (2026-12-04), **given only with a look**, opens the order with that look (`hands_alma_begin`: the same conditions as `almaAsk`'s, the person's own fresh click or key, and no question counted), so the loop can look before it asks the model anything; with an act it is refused |
| `almaApprove(card, yes)` | the person's press on a card: yes marks it once, no drops it |

A step goes through `hands_call` like a call that came over the bus: the same gate, level, exclusions, rate limits,
the person's-input-wins rule, the approval prompt and the audit trail. **One step at a time**: a step is queued and run
from lord-server's own loop (never inside the JavaScript call that asked for it), and another asked meanwhile is
refused (`busy`). At most 12 steps for one order, counted in C too. No other native reaches Hands' gate.

### Asked first, enforced by lord-server

A `write` step never runs because JavaScript said so.

1. The first `almaStep` for it **only looks**: the target goes through the gates exactly as the call would (a ref
   resolved, the place checked, the window that has the keys found) and nothing is delivered. What Hands would refuse
   anyway (a password field, a person-only place, a final control, a covered ref, a place outside the allowlist) is
   refused there with its word, and nobody is asked. Otherwise what lord-server read becomes **the card**
   (`status().alma.card`: the window's id, app and title, the control's role and name, the ref, the text or value, the
   app to open) and the step is answered refused, `approval`. The panel draws the card from that status, never from the
   model's description; the model's own words appear only as its stated reason, labelled as such.
2. The person's press on **Approve** is `almaApprove(card, true)`, made in that press's handler. lord-server takes it
   only when the person's own click or key came last, just now (never an agent's input, never a callback after one).
   It marks the card, once.
3. The next `almaStep` with **the same tool, the same arguments and the same reason**, for the same order and under
   the same grant, within 10 seconds, consumes the mark and runs. Any other step drops the mark (it is refused as
   `approval` and asks again). While it runs, the gates compare where the action lands with the card: another window, or
   another role or name under the same ref, is refused as `approval` and nothing is pressed.
4. Hands' own approval prompt still follows for what is `danger` at `approve` (text going to a terminal): a second
   question, in the system band, as for any agent. What `approve` never asks about (a click on a terminal's menus, a
   value set there) gets no card either: refused as `policy`.

A card waits 2 minutes; then it is a no. A mark that is not used, a change of the grant (its generation), a new order,
Stop, a lock: the card and the mark are gone. A mark is never used twice.

### The trail

Everything is recorded under the agent `alma` ("The audit trail"): a `connect` record when an order starts (`what`
`order`, with the order's length; **its text only while "Record what agents type" is on**), each look, each asking of a
write step (refused, `approval`, with the real target and the model's reason as `why`), the person's no (`approval`
`no`) or the card running out (`timeout`), and the step that ran (`approval` `yes`). What was typed follows the same
switch as for any agent. Since 2026-12-04 an order that the model ended with a question leaves one more record of
Alma's: `connect`, `what` `asked`, `detail` `order=<n>` (the number of its `order` record), and nothing of the
question ("An order that lacks a detail").

### Limits, said plainly

- **A small model stays a small model.** Measured ("The evaluation"): Qwen3 1.7B carries out short orders that name
  what they want, with the loop doing the looking and the stopping for it. It does not reason about an order that says
  too little ("open it", "fix it"), it tends to try something when nothing on the computer does what was asked, and its
  reasons are the examples' sentence more often than its own. Orders of several acts in a row, an order in another
  language than the desktop's for an app with no declared skill, and anything behind a control the order does not name
  are outside what was measured or known not to work. The next size up (Qwen3 4B, the one recommended for acting) does
  three things in a row and most of the held-out orders, at about 44 s an order instead of 13 s and 4.2 GB of memory
  instead of 2.3 GB; it was measured once, on a busy machine, and still does not ask for the time of an alarm and does
  not always say no to "take a photo".
- **The evaluation is one machine, two models, four fixed sets of orders (28, 24, 39 and 3), a few runs (one for the
  larger model).** It says what changed and by how much on those
  orders; it is not a benchmark of everything a person may ask.
- **What goes with a job beyond the order is the shell's.** The apps' names, the notes of the apps' skills and the
  examples' sentences come from LordOS's own signed code and its locale files (only system apps' skills are read);
  lord-server checks their form (clean lines, ids of the closed alphabet, no character that could end an example's
  string) and cannot check their truth, as with the order's text. A package's name reaches the model as one line of a
  list ("id = name"); it can at most make the model propose a step.
- **The shell is trusted to carry the order.** lord-server checks that an order starts right after the person's own
  click or key and never under an agent's input; it cannot check that the text is what they typed. That is the same
  trust every person-only native places in LordOS's own signed code. A community theme and an isolated app have no
  `lord.hands`.
- **A look is not asked.** What Alma reads (the same trees any agent at its level reads) goes to the local model
  without a card. A hostile page or mail can therefore talk to the model; it can make it propose a step, and the
  person then sees that step's real target on the card. It cannot make a step run.
- **Approving is a judgment.** The card shows the control's name as its app gives it. A button that lies about what
  it does is as misleading to the person as it would be if they pressed it themselves.
- **Text typed with `type` goes to whatever has the keys**, as for any agent; the card says which window that is and
  the gates refuse it if another one has them when it runs.
- **Human mode.** On a live desktop Alma's cursor glides like any agent's, and the person's own input stops an action
  in progress. An approved step waits up to 2.5 seconds for the person's hand to leave the mouse before it starts.

### Tests

`build/hands-test` `alma_client()`: the closed shapes; off, the switch, an order without the person's fresh press or
after an agent's input; the client's record and its place in the status; the reserved id; a look; one step at a time;
a write step refused without the mark; the card's fields; a press that is not the person's; the mark single-use, bound
to the tool and its arguments, to the control the card showed, to its time and to the grant; Skip's record; a terminal
(the card, then Hands' own prompt); the step bound; `readonly`; person-only places; the order's end; Stop, a lock, the
switch and the panic key; held after Stop; no connection is `alma`; the order opened by the loop's first look
(`hands_alma_begin`: the person's fresh press, no question counted). `grant_format_step()`: a version 1 grant file
still works and reads as off for Alma, its stored ceiling kept; the switch confirmed and written as version 3.
`build/llm-engine-test` `agent_pure()` (the fixed text, the context and what it may not be, the schema per job, the
tail after a look, an act, a refusal and a dropped step) and one job through the fake engine.
`tests/alma_hands_model_test.mjs`: the reader, the loop, the native path's pure parts and `askEnd` (each refusal and
each job error to its own end); since 2026-12-04 the short views (the Terminal of that day: no menu bar; Settings'
switches named by their rows), the apps and the hint, each guard, the order of 2026-12-04 replayed with a model that
walks the tree (nothing is pressed), a question, the rows' labels, this file's copy of the fixed text against `agent.c`, the
examples' sentences in every language, and the apps' declared skills in every language. `tests/hands_e2e.py` 19: the
real native path on the private desktop, with the person played by the test hooks (real keys and clicks) and a made-up
model (`build/lord-server-test` only: `LORD_TEST_AGENT_MODEL`; the installed lord-server has no such code): the loop's
own looks, the context and the schema in the request, the hint on its card, a Skip, the guards, the bounds.
`tests/alma_eval.mjs` (by hand; "The evaluation") is the only one with a real model.
Since 2026-12-04, for "An order that lacks a detail": `build/llm-engine-test` (the second shape of `done` in the
schema and the text, only with a note and before a click, a text or a value; the tail's check; `llm_agent_asks`:
what it takes and the fourteen things it does not), `build/hands-test` (`hands_alma_asked`: one record, once, never
after a click of the order ran, never with no order), `tests/alma_hands_model_test.mjs` (the reader, the `asked` end
and the two that are not, `answerOrder`, the prior line, `saidInOrder`, the `no-question` drop, a skill's `needs`,
the example's question in every language), `tests/hands_banner_scene.mjs` (the panel: the question, Reply and New
order, a second question said as missing) and `tests/hands_e2e.py` 19 (the made-up model asks: no card, the `asked`
record with nothing of the question, the answer typed with no click on the field and served as the whole order, the
question fenced beside the first look, no `asked` after a click).
`LORD_HANDS_QA_ALMA=1`, read only with `--hands-qa`, lets Alma in on the QA desktop, where the panel is open from the
start.

## Code

| Where | What |
|---|---|
| `server/src/hands/hands.c` | state and policy: clients, the gate, rate limits, the calls, the log's words, human mode's actions over frames |
| `server/src/hands/handsev.c` | the events' ring and alphabets (`handsev_emit`, `handsev_since_for`) |
| `sdk/handseventsmodel.js` | the desktop's events from two looks |
| `server/src/hands/handsaudit.c`, `hands.c` (`HandsRec`, `hands_rec_json`, `hands_why`) | the audit trail: its store (streams, rotation, settings, pages), and what a record holds |
| `sdk/almahandsmodel.js` | Alma as a client, its pure part: the closed tools, the strict reader of the model's answer, the bounded loop, the card's fields ("Alma as a client") |
| `sdk/almahands.js`, `sdk/almapanel.jsx` | Alma's side in the shell: the natives called from one interval started in the person's press; the panel and its card |
| `server/src/hands/hands.c` ("Alma", at its end), `ui/js_hands.c` (`almaAsk`, `almaStep`, `almaApprove`), `llm/agent.c`, `llm/engine.c` (`llm_submit_agent`) | Alma as lord-server's own client: when it exists, its queued step, the card and its mark; the natives; the model job |
| `sdk/handsauditmodel.js`, `apps/logs/hands.jsx`, `apps/logs/list.jsx` | the trail as the person reads it: records checked, filters, sort, export; Logs → "Alma - Hands" |
| `sdk/handslogmodel.js`, `server/src/hands/handslog.c` | the old `actions.log` (no longer written): its lines, still readable |
| `server/src/hands/handsmotion.c`, `handscur.c` | human mode's motion (Fitts's law, the curve, typing's pace); the agent's cursor on the screen |
| `server/src/ui/handsbus.c` | `org.lordos.Hands1`: the uid, the pidfd, the arguments |
| `server/src/main.c` | the host: where a point or a key lands, the injection, screenshots, the panic key, `--hands-qa` |
| `server/src/hands/handsmark.c`, `handsimg.c` | what a screenshot hides (fail closed); fitting and PNG |
| `server/src/ui/js_hands.c` | `lord.hands` (desktop context only: never a community theme's or an isolated app's) |
| `sdk/handsmodel.js`, `sdk/hands.jsx` | the reader and refs (the lent window, `{final}`, `reachUp`); the shell's answers (`grant`), the prompt, the banner (its Your turn card, the marker, the lent window's line), the agent's cursor |
| `sdk/handsappmodel.js`, `runtime/app-host.js` (`__lordHandsApp`), `server/src/app/appclient.c` (`hands_ask`), `sec/brokersrv.c` (`brokersrv_hands_ask`), `wl/wl.c` (`wl_hands_app_ask`) | an isolated system app's own tree: the app's answers, the session's checks, the question and its wait |
| `sdk/handsdeny.js` | the person-only surfaces, and those the person may lend |
| `server/src/hands/handsapp.c`, `sec/brokersrv.c` (`BOP_HANDS_EVENT`), `ui/js_broker.c` (`lord.broker.handsEvent`), `ui/js_hands.c` (`lord.hands.appEvent`), `sdk/handsevent.js`, `apps/mail/handsevents.js` | app events: the closed vocabulary and its checks; the two ways in; the SDK's sender; Mail's events |
| `sdk/components.jsx`, `sdk/controls.jsx`, `sdk/contextmenu.jsx` | `final` on the controls (`finalOf`, `handsFinal`) |
| `apps/settings/HandsPage.jsx`, `handspagemodel.js`, `handsnav.js` | Settings → AI → Hands: its pages and what its rows in the menu say; which page a link opens ("Its settings") |
| `server/src/cli/lordosmcp.c`, `server/src/hands/mcp.c` | lordos-mcp |

## Tests

The audit trail: `build/handsaudit-test` (`make test`, ASan and UBSan; the store in a folder of `/tmp`: the line's head,
0600, control bytes in a body, a body too long, the looks' buffer and what a crash loses, a torn last line, reads never
pushing actions out, the day's floor and the hard cap, age, the settings file in any other form read as the defaults, a
planted link, clearing and the control stream, pages by time and by `seq`), `tests/hands_test.c` `audit_trail()` (the
record's body with hostile names, titles and reasons; a session's records: a look, a click, typed text with the switch
off and on, a password field, a `'never'` place, `why` taken, cleaned, cut, used once and never deciding; 300 looks and
500 refusals at the door; the natives in `hands_native_guard`), `tests/hands_audit_model_test.mjs` (records checked
line by line, the old log's lines, every filter, facets, sort, 100,000 records, the time range, JSON Lines and CSV with
no formula in a cell), `tests/app_scene_headless.sh logs_hands_scene` (Logs → "Alma - Hands" over 6000 made-up records
in the real store: loaded, drawn only in sight, searched, a refusal's detail, typed text; the view, its sidebar row and
Export's sheet marked `'never'`)
and scenario 16 of `tests/hands_e2e.py` (the records of a refused click, of typing into a terminal, of an approval
unanswered and answered; looks in their own stream; `why` in one record only).

Events: `tests/hands_test.c` `events()` (the ring: the alphabets' refusals, numbering, `after`, `max` and `more`, the
wrap and `missed`, a reader behind given the newest with the true count, the same event again as one place with `n`,
one source held to its share, off emptying it, 20000 random events leaving clean JSON; Hands' own producers; the call before Hello,
before the answer, at `readonly`, under an allowlist, after Stop; the log's lines for on, off, Stop and a ceiling; the bus
method's arguments), `tests/hands_events_model_test.mjs` (the shell's diff: every kind, a person-only window, an id that
is no id, a storm cut), `tests/hands_log_model_test.mjs` (the log's rows and filter) and scenario 17 of
`tests/hands_e2e.py` (a window opened, focused and closed and a dialog opened and closed, learnt from events; a wait
that ends at the person's click and one that ends at its limit; no title in any event; `readonly`; the log).

Editors and names (QA ws226): `tests/hands_editors_scene.mjs` (Notes' editor, the Text Editor inside its app, Mail's
Markdown and rich editors: role, name, value cut to 200, rows under it, `set_value` through the edit path with one Undo,
the document marked changed, the refusals), `tests/hands_app_names_scene.mjs` (26 apps mounted over a stub, no control
without a name; Notes' colours, the Clock's "Remove <city>", Files' rows), `tests/hands_model_test.mjs` (`handsLines`,
role `none`, `handDialogs` and the events it makes) and scenarios 22 and 23 of `tests/hands_e2e.py` (the Text Editor:
`set_value`, the sheet's `dialog-opened` / `dialog-closed`, the refusal over the sheet, Undo; Notes: the text area,
the six colours, Read mode; Files: rows, "Expand", the slider, a column's resizer; then every app an agent may open,
none with a nameless control).

App events: `build/handsapp-test` (the table: every app's kinds, what is refused, no word for a person-only page or
app, `by`, the rate), `tests/mail_hands_events_test.mjs` and `tests/app_hands_events_test.mjs` (what each app's
JavaScript can make: no content, all of it taken by lord-server's table) and scenario 18 of `tests/hands_e2e.py`
(Notes, Settings, the Terminal, Calendar and Contacts on the private desktop).

Alma as a client: `build/hands-test` `alma_client()` and `grant_format_step()`, `build/llm-engine-test`,
`tests/alma_hands_model_test.mjs` and scenario 19 of `tests/hands_e2e.py` ("Alma as a client", Tests).

Levels: `tests/hands_test.c` `levels()` (the risk table, the level × risk matrix, lower-only, the approval's wait, no,
yes and Stop, the exclusions at `full`, the refusal kinds, the old log's redaction and rotation, the tools a level is
offered), `tests/hands_model_test.mjs` and `hands_deny_test.mjs` (what `full` reads and what stays `'never'`), and
scenario 16 of `tests/hands_e2e.py` (readonly, safe, approve with nobody answering and with the person's Allow once,
full on a person-only Settings page, the Passwords app, Hands' own page and a permission prompt, the log's lines).

The camera and the microphone: `tests/hands_deny_test.mjs` (the three apps are `'never'`, every app whose manifest asks
for the camera is one of them, the natives on the closed list, Studio's panels, "Only these apps"), `build/hands-test`
`native_guard()` (the capture natives refused, ending them never), `build/broker-restrict-test` (an isolated app's
camera, photo, video and microphone refused to an agent's input, allowed to the person's, closing never refused),
`build/capgate-test` and scenario 21 of `tests/hands_e2e.py` (at `safe`, `approve` and `full`: `open_app` refused as
`person-only` for the three, no lending, the person's own click opens the Camera, nothing of it read, black in the
screenshot, a click where the shutter is and Space refused; the agent's R refused in the Voice Recorder and the
person's own R raising the microphone prompt; no capture device held on the QA desktop).

- `build/handsapp-test` (`make test`, ASan and UBSan): app events: Hands off, a wrong app or side, an unknown kind, a
  detail that looks like content, the message's shape, the rate limit; `build/broker-restrict-test`: the verb (not a
  system app, no vocabulary, `off`, the source, a flood); `tests/hands_event_model_test.mjs` (the SDK's sender) and
  `tests/mail_hands_events_test.mjs` (Mail's events, against lord-server's table).
- `build/hands-test` (`make test`, ASan and UBSan): the pure checks, the policy against a fake host (the prompt per
  connection, Stop, the panic key, the person's input, the system layer, a covered ref, set-value's gate, keys into a
  password field or a denied focused node, allowlisted screenshots, a window's sheets, a region clipped to the desktop),
  human mode (Fitts's law, the curve, typing's pace and budget, a scroll's steps; a click pending until the cursor
  arrives with nothing injected during the glide, the person's input stopping it, a target protected meanwhile refused on
  arrival, a drag's button released when interrupted, typing stopped when the focus moves to a password field, one
  action at a time, SetMode, the QA default, Stop hiding the cursor, a handoff only dimming it and Done bringing it back
  where it was), a fuzz of every method's arguments, the bus's uid
  check on a private `dbus-daemon`, the pidfd, the screenshot's marks (black, not `protect`; forty denied rows; failing
  closed), lordos-mcp's pure parts, the catalog-wallpaper admin allowlist (the allowed actions with valid arguments;
  a person's own picture, other actions, a name with a prefix or a suffix, extra spaces, paths, URLs, a NUL refused) and
  its log line.
- An isolated app's tree: `build/hands-test` (the reply's shape, hostile and oversized replies, a fuzz; a ref resolved
  by the app each time; `stale-ref`, `obscured`, `password`, `final-action`, no answer, junk answers and boxes, nothing
  pressed in each; `set_value` by the app; the answers escaped into the shell's arguments), `tests/hands_app_model_test.mjs`
  (what never leaves the app, what the session drops or cuts from a lying app, limits, a fuzz of 4,000 answers) and
  `tests/hands_e2e.py` scenario 15 (Mail isolated: read, find, `set_value`, a click by ref, a replaced control's ref,
  the Add Account sheet absent from the tree and what it covers refused).
- `build/hands-test` also covers passing the turn: the hints' and reasons' words, the message cleaned and cut on a
  character, what counts as the end per hint, `Handoff`'s arguments (two lines, a bidi control, 241 bytes, a bad
  window, hint or timeout refused), every call of every client refused as the person's turn (nothing injected, not even
  Status), one turn and one waiting call, changes while it settles moving the baseline, the poll's "waiting",
  detection on two looks (title, closed, surface), Done (the yield cleared), the timeout, an end between two calls, a
  missing window, the allowlist, Stop answering stopped, the agent leaving, `hands.resume` on the refused list, and
  lordos-mcp's sentences.
- `build/hands-test` also covers the lent window and Handoff2: the steps cleaned (6 lines, cut, empty dropped), the lent
  window's keys, the picture's ring, the new words, `hands.grant`/`hands.renew` refused and `hands.revoke` not,
  `Handoff2`'s arguments (bad flags, ref, half a point, 7 lines, a bidi control refused) and its fuzz, the marker and
  the picture in the status, a turn that didn't ask can't lend, an unlendable window stays closed, the person's tap
  answering granted, its agent's calls marked and another agent's not, a final control refused for a click, a double
  and a right click, a bare point, `set_value` and a key, hover and scroll allowed, typing allowed and a line break,
  Enter and Ctrl+S refused, a lent dialog's Space refused and Escape allowed, Enter outside it as always, +15 min, Take
  back, the time running out, another page, the window closing, Stop, the agent leaving, and a lent page unmarked in a
  screenshot while its destructive confirmation stays black; (0.8.9.6.3, F4) the agent's own `key` chord, `type` text
  and human-mode typing switching the lent page stopped at the switch with `grant-ended` and the grant ended, a page
  change during a click's glide pressing nothing, the shell's ops and the status naming the lent surfaces, and
  `webapps.setPermission`/`setUserAgent` refused.
- `build/hands-test` also covers (0.8.9.6.3) the marked press: a press beside the marker's box changing nothing, one in
  it marking the turn pressed without ending it, Done's answer and lordos-mcp's sentence saying so, a press inside a
  shell call made for the agent never counting; the banner's eye: the person's press hiding the cursor, the status
  saying hidden, the agent's next action showing it again, `hands.hideCursor` refused to the agent's input and inside its
  delivered input; no window named: a title changing never ending the turn; `app`: only with grant, never with a marker
  or a window, an app never lent not found, a Settings page by its name, the window in front never lent for it, another
  window or another page refused, the window opened for it lent; `Handoff3`'s parsing.
- `tests/hands_banner_scene.mjs` (Flow, Classic and Workspaces, `tests/workspaces_test.mjs`; 54 checks each): the
  banner's states over the real shell with a made-up `lord.hands`: the whole bar, Stop's hint, the pill on every
  display (small, `handsDeny`, its own Stop), a pointer on it, a click, the fold, whole again when idle ends, never
  folded during the person's turn, a lent window or an approval, an older lord-server; Stop from the pill, the paused
  notice, hiding it, the small pill, a new stop, Resume refused and Resume; Hands off is not paused; Alma's panel
  paused (no order taken, the model never asked, the text kept), Resume from the panel, and each failure's own
  sentence. `tests/hands_banner_headless_scene` (`tests/app_scene_headless.sh`, any style, dark or light, any
  language): the same states as screenshots of the real desktop, with the notice first on Settings → AI → Hands → Settings.
  `build/hands-test`: Resume on record, the stopped connection back with its token and one without it asking again,
  `idle` in the status, the shell told before the call, `Status` waking nothing. `tests/hands_e2e.py` 3: after 20
  silent seconds the banner on the display is the pill with its Stop, and whole again at the next call.
- `tests/hands_turn_scene.mjs` (Flow and Classic, `tests/workspaces_test.mjs`): the pill while the agent works, the Your
  turn card when the turn is the person's (with the pill staying, waiting, with Stop), every node of it `handsDeny`, the agent's message cut under the line that
  says whose words they are, a chime once, Done calling `lord.hands.resume` and Stop `lord.hands.stop`, the pill again
  after, and a turn of no granted client never shown; one card on the marked control's display and never over the
  marker, numbered steps, the ring taking no clicks, the picture, the lend button calling `lord.hands.grant`, the lent
  window's line with +15 min and Take back, a dragged card staying where the person put it; (0.8.9.6.3) the marked
  press moving the ring to Done and the card's line changing, the turn still the person's; the window in front never
  named for a lend; an app's button opening it and lending exactly that window; the eye in the pill (hide, crossed out
  while hidden, gone with no cursor); a card dragged across three displays and clamped there, a new turn back on the
  marker's display.
- `tests/hands_model_test.mjs`: refs stay stable, password values and the system band never appear, `handsDeny` nodes
  are left out, a person-only page read only when lent (never its password's value or a `handsDeny` true inside it, never
  another person-only window), `{final}`, `reachUp`, the allowlisted blackout per layer, the prompt claims nothing is verified;
  (0.8.9.6.3) a lent window's other page (a key that isn't the grant's) neither read, found nor reached.
- `tests/hands_final_keys_scene.mjs` (0.8.9.6.3, `tests/focus_scene_test.mjs`): in a lent person-only page, the final
  `Segmented`'s tablist and the final Settings `PopUp`'s button carry the mark; the agent's Tab, arrows, Home, End and
  Space change the plain `Segmented` but never the final one, pop-up, `Dropdown` or menu item; its keys on a final
  `Segmented` the person focused are swallowed; a final pop-up, `Dropdown` or menu the person opened with the pointer
  never chooses from the agent's keys, a plain menu item does; the person's own keys still work.
- `tests/hands_e2e.py` (run by `make test` when the themes are built): `lordos-mcp --headless` with the test hooks:
  Notes' File → Import… of a fixture file (the note exists; a GIF recorded, returned and saved only under a bare name in
  `~/Pictures/LordOS QA` of a temporary HOME); a click and a key aimed at a permission
  prompt refused and the prompt black in screenshots; the banner on the display and the person's Stop ending the agent;
  Enter and a click on a community theme's trust dialog refused, the theme left untrusted; Monitor's Network tab
  captured as a window (it used to fail) and as the display with its firewall switches black in both; a window dragged
  off the screen's edge, its screenshot and a zoom at the edge; a wallpaper's sheet in Settings' window screenshot and a
  zoom over it; the agent's cursor on the display while it glides and where it clicks, never in the agent's screenshot,
  the click landing after the glide, the person's pointer not moving (`where`, a test hook), the cursor still drawn
  where it acted 6 s after its last action and gone after the person's Stop; a screenshot and a zoom
  saved with `save` (full resolution, the firewall switches black in the file too, never over an existing file, never
  a path); the agent clicking a theme switch (Settings → Appearance → Classic → Apply) and its cursor on the display
  again on its next action; passing the turn: the amber card on the display, the person's click on *Done, continue*
  ending it as done and the agent going on at once, a turn nobody answers ending at its timeout, a message of seven steps
  refused; lending Settings → Network: the card's *Let Claude prepare this window*, the person's click answering
  granted, the page read, a `{final}` control refused, the pill's Take back hiding it again; the marker over Files' open
  context menu, the card off it, and the person's click on the marked *Move to Trash* working (the menu stayed open),
  the ring leaving the item for Done and the answer saying the marked control was pressed; (0.8.9.6.3) the pill staying
  during the turn above the card; `open_app` on Backups refused, then handoff with `app` and the person's click opening
  and lending it; the banner's eye hiding the idle cursor and the agent's next action showing it again.
  `HANDS_E2E_ONLY=mark_menu,cursor_eye` runs only those; `HANDS_E2E_DUMPDIR` keeps the display's pictures of a few
  steps.
