# Screen-sharing API

The public door a third-party app uses to share the session: encoded frames, Opus, input and the clipboard, with the person's
consent. It's stage 1 of [GO-LINK.md](GO-LINK.md), general, and knows nothing about go-link. It isn't remote desktop on port 5673
([REMOTE.md](REMOTE.md)): it has its own socket, client table and parser, and shares only the composed frame, the session's encoder and
the media and input formats. Code: `server/src/remote/share.c`, `sharewire.c` (format and limits), `sharegrant.c` and `sgrant_admin.c`
(grants), `server/src/ui/js_share.c`, `sdk/share.js`.

Linux apps (a browser's video call, a recorder) use neither door: they ask through LordOS's own ScreenCast portal (0.8.8.8,
[WAYLAND.md](WAYLAND.md), "Sharing a screen or a window"), where the person picks a screen or a window every time and the frames go
to a PipeWire stream. It shows in the same indicator, a row per session with the same Stop, and its frames also wait for the indicator
to be on screen. A lock or a user switch ends it, as it ends a share here.

## Who may connect

`$XDG_RUNTIME_DIR/lordos/share.sock`, 0600, created only by a user session. **The login screen's `lord-server` doesn't create it.**
The app's id comes from the peer's root-owned scope, read through `SO_PEERPIDFD` so a dead pid can't be reused, and is read again at
each start. A process in no app scope gets `no_identity` and is closed: Terminal programs, `systemd-run --user`, anything the launcher
didn't start. A kernel without `SO_PEERPIDFD` gets the same answer. A package's id is never taken from a socket: its process can't make one, and a Linux app
whose scope reads `lpk-<x>` gets `no_identity`. A packaged app's companion doesn't use the socket: lord-server connects it at start and hands it fd 4, tied to `lpk:<id>`, only if
the manifest declares `screen-share`; asking for input or the clipboard without `remote-input` in the manifest gets `denied` ([PACKAGED-APPS.md](PACKAGED-APPS.md)).

## Messages

Framing is `proto.h`'s: u32 length, u8 type, data. Nothing is lenient: a wrong length, a value out of range or an unknown type ends the
connection, and so does any seat message (`RP_DISPLAY`, `RP_KEYRING`…).

| Client → system | Data |
|---|---|
| `SHARE_START` 50 | u8 flags (1 video, 2 audio, 4 input, 8 clipboard; video is required), u8 codec (1 H.264, 2 VP8), u16 Hz (24–240), u32 kbit/s (300–20000) |
| `SHARE_QUERY` 51 | none: answers `SHARE_STATE`, prompts nobody |
| `SHARE_STOP` 52, `SHARE_LOCK` 54 | none |
| `SHARE_AWAKE` 53, `SHARE_HEAR` 56 | u8 on. `RP_AFRAME` is dropped until `SHARE_HEAR` 1 |
| `SHARE_TEXT` 55 | UTF-8, 1 KB at most: typed through the active layout where it can be, otherwise (0.8.8.9) committed as an input method's text (see "Input") |
| `SHARE_DISPLAY` 57 (0.8.8.9) | u32 id of `SHARE_DISPLAYS`, `0xffffffff` all of them in one picture, 0 the default (see "Displays") |
| `RP_KEYFRAME`, `RP_RATE`, `RP_RESIZE`, `RP_PTR`, `RP_BTN`, `RP_WHEEL`, `RP_SCROLL`, `RP_KEY`, `RP_SETCLIP` | as in `proto.h`, checked exactly |

| System → client | Data |
|---|---|
| `SHARE_STATE` 60 | u8 why a start would be refused (0 it wouldn't), u8 granted, u8 codecs, u8 0, u16 w, h, hz |
| `SHARE_REFUSED` 61, `SHARE_END` 62 | u8 reason |
| `SHARE_DISPLAYS` 63 (0.8.8.9) | u32 id shown, u8 n, then n × { u32 id, i32 x, i32 y, u16 w, u16 h (logical), u16 pw, u16 ph (the picture's pixels), u8 flags (1 main, 2 all), u8 name length, name } |
| `RP_SIZE`, `RP_VFRAME`, `RP_AFRAME`, `RP_CURSOR`, `RP_SHAPE`, `RP_CLIP`, `RP_VINFO` | as in `proto.h` |

Reasons: 1 `no_identity`, 2 `denied`, 3 `no_person`, 4 `no_indicator`, 5 `busy`, 6 `locked`, 7 `away`, 8 `remote_desktop`, 9 `restricted`,
10 `revoked`, 11 `stopped`, 12 `bad_request`, 13 `ended_by_app`.

## Consent

Two permissions, `screen-share` and `remote-input`, in `/var/lib/lordos/share/<uid>.json`: root's, 0640, group the user's. The closed
actions `share-grant <id> <perm> allow|deny|ask [exe]` and `share-forget <id>` write it, for the session user only; they are reachable only
from `lord-server`, and `lord.admin` exists only in the shell's context. `lord-server` reads the file and accepts it only if root owns it and
neither group nor others can write it. A damaged file grants nothing.

The same file keeps a third one, `screen-whole`, that isn't this API's: a Linux program or a Flatpak app that may see the whole screen without
the chooser (docs/LINUX-APP-PERMISSIONS.md 3.3). `lord.admin.request` refuses it; only `lord.perms.set` asks root for it.

A Linux app's grant is tied to its program: another path asks again. A path may hold letters, digits and `/._-+@~`, with no `..`; a program
elsewhere can't hold a grant. Every string in the file and in the events to the shell goes through `json_quote`.

With no decision the system draws the prompt, in the `system` layer. If no one can answer, the answer is `no_person`, never a default. The
prompt only records a decision: the share goes on from what the root-owned file says. Revoking is read within a second, without the shell.
`FW_R_NO_SCREEN` refuses without a prompt.

## Displays (0.8.8.9)

A share starts on the display Settings → Displays → "Screenshots and sharing" names: the main display (the default), or all of them
in one picture at 100 %. Nobody is asked which: the app's permission and the visitor's acceptance are the only questions.

While a share runs, `SHARE_DISPLAYS` tells its holder which displays there are and which one the picture is of. It comes when the
share starts, after every `SHARE_DISPLAY`, and when a display is plugged, unplugged or moved. An id is the display's connector, stable
while it stays plugged; a session with no monitor has one display, id 1. With more than one display the list ends with
`0xffffffff`, all of them. Names are the monitor's, valid UTF-8 without control characters, 64 bytes at most.

`SHARE_DISPLAY` moves the picture to another display, or back to the default with 0. The encoder is fed that display's frame
(`feed_out` in `server/src/main.c`), the whole of it is painted again and the next frame sent is a keyframe. Pointer positions
(`RP_PTR`) are always in the shown picture's pixels, mapped back through that display's view, so a click lands where it was
aimed on any display, at any scale. An id that isn't in the list changes nothing; a display that leaves while it's shown sends
the picture back to the default. Either way the answer is the list. Showing another display needs nothing beyond `screen-share`:
the indicator is on every display. A recording made while a share runs follows the share's display. A client that never reads
the list sees nothing new, and a client must not send `SHARE_DISPLAY` to a system that never sent it a list: an older system ends
the connection over a type it doesn't know.

## The indicator

The capture indicator by the clock (since 0.8.9.5, `sdk/capturestatus.jsx`; before it, a red pill per share): a green pill in every theme's
bar whose panel has a row per app with its name and **Stop sharing** ([PRIVACY.md](PRIVACY.md), "What is captured now"). It can't
be hidden; while a window is full screen a copy of the pill stays in the corner of each display, in the `notification` layer. No
frame leaves until the shell says it's on screen, and with no answer in 2 s the share ends with `no_indicator`. It ends the same way
if every indicator goes or the theme changes.
⌃⌥⇧Esc ends a share in C, on the physical keyboard only ([SHORTCUTS.md](SHORTCUTS.md)).

## The lock

The session goes on drawing behind the lock, so nothing outside can be relied on to stop it. `share.c` keeps its own state, set
synchronously in the call that changes it, before another frame is composed:

| Event | Where | Result |
|---|---|---|
| Lock | `mirror_session` | `SHARE_END {locked}` |
| A text console is asked for (Ctrl+Alt+Fn) | `mirror_session` | `SHARE_END {locked}` for a running share; the state isn't set, because the console may not come (Ctrl+Alt+F1 is the desktop itself). If it does, the monitor leaves |
| Switch user | `mirror_session` | `SHARE_END {away}` |
| The monitor leaves (`RP_UNDISPLAY`) | `mirror.c` | `away`, or stays `locked` |
| `lord-sessiond`'s seat connection ends | `mirror.c` | `away`, or stays `locked` |
| The monitor is lent (`RP_DISPLAY`) | `mirror.c` | clears: lord-sessiond lends it only after sign-in |

While the state is set: what is queued for the client is thrown away except the rest of a message already on its way, the encoder stops, no
frame, sound, cursor or clipboard goes, input is dropped, and every `SHARE_START` is refused with that reason. Held keys and buttons are
released. A session locked with no monitor stays locked until one is lent.

## One door at a time

Per session, decided on the main loop. A 5673 viewer is a root connection on `remote.sock` that said `RP_HELLO`. With one connected,
`SHARE_START` gets `remote_desktop`. With a share running, `RP_HELLO` gets `RP_BUSY {app}`: that connection receives nothing else and what it
sends is ignored, the bridge sends `{"t":"bye","busy":…}`, and the page says so in English, Spanish or Portuguese and tries again every 30 s.
The sign-in stays valid. Neither door can end the other. With no share, these paths are as they were.

## Input

Through the same functions as 5673, with this door's own rules. Dropped: anything with no running share or no `remote-input`; anything while the
`overlay`, `modal` or `system` layers show something (read from the node tree in C, not from JavaScript); presses, clicks and wheels aimed at
a protected window or at a window of the app holding the share, since those are where a person accepts, sets a password or changes what the visitor may do. A release always goes, so nothing stays held. So a visitor who opens the search can't type in it or close it: the person
at the computer has to. Limits: 1,000 pointer events and 200 keys a second.

`SHARE_TEXT` is for what a visitor's input method finishes (an accent, ñ, Japanese), which has no key on their side. Each
character a key of the active layout types goes as that key; a Latin letter with a mark that the layout has as a dead key (á on
Spanish, ü on German) goes as the dead key and then the letter, and the layout's own compose makes it; anything else goes as an
input method's finished text to the field that has the keyboard (`js_commit_text`, `server/src/ui/js.c`). A Linux app's field with
text input on gets the whole text as one commit, because keys and commits mixed don't keep their order there. An app without text
input (X11, a terminal) gets only what keys type. The checks above run first, and nothing goes while the authentication prompt
takes only this computer's keys.

## Fullscreen

A fullscreen Wayland or X11 surface is drawn over every layer, the indicator's too, on the CPU path and the GPU path. So while an app holds a share there is none: a surface asking for it stays in its window, and one already fullscreen goes back to it. A LordOS window in fullscreen stays, because it's drawn under the `notification` layer. It was found by running one on VM 125: a fullscreen `xterm` covered the indicator whole.

## Keyframes

The encoder makes one only when asked. At most one every 500 ms always. If the screen didn't change since the last one, a request spends a token:
3 at most, one more every 30 s. A request is never lost, it waits its turn; a first request or a new viewer after a quiet spell is served at once.
So a viewer asking every 3 s on a still screen costs about 2 keyframes a minute, not 20. On a changing screen only the 500 ms applies.

The encoder is the remote desktop's ([REMOTE.md](REMOTE.md), "One encoder per session"): H.264 on the compositor's own card through
VA-API when its driver encodes it (another render node if not, libx264 if none), one frame in flight, tagged BT.709 limited range.
With VA-API, an `RP_RATE` that moves the target by a fifth or more opens the encoder again at that rate, which starts with a keyframe
of its own (at most every 3 s upwards and every second downwards); those keyframes don't spend the tokens above.

## Clipboard

Only with the `clipboard` flag and `remote-input`, text only, starting from what is copied after the start. Items marked sensitive never go.

## What was tested

On VM 116 (amd64, 2026-11-01), against isolated headless sessions with a test client in a real app scope, CPU composition:

- `server/tests/share_e2e.sh`, 55 checks passed: no socket on the login screen; `no_identity`, `no_person`, `denied`, a grant for another program, a
  damaged file and a file others can write; H.264 and VP8 frames after the indicator; `busy`; input with and without a grant; lock by
  `SHARE_LOCK` (no frame, input not reaching the session, starts refused, encoder stopped); `RP_UNDISPLAY` and the seat ending; the unlock by
  `RP_DISPLAY`, with a dummy device; every row of the one-door rule against a root connection acting as the bridge; revoking (about 600 ms);
  12 keyframe requests on a still screen gave 3 keyframes; system surfaces, with the search open; the clipboard's start; malformed messages and
  200 connections of random bytes; the socket removed at exit; no `lord-media` zombie.
- `share-test`, 313 checks (a key repeated as presses goes once, #44); `share-fuzz`, 200,000 iterations under ASan and UBSan; `share_model_test.mjs`. The hour of 3 s requests (122 keyframes) is
  simulated, not live.
- `remote.sock`: a process of the same user is closed at once, root is served, and a client that connects as root and then drops to the user
  stays connected, which is the bridge's order. The real `lord-sessiond` was not run.

**On VM 127** (an installed LordOS, one display, 2026-11-12), with this build: `share_e2e.sh` in isolated headless sessions,
59 of 61 checks passed, the six display checks among them; the two that failed count the `lord-media` processes of the same
user, and another LordOS session of that user had one running. With Desk go-link and a visitor from desk.go-link.org in headless
Chromium: no chooser, the main display shown, the pointer, clicks, the wheel, shortcuts, and text with accents, ñ, € and
Japanese into Notes and into GTK 4's Print Editor on a US layout ([GO-LINK.md](GO-LINK.md), section 12). Switching to a second
display was not tested: VM 127 has one.

**Not tested:** the system prompt and its answer (a headless session has no person to ask); a real monitor, a real lock screen and a real
`lord-sessiond`; the real bridge and page with `RP_BUSY`, and a browser on 5673 before and after; ⌃⌥⇧Esc; a click on the badge's Stop; protected
windows; sensitive clipboard items; sound; `FW_R_NO_SCREEN`; several displays, and switching between them; the GPU path; a badge under an
`xdg_popup`. Settings and Monitor additions were built, not looked at.

Uninstalling forgets a grant: Remove calls `share-forget`, and at each session start the shell forgets the grants of apps that are gone, for what dpkg removed. The rule is in
`share_model_test.mjs`; the admin action wasn't run from a real shell.
