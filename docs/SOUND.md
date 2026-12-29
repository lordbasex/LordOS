# Sound in LordOS

The sound server is **PipeWire**, the same one GTK, Qt and Firefox apps use. LordOS doesn't ship
another server or use libpipewire or libpulse: lord-server talks to PipeWire with its own C
client (`server/src/sound/`). With that client, the UI shows and changes:

- outputs and inputs;
- the volume of each channel;
- mute;
- the default device;
- each app's volume and output;
- and a microphone level meter.

| | |
|---|---|
| ![control center](control-center-sound.png) | ![settings](settings-sound.png) |
| Volume in Control Center (it changes it in PipeWire: `pactl` reports the same value) | Settings → Sound: outputs, inputs, test and per-app volume (listed while an app plays sound) |
| ![card](settings-sound-device.png) | |
| With the VM's HDA card (`audio0: ich9-intel-hda`): output, port (Line Out ↔ Speakers, tested with `pactl`) and microphone with meter | |

## Why the PulseAudio protocol

PipeWire accepts clients over two protocols:

1. **Its own** (`pipewire-0`). It is serialized as SPA *PODs*, which are nested structures with
   alignment, 64-bit types and objects with properties by id. Changing a volume there means:
   - *binding* the node;
   - building a `Props` inside an `SPA_PARAM_Props`;
   - and knowing how WirePlumber stores volumes: if the node is changed directly, WirePlumber
     doesn't remember it.

   The protocol isn't documented apart from libpipewire.
2. **PulseAudio's** (`pulse/native`), served by `pipewire-pulse`. It has been a stable protocol
   for 15 years and is documented in PulseAudio's code. It is simple: a list of typed values
   (`tagstruct`). It has high-level commands ("volume of this sink", "app to this output",
   "default output") that PipeWire translates and WirePlumber remembers. It is what pavucontrol,
   the GNOME and KDE applets, and `pactl` use.

We chose option 2: with about 1300 lines (`snd.c` and `pulse.c`) it covers everything the UI
needs. It is still talking to PipeWire: `pipewire-pulse` is a PipeWire module, not a separate
server. The format was taken from PulseAudio 17's `pulsecore/protocol-native.c` and `tagstruct.h`.
That code was only read to follow the format: it isn't linked or copied.

## How it works

- **Connection.** `snd_start()` starts after dropping privileges. It connects to
  `$PULSE_SERVER` (`unix:/path`) or to `$XDG_RUNTIME_DIR/pulse/native`. If `XDG_RUNTIME_DIR`
  isn't set, it uses `/run/user/<uid>`. It only connects if the socket belongs to the user.
- **Handshake.** It sends `AUTH` (protocol 32, without shared memory, so the data goes over the
  socket) and `SET_CLIENT_NAME` ("LordOS", `org.lordos.Server`).
- **State.** It subscribes to changes of sinks, sources, apps, server and cards, and requests the
  five lists. With each notification it requests only what changed. Every card is kept, with its
  profiles (`sound/sndcard.c`; see "Bluetooth headsets" and "Sound cards and their modes" below).
- **Notifications to JS.** When something changed and all the replies have arrived, JS is
  notified with a `state` carrying the full state.
- **Reconnection.** If PipeWire crashes or restarts, `snd_fd()` becomes a timer and it retries
  every 2 s. Meanwhile, the state says `connected: false`.
- **Meter.** It is a plain recording stream of the chosen input: 1 float channel at 48 kHz, read
  in blocks of 2048 samples (~23 levels a second), opened only while the Sound page is open. The
  level is the largest sample of each block (see "Virtual machines (0.8.1)" below for why it no longer
  uses a 25 Hz `PEAK_DETECT` stream).
- **System sounds.** `pop`, `notify`, `error`, `chime`, `ping` and `drop` are synthesized on the fly: sine waves with an
  envelope, with no files or OGG decoder. They're uploaded once to the server's sample cache and
  then played with `PLAY_SAMPLE` on the default output, with `media.role=event`.
- **Our own streams.** LordOS's streams (the meter and the sounds) don't show up in the app
  lists. Otherwise, the microphone meter would make it look like someone is recording.

## API: `lord.sound`

| Function | What it does |
|---|---|
| `state()` | the full state (shape below) |
| `setVolume(kind, index, value)` | `value` is a number (brings the loudest channel to that level and keeps the balance) or a per-channel list; 1 = 100 %, up to 1.5 |
| `setMute(kind, index, bool)` | mute |
| `setDefault('sink' \| 'source', name)` | default output or input |
| `setPort('sink' \| 'source', index, port)` | speakers ↔ headphones, etc. (a port from `ports`) |
| `move('input', app, sink)` / `move('output', app, source)` | moves an app to another output or input |
| `setProfile(card, profile)` | a card's profile: a card of `cards` and one of that card's own `profiles`, by its exact name (a headset's high fidelity or headset mode; a built-in card's mode). Anything else is refused in C (`snd_cards_can_set`) |
| `meter(sourceIndex[, app])` / `meter(-1)` | turns the meter on or off; for an output, its `monitor` is used. `app`: the app the level is shown for: refused unless that app has the microphone permission and the source is a microphone. One at a time: apps and Settings ask through the SDK's `useMicLevel` (below), never this |
| `spectrum('sink' \| 'input' \| 'source', index)` / `spectrum(null)` | what the sound wave widget listens to, one at a time: the desktop (an output's monitor; `-1` = the default output), one app playing (its `inputs` index) or a microphone (`-1` = the default input); `null` turns it off. See "Sound wave" below |
| `play('pop' \| 'notify' \| 'error' \| 'chime' \| 'ping' \| 'drop')` | system sound (the per-app notification sound is chosen from `sdk/notifytones.js`) |

- `kind` is `'sink'` (output), `'source'` (input), `'input'` (app playing) or `'output'`
  (app recording).
- They all return `true` if the command went out. The result shows up in the next `state`.
- They validate the type, the index (32-bit integer) and the names (no control characters,
  less than 256 bytes). Also, the index or name must exist in the current state.

Events: `globalThis.__lordSound = (type, data) => …`

- `type === 'state'`: `data` is the same as `state()`.
- `type === 'peak'`: `data` is `{ source, level }` (0..1), about 23 times per second while the meter
  is on.

Shape of the state:

```js
{
  connected: true, server: 'PulseAudio (on PipeWire 1.4.2)', version: '15.0.0',
  defaultSink: 'alsa_output.pci-…', defaultSource: '…', meter: -1,
  sinks: [{ index, name, description, icon, formFactor, bus,
            volume: [1, 1], level: 1,          // per channel and the maximum; 1 = 100 %
            mute, state,                       // 0 running, 1 idle, 2 suspended
            monitor,                           // index of its "monitor" source (for the meter)
            card, default: true,
            ports: [{ name, description, priority, available }],   // available: true/false/null (unknown)
            activePort }],
  sources: [{ …the same, with monitorOf (sink index, or -1 if it is a real input) }],
  inputs:  [{ index, name, app, appId, icon, binary, role, pid, sink,
              volume, level, mute, corked, hasVolume, volumeWritable }],   // apps playing
  outputs: [{ …the same, with source instead of sink }],                    // apps recording
  cards:   [{ index, name, description, api, bus, activeProfile,          // every card (api 'bluez5' or bus 'bluetooth': a headset)
              profiles: [{ name, description, sinks, sources, priority, available }] }],
}
```

Inputs with `monitorOf >= 0` are the "monitor" of an output, what plays through it. The UI
normally hides them from the microphone list.

## A microphone's level

`useMicLevel(name, { app, on, front })` (`sdk/sound.js`) is the one way to show a level. The meter hears one microphone at a
time, so every window that shows one asks a common desk (`meterDesk`, `sdk/sourcemodel.js`): the window in front has it, another
says that a different window is showing it, and it goes back when that one closes. A refused window isn't asked for again by
itself; its button asks. The meter stops when the last window goes or is minimized.

Settings → Sound gives no `app` (it is the computer's own page). Every app's settings give theirs, and `lord-server` checks its
permission: with "Deny" the window offers Settings → Privacy, and before the first question a button asks it.

## Sound wave (0.8.8.10, Workspaces' widget)

`lord.sound.spectrum` opens one more recording stream from our own client, like the meter (mono float at 48 kHz,
fragments of 1600 samples: 30 a second). The desktop is the monitor of an output; one app is that same monitor with
`direct_on_input` set to the app's stream, so only its sound arrives (what pavucontrol's per-app meters use); a
microphone is the input itself. `server/src/sound/spectrum.c` keeps the last 2048 samples, and per block takes a
Hann-windowed FFT, the largest bin of each of 48 log-spaced bands (40 Hz … 16 kHz; below ~500 Hz each band is one
bin) in dB mapped to 0..1 (-72 … -12 dBFS), smoothed (quick to rise, slow to fall). The samples are dropped as they
arrive: nothing but these levels leaves the sound client, and they don't go to JS either; the `<SoundWave>` node
(`server/src/ui/wave.c`) draws them in C. A block of digital silence skips the FFT; once every band is at zero the
spectrum is quiet, `seq` stops moving and `wave_tick` damages nothing.

The state says what is on: `spectrum: null` or `{ kind, index, live }` (`live` false while an app isn't playing or
the device is gone; it is opened again on the next state that has it). The stream to a microphone is shown in
`outputs` as "Sound wave" by LordOS (`org.lordos.SoundWave`), so the microphone indicator lights while it listens;
the other two are our own hidden streams, like the meter. The widget's choices are in `sdk/soundwavemodel.js`
(tests: `server/tests/soundwave_model_test.mjs`); `useSpectrumSource` in `sdk/sound.js` lets the most recently
shown widget decide and turns it off when none is shown.

## Bluetooth headsets (0.8.8.7, issue #78)

A headset is one PipeWire card with several profiles: high fidelity playback (`a2dp-sink`, one
`a2dp-sink-<codec>` per codec, `bap-sink` for LE Audio; output only) and headset mode
(`headset-head-unit`, `-cvsd`, `-msbc`: HSP/HFP, audio over SCO, a low-quality output plus the
microphone).

**Symptom.** A headset paired fine, but chosen as the output it played nothing; the kernel logged
`corrupted SCO packet`, `SCO packet for unknown connection handle` and `urb … submission failed (90)`
(a MacBook Pro's Broadcom USB adapter). A speaker with only A2DP worked.

**Cause.** WirePlumber 0.5 (`bluetooth.autoswitch-to-headset-profile`, on by default) gives a
headset that has both profiles a virtual input, `bluez_input.<address>`, with `priority.session`
2010, above a built-in microphone, so it becomes the default input; as soon as any stream records
from it (`scripts/device/autoswitch-bluetooth-profile.lua`) the headset is switched to headset mode.
Settings → Sound draws a level meter of the default input, so opening the page to choose the output
switched the headset to SCO audio, which that adapter can't carry.

**Fix.**

- `/etc/wireplumber/wireplumber.conf.d/lordos-bluez-profiles.conf` (in the `lordos` package)
  turns the automatic switch off. WirePlumber then keeps the profile it chose when the headset
  connected (the highest priority available one, A2DP; `find-best-profile.lua`) and creates no
  virtual input. It is a new file, so no migration; it applies the next time WirePlumber starts
  (an update always asks for a restart).
- LordOS switches the profile itself, through `lord.sound.setProfile` (`SET_CARD_PROFILE`), with the
  rules of `sdk/btaudiomodel.js`, applied by `sound.setDefault` in `sdk/sound.js` (every output list
  goes through it: Settings → Sound, Flow's Control Center, Classic's Quick Settings):
  - choosing a headset as the output gives it its high fidelity profile, unless its microphone is
    the chosen input (then it stays in headset mode, the only one with both). The output is made the
    default right away and again once the switched card's new output appears;
  - Settings → Sound lists "<headset> (headset mode)" under Input for a Bluetooth card that has a
    microphone only in headset mode; choosing it switches the card and makes its microphone the
    default. Choosing another microphone gives headsets in headset mode their high fidelity back;
  - a headset that shows up in headset mode (WirePlumber restored that profile, saved when it was
    chosen) is moved to high fidelity, once per appearance.
  Profiles are picked like WirePlumber does: the highest priority among the available ones.

`build/sound-cli profile <card> <profile>` switches one by hand (any card, since 0.8.10).

**Tested with a real headset by the people who reported it:** a Bose QuietComfort 35 plays on three laptops since
0.8.8.7 (#78, confirmed; [HARDWARE-REPORT.md](HARDWARE-REPORT.md)); not by us (no Bluetooth audio device at hand): the profile rules are covered
by `tests/bt_audio_model_test.mjs`, the card reply parser by `build/sound-test` (built like
PulseAudio's `card_fill_tagstruct` for protocol 32), and the WirePlumber setting was read in
WirePlumber 0.5.8's own scripts (`monitors/bluez.lua`, `device/autoswitch-bluetooth-profile.lua`) and
its file parsed with `spa-json-dump` (PipeWire 1.4.2). If a headset never offers `a2dp-sink`
(BlueZ didn't connect A2DP), LordOS can't switch to it, and the output stays in headset mode.

## Sound cards and their modes (0.8.10, issue #332)

A built-in or USB card is one PipeWire card with one profile per way of using it: analog stereo with or without
its microphone, each HDMI output in stereo or surround, `pro-audio` (every channel raw, for music tools: no jack
detection, so plugging headphones or a display changes nothing) and `off`. On cards described by ALSA's use case
files (`alsa-ucm-conf`) the profiles are named `HiFi…` instead.

**The report.** No sound after installing: the card sat on `pro-audio`, the default output was an HDMI output with
nothing that plays, and a Bluetooth headset offered no high fidelity. LordOS never sets `pro-audio` (how that card
got there is not known: a kept home folder with WirePlumber's saved profile, or another tool), but it kept only the
Bluetooth cards, so Settings → Sound could neither show that state nor change it.

**What LordOS does now.**

- Every card is kept (up to 16, 64 profiles each) and `setProfile` takes any of them, still only with one of the
  card's own profile names.
- **Settings → Sound → Sound cards** has a row per card that isn't Bluetooth and has a mode to use now (a graphics card's HDMI audio
  that is off because no display is connected has none), with a
  pop-up of its modes under a person's names ("Analog stereo + microphone", "HDMI stereo (2)", "Pro Audio", "Off";
  `sdk/soundcardmodel.js` `modeLabel`; a name it doesn't know keeps PipeWire's description). A profile with nothing
  connected is left out unless it is the active one. A card on Pro Audio or off says what that means. A choice made
  there is remembered (`settings.sound.modes`, by the card's name) and LordOS never changes that card by itself.
- **A card found on `pro-audio` gets its best profile, once** (`cardRepair`): the highest priority profile that is
  available and plays with no input (`bestProfile`); one that brings up inputs the card did not expose on
  `pro-audio` only when it is the card's only usable profile that plays; a card with no output (a USB microphone)
  gets its best input with no more inputs than it had. **A card that is `off` is never turned on** (review
  2026-12-05): the person or WirePlumber turned it off, and turning it on can bring up a microphone (a webcam's) or a
  graphics card's HDMI audio. Only when all of this holds: it isn't a Bluetooth card; it has such a profile; the person never chose a mode for it; it was never repaired before
  (`settings.sound.fixed`, kept across sessions, so a card put back on Pro Audio by any means stays there); the state
  is still the same 3 s after it was first seen (WirePlumber picks a profile by itself a moment after a card
  appears); and the session is the one on the monitor (never the login screen or a session without a display). A
  notice says what was changed, with **Undo**, which puts the card back and records that as the person's choice.
- **A default output with nothing connected gives way to one that has** (`outputMove`): only when the default
  output's port says nothing is connected (an output whose port can't tell is never taken as dead), another output
  of a real card can play (one whose port says something is connected goes first), the default is not the output the
  person chose last (any list of outputs records it, `settings.sound.output`), and at most once per output and
  session. Also after the 3 s, with a notice and Undo. WirePlumber does this by itself when a port reports its
  state; this covers the cases where its saved default wins.
- **A Bluetooth headset that shows up `off`** gets what one that shows up in headset mode gets: its high fidelity
  profile, or headset mode when that is all it can do; one still connecting (no profile available yet) is handled
  when its profiles arrive (`sdk/btaudiomodel.js` `arrivals`).
- **Packages.** The `lordos` package now recommends `pipewire-alsa` and `alsa-ucm-conf` (the images already had
  them; an install over Debian without Recommends could lack them) and, on amd64, `firmware-sof-signed` and
  `firmware-intel-sound`; the ISO gains `firmware-intel-sound` (Bay Trail, Cherry Trail and Skylake-era sound DSPs,
  #345).

**Tested:** `build/sound-test` (canned card replies as pipewire-pulse sends them: every card kept, the bounds, and
which profile names `setProfile` accepts), `tests/sound_card_model_test.mjs` (names, the pop-up's rows, both
repairs and every reason not to make one), `tests/sound_repair_test.mjs` (the wait, the notice, Undo, the memory,
over a made-up sound server), `tests/bt_audio_model_test.mjs` (a headset that arrives off) and the scene
`tests/settings_sound_scene` (Settings → Sound over a made-up sound server, with screenshots). **Not tested:** on a
real card that is on `pro-audio` (the maintainer's machine is not to be reconfigured, and the VM's card was not
used), with a real Bluetooth headset, or on the reporter's computer; why that headset offered no A2DP is not known.

## Tests

- `make -C server test` includes `build/sound-test`: round trip of each tagstruct type,
  property lists, descriptors, truncated packets (none reads outside the buffer), wrong
  types, and card replies (`sndcard.c`: profiles, ports, cut at every byte, names too long to keep).
- `build/sound-cli` (`make -C server build/sound-cli`) is a command-line client over the same
  `snd.c`, against the real PipeWire: `list`, `volume`, `mute`, `default`, `port`, `move`,
  `meter`, `play`, `watch`. `LORD_SND_DEBUG=1` shows every packet.

Tested in the VM (PipeWire 1.4.2) with two virtual outputs (`module-null-sink`) and one virtual
input. The results were compared with `pactl` and `wpctl status`:

| Test | Result |
|---|---|
| List outputs, inputs, monitors and apps (`paplay` with `--client-name`) | same as `pactl list` (name, description, channels, volume, pid, binary) |
| Volume 42 %; balance 30/70; level 90 % keeping the balance | `pactl get-sink-volume`: 42 %; 30 % and 70 %; 39 % and 90 % |
| Output and app mute | `pactl`: `Mute: yes` / `no` |
| Default output and input | `pactl get-default-sink` and `wpctl status` (the `*`) |
| An app's volume (25 %) and moving it to another output | `pactl list sink-inputs`: 25 %, `Sink: 59` |
| Meter | 50 peaks in 2 s (25 Hz) with sound; level ~0 in silence |
| System sounds | `pactl list samples`: `lordos-pop`, `lordos-notify` and `lordos-error`; when played, `pactl subscribe` sees the stream appear and end |
| Changes made by another program (`pactl set-sink-volume`, `set-default-sink`) | a new `state` arrives with the value |
| `systemctl --user restart pipewire pipewire-pulse wireplumber` | "desconectado… reintentando" ("disconnected… retrying"), `connected: false`, and after 2 s it reconnects by itself |
| `lord.sound` from JS (QuickJS with the binding, without the screen) | changes volume and mute, turns on the meter and plays sounds; rejects invalid type, index or name |

lord-server builds with the client inside (`main.c` polls `snd_fd()`). The sound UI in Control
Center and Settings is built separately, on top of this API.

## Session: where PipeWire lives

PipeWire runs as a systemd user service (`pipewire`, `pipewire-pulse` and `wireplumber`, with
socket activation). Those services live in the user's `systemd --user`, which exists while the
user has a session or "linger".

- **Today in the VM:** lord-server is started with `sudo` from SSH and then drops privileges to
  `lord`. So that PipeWire is there even without an open SSH session,
  `loginctl enable-linger lord` was enabled: `systemd --user` starts with the machine and leaves
  the sockets in `/run/user/1000`. lord-server finds the socket there even though `sudo` cleared
  `XDG_RUNTIME_DIR`. The Wayland compositor already fills in that variable with
  `/run/user/<uid>`.
- **With our own session (M8):** login goes through PAM with `pam_systemd`. That creates the
  logind session with a seat (`seat0`), `XDG_RUNTIME_DIR` and the `user@<uid>.service`. That way
  PipeWire comes up via socket without linger. Also, logind gives the seat's user access to
  `/dev/snd/*` (`uaccess` ACL), which today, over SSH and without a seat, it doesn't have: `lord`
  isn't in the `audio` group.

## Packages in the VM

| Package | What for |
|---|---|
| `pipewire`, `pipewire-pulse`, `wireplumber` | the sound server (Debian 13 ships it by default on desktops) |
| `pipewire-alsa` | so apps that use ALSA directly go through PipeWire |
| `pulseaudio-utils` | testing only: `pactl` and `paplay` |
| `sound-theme-freedesktop` | testing only: `.oga` sounds for `paplay` |

Configuration: `sudo loginctl enable-linger lord` and
`systemctl --user enable --now pipewire pipewire-pulse wireplumber`. To read the format,
PulseAudio's source was downloaded with `apt-get source --download-only pulseaudio` into
`~/snd-ref`: it was only used as a reference and isn't built.

## Real time: PipeWire must not wait for anyone

Chromium's audio (YouTube) stuttered on the live ISO.

**Cause.** PipeWire ran at normal priority (`SCHED_OTHER`, nice 0), the same as lord-server, which
composites on the CPU, and as the browser. It asks for real time in two ways, and neither worked
in LordOS:

- **Through the user's limits (`RLIMIT_RTPRIO`).** It didn't have them.
- **Through RealtimeKit (`rtkit`).** The ISO ships it, but rtkit asks polkit. rtkit's rule is
  `allow_any=no`: it only gives real time to processes of an active session on a logind seat.
  `lord-sessiond` sessions run in `user@<uid>.service` without a seat, so polkit says no.
  PipeWire's log shows "can't set rt prio to 83 (try increasing rlimits)".

On a PC the quantum is small (browsers ask for ~5–10 ms). With PipeWire competing for the CPU,
any delay longer than that is a dropout. In a VM you don't notice, because PipeWire raises the
minimum to 1024 (21 ms) when it detects a VM (`vm.overrides`).

**Fix.** LordOS users are in the **`pipewire`** group:
- The `pipewire` package already ships `/etc/security/limits.d/25-pw-rlimits.conf` (`@pipewire`:
  rtprio 95, nice -19, memlock 4 MB).
- `pam_limits` is in the `systemd --user` session (`/usr/lib/pam.d/systemd-user`).

That way PipeWire takes real time by itself, without polkit: its `data-loop` threads end up at
`SCHED_FIFO` 88/83 and the main ones at nice -11. The group is added:
- to the live ISO user (`tools/iso/build.sh`);
- to the installer's first user (`server/src/install/install.c`);
- to new users from Settings → Users (`server/src/users/users_admin.c`).

A user that already existed needs to log in again, or `systemctl restart user@<uid>`.

**Test (VM 118)** with `pw-top`. "Dropouts" is the difference in the ERR counter, for the output
and for the stream:

| Test | Without real time | With the `pipewire` group |
|---|---|---|
| `paplay` at 5 ms (`PULSE_LATENCY_MSEC=5`, like a browser on a PC), 30 s, dragging windows and 6 processes burning CPU | **16 dropouts on the output, 303 on the stream** | **0 and 0** |
| The same without extra load, dragging | 0 and 2 | 0 and 0 |
| YouTube in Chromium, 3 minutes, dragging windows and 2 processes burning CPU | — | 0 and 0 |

For the "without real time" case, PipeWire's VM adjustment was removed with two test files in
`~/.config/pipewire/*.conf.d/` (deleted afterwards).

lord-server doesn't need real time and doesn't hold PipeWire back:
- its PulseAudio client is non-blocking (`O_NONBLOCK`; if the socket is full, it buffers and
  moves on);
- it uses 2 % CPU with or without audio playing.

There was no need to change `pipewire-pulse`'s quantum.

## Virtual machines (0.8.1)

**Symptom (0.8.0).** On VMware (2 vCPUs, the default emulated card and later HD Audio), YouTube
in Chromium stuttered: `pw-top` showed ERR on the ALSA sink climbing (600 → 1600) while BUSY was
~10–30 µs, so the guest CPU wasn't the problem: the emulated card is fed by the host's timers and
on a busy host they arrive late. It was worst in the first minutes after login.

**What was already there.** PipeWire and WirePlumber detect a VM themselves (`cpu.vm.name`, from
DMI/CPUID; `pw-cli info 0` shows it, `qemu` on Proxmox). Then PipeWire raises the minimum quantum
to 1024 (`pipewire.conf`, `vm.overrides`) and Debian's WirePlumber gives emulated PCI cards
1024-frame periods and 2048 frames of headroom (`/usr/share/wireplumber/wireplumber.conf.d/alsa-vm.conf`).
On the user's VMware machine those were active and the sink still ran dry (ERR 989 → 1042 in
~10 s with YouTube playing).

**Fix.** `/etc/wireplumber/wireplumber.conf.d/lordos-vm-audio.conf` (in the `lordos` package,
`tools/iso/rootfs/`) adds a rule for `alsa_output.*` with the same VM-only match as
`alsa-vm.conf` (`cpu.vm.name = "~.*"`): 8 periods of 1024 frames, `api.alsa.headroom = 8192`
(~170 ms at 48 kHz) and `api.alsa.disable-tsched = true` (the card's interrupts drive PipeWire,
not timers). Its name sorts after `alsa-vm.conf`, so its values win. On the VMware machine it
took ERR from climbing to 0 → 0 over 30 s of YouTube (sink WAIT 287 µs, BUSY 28 µs). On real
hardware `cpu.vm.name` is not set, the rule doesn't match and latency stays as before. No unit or
generator is needed: the match is WirePlumber's own.

Startup: helpers that do background work right after login now yield. `lord-maild` (its first
full sync starts at login) runs at nice 19 with the idle I/O class; the `lord-media` thumbnail and
probe worker runs at nice 10 with the lowest best-effort I/O level. The backup thread already ran
at nice 19, idle I/O, 5 minutes after login and never on battery. PipeWire itself runs with
real-time priority (see above), so contention inside the guest can't starve it; what the extra
headroom covers is the host.

The input level meter in Settings → Sound used pavucontrol's 25 Hz `PEAK_DETECT` stream, which in
PipeWire is a node at rate 25 with a quantum of 1; on the VMware machine PipeWire was seen at
~36 % CPU while the page was open. It is now a plain 48 kHz mono stream read in blocks of 2048
samples (~23 levels a second), opened only while the Sound page is open and closed when it
closes (`apps/settings/Sound.jsx`, `snd_meter` in `server/src/sound/snd.c`). The Voice Recorder computes its level from
its own recording stream and has no extra one.

**Tested (VM 123, Proxmox, live ISO, emulated HD Audio with `driver=none`, SeaBIOS):** the sink
shows the rule's values (`wpctl inspect @DEFAULT_AUDIO_SINK@`: `api.alsa.headroom = "8192"`,
`api.alsa.disable-tsched = "true"`; `/proc/asound/card1/pcm0p/sub0/hw_params`: period 1024,
buffer 8192), the source keeps Debian's 2048. 30 s of playback with 4 CPU burners in the guest:
ERR 0 → 0, with and without the rule: KVM's emulated card doesn't show VMware's dropouts, so the
fix itself was measured on the user's VMware machine, and Proxmox only checks that it applies and
does no harm.

## Pending

- **Real speakers.** The VM now has an HDA card with a codec (`audio0: ich9-intel-hda`; the user
  `lord` is in the `audio` group): WirePlumber sees the analog output and microphone and
  `setPort` (Line Out ↔ Speakers) was tested with `pactl`. Whether it is actually audible can't
  be checked in a VM with no audio on the host (`driver=none`); it still needs testing on a
  physical machine.
- **A card with more than 64 profiles** keeps the first 64 the server lists; `pro-audio`, listed last, would then
  not be offered (no such card has been seen).
- **Volume of virtual inputs.** The volume of a virtual input
  (`media.class=Audio/Source/Virtual`) doesn't change, not even with `pactl`: that's how it is in
  PipeWire 1.4.
- **Suspended virtual outputs.** A suspended virtual output (nothing playing) freshly created
  after restarting PipeWire ignores the volume, also with `pactl`. With something playing it
  works. It doesn't happen with real outputs.
- **System sounds from files.** freedesktop themes come in OGG Vorbis and would need a decoder.
  Today there are 6 synthesized sounds (`pop`, `notify`, `error`, `chime`, `ping`, `drop`).
- **Repeated events.** Changes in our own streams (meter, sounds) generate a few extra `state`
  events, although they aren't shown. A few per second when turned on, not continuous.

## Volume

An output starts at 80 % and every slider stops at 100 %: past that the gain is digital and loud sound clips, whatever the card or headphones. `lordos-volume.conf` sets the start, and a saved volume stays. Sliders are cubic, so 80 % is a linear 0.512.

Measured on a Raspberry Pi 5 with a full-scale 1 kHz tone on a null sink, its monitor taken after the volume (2026-10-31):

| Slider | Peak | Clipped samples |
|---|---|---|
| 80 % | 0.511 | 0 % |
| 90 % | 0.728 | 0 % |
| 100 % | 0.999 | 0 % |
| 108 % | 1.000 | 32 % |
| 125 % | 1.000 | 57 % |

This checks the digital path only. What a sound card does after it needs a cable from its output to its input.
