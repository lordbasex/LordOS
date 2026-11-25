# Pro audio on LordOS: low latency, JACK apps and the Patchbay (design study)

**Status: draft, design only.** Nothing here is built. The maintainer asked for this study on 2026-11-25. It covers
three pieces of work for musicians and anyone who edits or mixes sound with a DAW:

1. a **low-latency mode** (buffer size and sample rate of the PipeWire graph, chosen by the person);
2. **JACK app support**, so DAWs (Ardour, REAPER, Bitwig, LMMS, Audacity) from Debian, Flathub or the Store reach
   PipeWire through JACK;
3. a native **Patchbay** app that connects "virtual cables" between apps and devices (like qpwgraph, Helvum or Carla's
   patchbay, but native LordOS and inside the security model).

How to read it:

- **Read** means checked in the code or documents of `origin/main` at `bf25a1575` on 2026-11-25, with the place given.
- **Seen** means observed read-only on the maintainer's PC (Debian 13, PipeWire 1.4.2, WirePlumber 0.5.8, a USB
  C-Media card, LordOS session). Nothing on that machine was changed.
- **Proposed** is this study's design. **Decision** marks a choice for the maintainer (section 10, each with a
  recommendation).
- Effort is in wall-clock **agent-hours** at our pace (several agents in parallel), never person-days.

## 0. Summary

- **Today, JACK apps don't work.** `pipewire-jack` is in no package list (not a Depends or Recommends of `lordos`, not
  on the ISO, not on the Pi image, not in `tools/install/install.sh`). The system `libjack.so.0` is jackd2's, pulled in
  by `libfluidsynth3` and `libavdevice61`, and no JACK server runs, so a DAW's JACK backend fails to connect. DAWs fall
  back to their PulseAudio or ALSA backends, which have higher latency and offer no per-port routing.
- **There's no latency or quantum control anywhere in LordOS.** PipeWire runs with Debian's defaults: 48 kHz, quantum
  1024, min 32, max 2048, `clock.force-quantum = 0` (Seen with `pw-metadata -n settings`).
- **Real time is closed for apps on purpose.** PipeWire itself runs at `SCHED_FIFO` 88/83 (the `pipewire` group,
  docs/SOUND.md). But lord-server sets `RLIMIT_RTPRIO` to 0, hard limit included, for everything it starts
  (`server/src/par.c`, `par_init`), and rtkit refuses sessions with no seat. So a DAW's JACK process thread runs at normal
  priority. A low buffer then means xruns under load. This needs a decision (D4).
- **The PulseAudio protocol can't do any of the three.** It can't set the graph quantum or rate, link arbitrary ports or
  create a null sink: module loading is off on purpose (`lordos-no-modules.conf`).
- **LordOS already speaks PipeWire's native protocol.** The PipeWire guard (`server/src/sec/pwguard.c`, 974 lines, no
  libpipewire) has the framing, a SPA POD reader and writer for Int, String and Struct, the registry with node, port,
  link and client properties, `registry.bind`, `registry.destroy` and `client.update_permissions`. The three new
  operations need only those POD types:
  - `metadata.set_property` (the quantum and the rate);
  - `core.create_object("link-factory", …)` (a cable);
  - `core.create_object("adapter", …)` with `support.null-audio-sink` (a virtual device).
- **Recommendation: option (a).** Lift the guard's codec into a shared `server/src/sound/pwproto.c` and add
  `server/src/sound/pwgraph.c`, a second native connection on `pipewire-0` (not the manager socket). It's the cheapest
  option and keeps every policy check in one process, adds no new library and no new helper. A libpipewire helper
  (option b) would be a client with full permission over the whole graph, which inverts lord-screencast's narrowing.
  It would also add a new exception and IPC without moving a single check out of lord-server.
- **Security rule that matters most:** a microphone must not be laundered through a cable. The guard gains a
  **transitive capture taint**: any node fed, through any link, by a capture node counts as a capture node. Its
  monitor is then hidden from no-mic apps, and whoever records it lights the capture indicator.
- **Effort:** about **60–75 agent-hours** in total. The critical path with three agents in parallel is about
  **25–30 wall-clock hours**, in seven phases (section 9).

## 1. Current state

### 1.1 Packages

| Package | `lordos` .deb (`tools/iso/mkdeb.sh`) | ISO (`tools/iso/build.sh`) | Pi image (`tools/rpi/build-img.sh`) | Debian install (`tools/install/install.sh`) | This PC |
|---|---|---|---|---|---|
| `pipewire` | (pulled by the Recommends) | yes | yes | yes | 1.4.2-1 |
| `pipewire-pulse`, `wireplumber` | Recommends | yes | yes | yes | yes |
| `pipewire-alsa` | no | yes | yes | yes | yes |
| `rtkit` | no | yes | yes | yes | active |
| `libpipewire-0.3-0t64` | Depends only when `lord-screencast` is built | yes | yes | (via the .deb) | yes |
| **`pipewire-jack`** | **no** | **no** | **no** | **no** | **not installed** |
| `libjack-jackd2-0` | no | — | — | — | installed (by `libfluidsynth3`, `libavdevice61`) |

Read: `grep -rn pipewire-jack tools packaging` finds nothing. Seen: `ldconfig -p` resolves `libjack.so.0` to
`/lib/x86_64-linux-gnu/libjack.so.0` (jackd2's), and `/usr/lib/x86_64-linux-gnu/pipewire-0.3/jack/` doesn't exist.

In Debian 13, `pipewire-jack` (1.4.2-1, Depends only `pipewire` and `libpipewire-0.3-0t64`) installs PipeWire's
`libjack.so.0` in `/usr/lib/<triplet>/pipewire-0.3/jack/`, the `pw-jack` wrapper, and an example
`ld.so.conf.d/pipewire-jack-<triplet>.conf`. That example has to be copied to `/etc/ld.so.conf.d/` for PipeWire's
library to replace jackd2's for every program. Without the copy, only `pw-jack <program>` uses it.

### 1.2 What a DAW does today

| DAW | Where from | JACK today | What works today |
|---|---|---|---|
| Ardour 8 | Debian (`ardour`) | fails: jackd2's libjack finds no server | its PulseAudio backend (stereo, latency set by pipewire-pulse); its ALSA backend through `pipewire-alsa`'s `default`, or "device busy" on `hw:` (PipeWire holds the card) |
| Audacity 3 | Debian, Flathub | fails (Debian) | PortAudio's ALSA host through `pipewire-alsa`: works |
| LMMS | Debian | fails | SDL or PulseAudio: works |
| REAPER | Flathub (`fm.reaper.Reaper`), not in Debian | **expected to work**: the freedesktop runtime's libjack is PipeWire's, and LordOS's Flatpak launcher binds `pipewire-0` in every view (docs/FLATPAK.md, "runtime folder") | Pulse |
| Bitwig Studio | Flathub (`com.bitwig.BitwigStudio`) | expected to work, as REAPER | Pulse |
| Ardour, LMMS | Flathub | expected to work, as REAPER | — |

"Expected" means not tested. Flatpak phase 1 is x86-64 only and offers Flathub's verified subset (docs/FLATPAK.md), so
which of them the Store offers has to be checked in phase 0. In every case the client's real-time thread is the open
problem of 1.4.

### 1.3 Latency controls

None. Settings → Sound (`apps/settings/Sound.jsx`, 133 lines) has outputs, inputs with a meter, balance, per-app volume
and Bluetooth headset modes, all through `lord.sound` (docs/SOUND.md). Seen on this PC:

```
pw-metadata -n settings      clock.rate 48000, clock.allowed-rates [ 48000 ], clock.quantum 1024,
                             clock.min-quantum 32, clock.max-quantum 2048, clock.force-quantum 0, clock.force-rate 0
pw-cli info 0                default.clock.quantum-limit 8192, quantum-floor 4, clock.power-of-two-quantum true,
                             mem.allow-mlock true, settings.check-quantum false, settings.check-rate false
```

`settings.check-quantum/rate = false` means any client may write those keys (PipeWire's default). The factories present
include `adapter`, `link-factory` and `metadata`. The modules include `libpipewire-module-jackdbus-detect`, `-access`
and `-profiler`. The metadata objects are `settings`, `default`, `sm-settings`, `route-settings` and others.

In a VM, PipeWire raises the minimum quantum to 1024 (`vm.overrides`), and `lordos-vm-audio.conf` adds 8192 frames
of headroom, so low latency is meaningless there (docs/SOUND.md, "Virtual machines").

### 1.4 Real time

- PipeWire: `SCHED_FIFO` 88 and 83 on its data loops (Seen, `ps -eLo cls,rtprio`), through the `pipewire` group's
  `25-pw-rlimits.conf` (rtprio 95, memlock 4 MB) and `pam_limits` in `systemd --user`.
- lord-server and everything it starts: `RLIMIT_RTPRIO` 0/0 (Seen in `/proc/<lord-server>/limits`; Read:
  `server/src/par.c`, "apps, helpers and shells this server starts can never ask for real time").
  `RLIMIT_MEMLOCK` is 8 MB.
- rtkit: polkit's `allow_any=no`, and LordOS sessions are `Class=manager` with no seat (Seen with `loginctl`), so
  rtkit refuses them (docs/SOUND.md, "Real time").
- Consequence: with `pipewire-jack`, a JACK client's process callback runs on a thread that libpipewire's `module-rt`
  can't promote (no rlimit, rtkit says no). It runs at `SCHED_OTHER`. PipeWire's own graph stays real-time, and a late
  client is skipped for that cycle (an xrun in that client). At quantum 1024 that rarely shows. At 64–128 frames with the
  desktop compositing on the CPU, it will.

### 1.5 The graph on this PC (Seen, `pw-link -l`, `pw-cli ls Port`)

There are 50 nodes. Audio ports have `format.dsp = "32 bit float mono audio"`. **MIDI ports are
`"32 bit raw UMP"`** in PipeWire 1.4, from the ALSA sequencer bridge (`alsa:seq:default:client_14:…`, "Midi
Through"). LordOS Studio's Noise Reduction is linked
`alsa_input.usb-C-Media…:capture_FL/FR → lordos_voice_capture:input_FL/FR` and
`lordos_voice_playback:output_* → alsa_output…:playback_*`. Every port's global carries `port.direction`, `port.name`,
`port.alias`, `audio.channel`, `port.group`, `node.id`, `object.path`, `format.dsp` and (for hardware)
`port.physical`/`port.monitor`. That is everything a patchbay card needs, **without parsing SPA Object PODs**.

## 2. JACK app support

**Proposed:**

1. `pipewire-jack` in `lordos`'s **Recommends**, in `PKGS_LORDOS` of the ISO and the Pi image, and in `install.sh`'s
   `EXTRA_PKGS` (Decision D3).
2. The `lordos` package ships `/etc/ld.so.conf.d/lordos-pipewire-jack.conf`, the same content as Debian's example
   (`/usr/lib/<triplet>/pipewire-0.3/jack`), so PipeWire's `libjack.so.0` is found before jackd2's for every program.
   The postinst runs `ldconfig`. Without `pipewire-jack` installed the folder doesn't exist and the line does nothing.
   This is a new file, so no migration is needed. The postinst line is idempotent.
3. Never pull in `jackd2` (the server). If someone installs it and it autostarts, it takes the card from PipeWire.
   Settings → Sound's low-latency section tells the person so when `/usr/bin/jackd` exists. The Store's Debian
   resolver never adds it as a Recommends of a DAW (check `ardour`'s Recommends in phase 0).
4. JACK settings for clients: PipeWire's defaults (`jack.properties` in `/usr/share/pipewire/jack.conf`).
   `node.autoconnect` stays on, so a DAW's master output reaches the default output, as people expect. JACK apps change
   the buffer size with `jack_set_buffer_size`, which PipeWire's libjack turns into the same `clock.force-quantum`
   key this mode writes. The UI reads the key back, so a DAW's choice shows up in LordOS (section 3).
5. Flatpak DAWs use the runtime's libjack (PipeWire's) over `pipewire-0`. No change in LordOS. Phase 0 verifies them.
6. Real time for app threads: Decision **D4**, the one real policy question in this part. Options:
   - **D4-a (recommended):** a polkit rule in the `lordos` package
     (`/usr/share/polkit-1/rules.d/50-lordos-rtkit.rules`) that allows `org.freedesktop.RealtimeKit1.acquire-real-time`
     for a local user in the `pipewire` group whose process has a LordOS session (`lord-sessiond`), seat or not. rtkit
     keeps its own limits: a maximum priority (20 by default, below PipeWire's 83/88), `RLIMIT_RTTIME` required on
     the thread, a per-user burst limit, and its canary that demotes everything if a real-time thread starves the
     system. lord-server's hard `RLIMIT_RTPRIO = 0` stays: apps still can't take real time on their own, only through
     rtkit's bounded grant. This is a new exception (root-side policy file).
   - **D4-b:** serve `org.freedesktop.portal.Realtime` in LordOS's own portal (`ui/portal.c`), mapping the sandboxed
     pid to the host and forwarding to rtkit. Flatpak apps need this as well as D4-a, because they call the portal,
     not rtkit. It comes after D4-a.
   - **D4-c:** nothing. Low latency then works only with a light desktop load, and the UI says so.

## 3. Low-latency mode

### 3.1 What it changes

The **`settings` metadata** of the user's own PipeWire daemon, at runtime. It isn't a `pipewire.conf.d` drop-in:

| Key (subject 0) | Standard | Low | Very low | Lowest |
|---|---|---|---|---|
| `clock.force-quantum` | `0` (PipeWire decides; apps may ask down to `min-quantum`) | `256` | `128` | `64` |
| `clock.force-rate` | `0` | chosen: `0` (as is), 44100, 48000, 88200 or 96000 | same | same |

- **Why metadata and not a drop-in.** The metadata changes the running graph at once, with no restart, no file and no
  root. It belongs to the user's own daemon (`systemd --user`), so it's **per user, per session** by construction:
  another user's PipeWire is another process. It's forgotten when PipeWire restarts. LordOS keeps the choice in
  `settings.json` (`sound.latency: { quantum, rate }`, a new key, so an entry in `MIGRATIONS` that only adds the
  default) and lord-server writes it again on every (re)connection. A drop-in would need a restart of PipeWire (which
  cuts every app's sound) and a file under `~/.config/pipewire/` that any app can also write.
- **Why `force-*` and not `clock.quantum`.** `clock.quantum` is only the default when nobody asks. Browsers ask for
  larger buffers and PipeWire picks the smallest request, so the result would depend on which apps are open.
  `force-quantum` is what JACK's buffer-size control writes, so LordOS and the DAW agree on one value.
- **Allowed rates.** When a rate is forced and the card supports it, `clock.allowed-rates` (a `pipewire.conf`
  property, not metadata) isn't needed: the driver switches to the forced rate, and nodes that can't follow it are
  resampled by their adapters. The UI shows the rate the driver actually runs at (section 3.4).
- **The card's own buffer.** WirePlumber's ALSA headroom and period size add latency below the graph. The first
  version leaves them alone. For a multichannel interface, a better step is the card's **Pro Audio profile**
  (WirePlumber offers `pro-audio` on ALSA cards: raw `AUX0…n` channels, no channel mixing, fixed latency). Settings
  can switch it with the existing `SET_CARD_PROFILE` once `sndcard.c` keeps non-Bluetooth cards (already on the
  "Pending" list of docs/SOUND.md).

### 3.2 Can the PulseAudio protocol do it?

No. A pulse client's buffer attributes only become that stream's `node.latency`. That lowers the quantum only while the
stream runs, is clamped by `min-quantum` and can't set the rate. pipewire-pulse's object messages (`/core`) don't touch
the clock, and module loading is off. **It needs the native protocol**, which LordOS already speaks (section 5).

### 3.3 No root, per session

- The write is `metadata.set_property(0, "clock.force-quantum", "", "128")` on the `settings` metadata global, from
  lord-server's own native connection on `$XDG_RUNTIME_DIR/pipewire-0` (owned by the user, peer checked with
  `SO_PEERCRED`, as `cast.c` does). WirePlumber's default access gives a same-uid client write permission. `pw-metadata`
  does the same today as any process of the user, so this adds no new capability to the session.
- No `admin.c` action and no command (`pw-metadata` is never executed).
- A user switch: each user has their own daemon, so their own mode.
- Turning it off writes `0` to both keys.

### 3.4 What the UI shows

In Settings → Sound, a "Low latency" section (and the same control in the Patchbay toolbar):

- **Buffer**: Standard / 256 / 128 / 64 frames (a `Segmented`). **Sample rate**: Automatic / 44.1 / 48 / 88.2 / 96 kHz.
- **The result, in numbers.** "128 frames at 48 kHz = 2.7 ms per cycle", plus "about 5–8 ms round trip". The round
  trip is two cycles plus the device's headroom and period, read from the driver node's properties (`api.alsa.period-size`,
  `api.alsa.headroom`). It's marked "estimate" until phase 5 reads the ports' `Latency` params.
- **What's really running.** The driver's current quantum and rate come from the `settings` metadata events
  (`clock.quantum`/`clock.rate` as PipeWire reports them back) and the driver node's `clock.quantum`. So a DAW that
  changed the buffer is shown ("Set by Ardour"), and the person's choice in `settings.json` doesn't silently disagree
  with the graph.
- **Xruns**: a counter per session (phase 5, from the profiler module's events; see section 9).
- **Warnings, in the section itself:**
  - *Battery.* A quantum of 64 wakes the sound graph 750 times a second, every playing app included. The mode shows the
    cost while on battery, and Power Saver offers to turn it off. It isn't turned off automatically (D12).
  - *Bluetooth output.* A2DP adds 150–250 ms whatever the buffer. Shown when the default output is Bluetooth.
  - *Virtual machine.* Disabled with an explanation when `cpu.vm.name` is set (core info), because of `vm.overrides`
    and `lordos-vm-audio.conf`.
  - *No real time for apps* (while D4 isn't built): "Apps may drop out below 256 frames while the desktop is busy."
  - *jackd installed* (see section 2).

### 3.5 Risks

- **Xruns** from clients without real time (section 1.4), from Bluetooth, and from USB cards with large periods. They
  are shown (the counter) and can be undone with one click (Standard).
- **CPU and battery:** more wakeups for every node in the graph, not only the DAW's.
- **Rate changes** make PipeWire reconfigure the driver (a click or a short gap), so the change applies only after a
  pause in playback or with a one-line notice.
- **Kernel preemption:** Debian's kernel is `PREEMPT_DYNAMIC` with the default mode. `preempt=full` or `threadirqs` on
  the command line would help at 64 frames, but that's a boot entry (root, `admin.c`). It's out of scope here (D8).

## 4. Why the Patchbay needs more than the PulseAudio protocol

The PulseAudio protocol has sinks, sources and their streams. It can **move** a stream to another device
(`move_sink_input`) but can't:

- link one port to another (the left output of a DAW to the right input of a recorder);
- fan out (one source to two apps at once);
- show or link JACK client ports, MIDI ports or the monitor ports of a single channel;
- create a null sink (module loading is off, `lordos-no-modules.conf`, and must stay off: docs/FIREWALL.md).

Real links need PipeWire's native protocol (`pipewire-0`): the registry (nodes, ports, links), `link-factory` to create
a link, `registry.destroy` to remove it, and the `adapter` factory for virtual devices.

## 5. Options for the native side

### (a) Extend LordOS's own client (recommended)

- **What exists.** `sec/pwguard.c` already implements the native protocol on the manager socket: framing (`send_msg`,
  `pwguard_dispatch`), a POD reader (`pwpod_struct_field`, `pwpod_int`, `pwpod_string`, `dict_get`), a POD builder
  (`pb_int`, `pb_str`, `pb_begin/end`), core hello, ping and pong, error and remove_id, the registry's `global` and
  `global_remove`, `registry.bind`, `registry.destroy` and `client.update_permissions`. It has passed review and
  shipped in several releases.
- **What's new.**
  - `core.create_object(factory, type, version, props, new_id)` (opcode 6). The props are a Dict, which on the wire is a
    Struct of an Int and string pairs, so only types that already exist.
  - `metadata.set_property(subject, key, type, value)` (opcode 1 on a bound `PipeWire:Interface:Metadata`) and the
    metadata's `property` event: Int and String only.
  - Optionally `link.info` and `node.info` to show a link's state (Int) and error (String).
  - Long, Id, Bool and a safe skip of Object PODs, only if phase 5 reads `Latency` params or profiler events.
- **Where.**
  - `server/src/sound/pwproto.{c,h}`: the codec, lifted out of `pwguard.c` unchanged, and fuzzed.
  - `server/src/sound/pwgraph.{c,h}`: a **second connection, on `pipewire-0`**, not on the manager socket. The guard stays
    small and keeps the only `update_permissions` code. The graph module has no permission-changing code at all. Its
    failure (a malformed message, full tables) only drops the graph view and is retried every 2 s, like `snd.c`. It
    never touches the guard.
  - `ui/js_sound.c`: `lord.sound.graph*` (section 7).
- **Cost.** About 1200–1600 lines of C plus tests. There is no new library and no new process. The protocol version is
  3, unchanged since PipeWire 0.3. The messages used are the same ones `pw-link` and `pw-cli create-node` send.
- **Tests.** A private PipeWire daemon, as `tests/screencast_test.c` does ("skipped: needs pipewire"):
  - create two null sinks, link them, check the link in the registry, destroy it;
  - set and read back `clock.force-quantum`;
  - the refusals of section 6.
  
  Also a fuzz of `pwproto` like `remote-fuzz`.

### (b) A sandboxed helper linking libpipewire

It would be modelled on `lord-screencast`: fd 3 channel, lord-server passes the connected socket, and
`sandbox_apply_helper`. It's weaker here:

- lord-screencast's safety comes from **lowering its own permissions** to read-only plus its own nodes. A patchbay helper
  needs link and create permission on every node, so the helper becomes the most powerful PipeWire client in the
  session. Every policy check (restrictions, taint, locked nodes) would still have to be done in lord-server before
  each request, so the helper adds no isolation that matters.
- It needs a new exception: a second binary linking `libpipewire-0.3`, where AGENTS.md says lord-screencast is "the
  **only**" one.
- It needs IPC message types, a checked reply format and version coupling to libpipewire. It's more code than (a).
- The only thing libpipewire would give for free is `pw_stream` for **per-port meters**. Section 7.5 gets those
  without a helper.

### (c) Other options considered

- **A WirePlumber Lua script** in the `lordos` package that applies links from a LordOS metadata object. It moves policy
  into Lua in each user's session manager, where we can't unit-test it with our suites, and it still needs a native
  client to write the metadata. Rejected.
- **Exec `pw-link`, `pw-metadata` or `pw-cli`.** Forbidden: lord-server never runs commands.
- **libjack inside lord-server** (patch as a JACK client). It adds a new library in lord-server, it only sees JACK-visible
  ports, and its callback needs real time. Rejected.
- **PulseAudio `move` only.** That's already done (Settings → Sound). It's kept and used by the Patchbay for the common
  case (section 7.2), but it can't do the rest.

## 6. Security

### 6.1 Who may link what

- **Only the person, only from the desktop.** `lord.sound.graph*` exists only in the desktop's own JS context (the
  theme and native apps, like `lord.portal.cast*`). It isn't offered through the broker (a `BOP_*` refusal), and it
  isn't declarable in an `.lpk` manifest. Isolated apps have no PipeWire access anyway.
- **Every request is checked in C** against lord-server's current registry view, never against ids JS remembers:
  - the port ids exist;
  - one is `out` and one is `in`;
  - both have the same media type (audio↔audio, UMP↔UMP);
  - the link doesn't already exist;
  - the request is under a rate limit;
  - the request isn't one of the refusals of 6.2.
- **Links the Patchbay creates** carry `object.linger = true` (they outlive lord-server, as `pw-link`'s do) and a
  property `lordos.patchbay = 1` (informational only, never trusted, since any client can set it). lord-server keeps its
  own list of the link ids it made.
- **Removing** a link: any audio or MIDI link, except the locked ones (6.2). For a normal app stream, the Patchbay
  turns "move this app to that output" into the PulseAudio `move` (WirePlumber honours and remembers it) instead of
  deleting WirePlumber's link, which WirePlumber would recreate.

### 6.2 Refused or locked (`pwgraph_link_allowed`, unit-tested)

1. **No video links.** Video nodes (cameras, LordOS Studio's camera, shared screens `lordos-screencast-*`) are shown
   read-only. A link from a shared screen to another client would leak the screen past the ScreenCast consent
   (AGENTS.md, lord-screencast "Don't widen those sets").
2. **No capture into a restricted app.** A link whose source is a capture node, or a tainted one (6.3), into any node
   of a client the guard holds as no-mic (or "unverified" while restricted apps run) is refused. The same is true for
   cameras and no-camera, though video is refused anyway.
3. **lord-server's own streams are locked:**
   - Machines' VM audio and microphone streams (`vmdisplay.c`; a VM's microphone has its own gate, `VD_MIC`);
   - the meter, spectrum and tap streams;
   - LordOS Studio's Noise Reduction internals (`lordos_voice_capture`, `_reference`, `_playback`), which Mic Mode owns
     (`withoutVoiceInternals` in `sdk/sound.js`; the model mirrors that list).
   
   They're shown only behind "Show system nodes", read-only.
4. **Another client's private nodes** that the guard hides from someone stay visible to lord-server. The Patchbay never
   links them into the client they are hidden from (that's rule 2, in general form).

### 6.3 The transitive capture taint (new rule in the guard)

Today the guard treats as capture only `Audio/Source*`, `Audio/Duplex` and `Video/Source` nodes, and as recording only
a link from one of them into a `Stream/Input/*` stream (`pwguard.c`, `on_global` for links). With cables, this becomes
possible:

`microphone → Virtual Cable 1 (an Audio/Sink) → a no-mic app records "Virtual Cable 1 monitor"`

The app gets microphone audio, and neither the restriction nor the indicator notices. Any unrestricted process can
already do this with `pw-link` today. The Patchbay makes it one drag. **Proposed (D6):**

- The guard tracks **every link between audio nodes** (not only capture → stream; the tables grow and stay fail-closed).
  It computes the set of nodes reachable from a capture node: the transitive closure, recomputed on every link
  global/remove, at most 1024 nodes.
- A tainted node counts as a capture node for the restrictions: it and its ports are hidden from no-mic clients, and
  a no-mic client's stream linked from it is destroyed. For the indicator, an app recording it is "using the
  microphone", named as usual.
- The guard keeps its own tables (it must not depend on the graph module's connection). The two only share the codec.
- **Virtual devices the Patchbay creates** are `Audio/Duplex` or `Audio/Source/Virtual` when they're meant to be
  recorded, so they're capture nodes from birth. A plain `Audio/Sink` cable is tainted only while a microphone feeds it.
- The taint also covers the existing case of a microphone linked to the speakers (monitoring): the speakers' monitor is
  hidden from no-mic apps while that link exists. That's correct, and nothing else changes.

### 6.4 Privacy indicators

- The capture indicator (`pwguard_on_use`, `sdk/capturestatus.jsx`) must light when a DAW records the microphone through
  **JACK input ports**. Today a recording is a link into a node whose `media.class` is `Stream/Input/Audio`
  (`pwguard_stream_flag`). Phase 0 reads the `media.class` that PipeWire's libjack gives a JACK client (Ardour,
  REAPER) with `pw-dump`. If it isn't `Stream/Input/Audio` (it may be a duplex class), the guard's stream flag and the
  indicator **miss it today**. The fix (a broader class match, or "any node of a non-daemon client with audio input
  ports linked from a capture or tainted node") is part of phase 3, whether or not the Patchbay ships.
- Meters on a microphone are lord-server's own streams. Like the Settings meter they don't show as an app recording,
  but the shell shows them under the app they're for ("Patchbay"), the rule the indicator already follows for
  lord-server's own streams.
- Patchbay links from a microphone into an app are named in the indicator by the **app**, not by "LordOS", because the
  app is what records.

### 6.5 Sandboxed apps' streams

- **Flatpak apps** (`pipewire.access.portal.app_id`, the guard's `fpid`): shown with the app's verified name. Links
  into them are allowed unless the app is restricted. Their own JACK ports appear like anyone's.
- **Restricted Linux apps:** the card shows a lock and "No microphone". Rule 2 applies, and the guard enforces it
  independently (permission 0 on capture and tainted nodes), so a bug in the Patchbay can't open it.
- **LordOS isolated apps** (`--app`) have no PipeWire socket. Their sound goes through lord-server and shows as
  lord-server's streams, under the app's name.

### 6.6 Scenes are security decisions

A saved scene can say "microphone → that app". If any app could write the file, it could make lord-server route the
microphone at the next login. So scenes live in **`settings.json`**, which is already on `fsops_protected` (D7). On
restore:

- an app is matched by its **verified identity** (the guard's `desktop:<id>`, `flatpak:<id>`, or
  `program:<realpath of exe>`), never by `application.name` alone;
- a link from a capture node into an app is restored only to that verified app, and never to an unverified client;
- refused links (6.2) are dropped, not retried.

## 7. The Patchbay

### 7.1 Host app and name (D1, D2)

**A new native app**, `apps/patchbay/`, with Settings → Sound gaining only the low-latency section and an "Open
Patchbay" row. A graph canvas doesn't fit Settings' list-and-rows layout, and pro users keep it open beside their DAW.
Suggested names (D1): **"Audio Patchbay"** (id `patchbay`, category `AudioVideo`, dock off by default). "Lord
Mixer" would promise faders and a mixing desk, which this isn't (yet).

Visual language: Machines' and Monitor's.

- A **sidebar** (`SideRow` from `apps/machines/kit.jsx`): Scenes, Devices, Apps, Virtual devices, each with state
  dots (`StateDot`: running, idle, suspended).
- A **toolbar** of `ToolPill`/`ToolGlyph`:
  - the scene picker;
  - the latency pill "128 · 48 kHz · 2.7 ms" (it opens the low-latency sheet);
  - the xrun counter (Monitor's red badge style);
  - "+ Virtual device";
  - filters for Audio, MIDI and Video;
  - zoom and fit;
  - "Show system nodes".
- **Sheets** (`Sheet`/`SheetHeader`) for creating a virtual device, saving a scene and a node's details.
- Dark surfaces from `usePal()`, Monitor's chart colours for meters.

### 7.2 Canvas

- **Nodes as cards.** A header has the icon, the name and a kind badge (Device, App, Virtual, JACK, MIDI). Ports are
  listed one per channel ("FL", "FR", `AUX0`…; a JACK port by its short name), outputs on one side and inputs on the
  other. Physical ports get a small jack glyph.
- **Grouping:**
  - a hardware card's sink, source and monitor ports form one card with sections;
  - an app's several streams are one card per app (by verified identity);
  - JACK clients get one card per client;
  - the ALSA MIDI bridge splits per MIDI device (`port.alias`).
- **Cables:** drag from an output port to an input port. Valid targets light up while dragging, and invalid ones are
  dimmed with the reason on hover ("No microphone for this app", "Video can't be connected"). Dropping on a card links
  channel by channel (FL→FL, FR→FR, or in order). Click a cable to select it, then Delete removes it. Right-click a
  port to disconnect all.
- **Colour by type.** Audio is the accent blue. MIDI (UMP) is orange. Video is green, read-only. A tainted path (a
  microphone's signal) gets a small mic glyph at the cable's midpoint, so the person sees where the microphone goes.
- **Drawing.** Cables are cubic Béziers. Drawing them in JS pixels (Monitor's `draw.js`) would repaint a whole buffer
  per drag frame, so a small native node **`<Cables>`** (`server/src/ui/cables.c`, like `<SoundWave>` in `wave.c`)
  takes a flat list of segments and colours. It draws anti-aliased curves and damages only their bounding boxes.
- **Layout.** Automatic: sources in the start column, apps and virtual devices in the middle, outputs in the end
  column, by kind. Positions can be moved by hand and are saved per scene. They're stored in logical units, in LTR
  coordinates (see RTL).
- **Pure model** `sdk/patchbaymodel.js` (node-tested, like `sdk/soundwavemodel.js`): grouping, kinds, port pairing on
  drop, refusals mirrored for the UI (the C check is the real one), scene matching, auto layout and the mirror for RTL.

### 7.3 Virtual devices

"+ Virtual device" offers:

- **Virtual Cable** — a stereo `support.null-audio-sink`, `media.class = Audio/Duplex`. Apps can play into it and
  record from it, and it appears in every app's device lists. Named "Virtual Cable 1", 2…, renamable.
- **Virtual Microphone** — `Audio/Source/Virtual`. For example, the DAW's master into a video call.
- **Virtual Output** — `Audio/Sink`. For example, send one app's sound to a recorder without hearing it.
- The channel count (1, 2, 4 or 8) is chosen in the sheet.

They're created with `core.create_object("adapter", "PipeWire:Interface:Node", 3, {factory.name=support.null-audio-sink,
node.name=lordos.virtual.<n>, node.description=…, media.class=…, audio.position=…, object.linger=false})`.
`object.linger = false` ties them to lord-server's connection. They never outlive the session. They're recreated
from `settings.json` (`sound.virtualDevices`) at login and on reconnection, and links to them are restored from the
scene. Volume and mute work through the existing `lord.sound.setVolume` (they're sinks and sources to pipewire-pulse).
There's a limit of 16 per session.

A **loopback** (a source into a sink with its own volume or delay) is a module, not a factory, so it isn't offered.
Fan-out links and a Virtual Cable with a volume cover the same uses.

### 7.4 Scenes

- A scene is a named set of links plus the virtual devices it needs, plus card positions. "Save scene", "Apply",
  "Apply automatically when these apps are running".
- Restore: when a node appears (registry `global`), the scene's pending links whose two ends are now present are
  created, matched as in 6.6. They're matched by `node.name` and `port.name` for devices (stable across boots for
  ALSA), and by verified app identity plus port name for apps and JACK clients.
- At most one scene is automatic at a time. A conflict with WirePlumber's own link (an app's default output) is solved
  with `move` first, then extra links.
- Stored in `settings.json` (`sound.scenes`), up to 32 scenes of 256 links.

### 7.5 Level meters

- **Per node and per channel**, while the Patchbay window is visible: a pulse record stream (`snd.c`, like the
  Settings meter) of a sink's monitor, a source, or one app (`direct_on_input`, as the sound wave does), opened with N
  channels instead of 1, with a per-channel peak in C. No samples go to JS, only levels at about 20 Hz.
- **For ports pulse doesn't show** (JACK clients, a single port): a hidden **tap sink** (a null sink lord-server
  creates, `node.name = lordos.tap.<n>`, never listed). lord-server links the port to it and records the tap's monitor
  through pulse. There's no helper and no new library. Taps exist only while the window shows that card, at most 8
  at a time.
- Taps on a microphone are capture: see 6.4 for the indicator. The guard sees them as tainted (correct: lord-server's
  own, hidden like the meter).
- Meters pause when the window is hidden or minimised, and when the screen locks.

### 7.6 MIDI

- UMP ports (`format.dsp = "32 bit raw UMP"` in PipeWire 1.4, `"8 bit raw midi"` before) are shown in orange. Links work
  the same through `link-factory`. Hardware MIDI comes from the ALSA sequencer bridge. JACK MIDI ports of DAWs are
  UMP ports of their nodes.
- An activity dot per MIDI port is phase 5+ (it needs reading control buffers, which would be a native stream: left
  out).
- MIDI isn't capture, so no indicator applies.

### 7.7 Per display, RTL, i18n

- **Per display:** the Patchbay is a normal window and has no per-monitor option, so the per-display rule (options keyed
  by connector, in the SDK, for every theme) doesn't apply. The `<Cables>` node draws in logical units, so HiDPI and
  mixed DPI work as the rest of the UI does.
- **Right to left:**
  - signal flows from the start side to the end side, so in Arabic or Hebrew outputs are on the right;
  - the model lays out in LTR coordinates and mirrors once (x' = width − x) for drawing and hit testing;
  - positions are stored in LTR coordinates, so a language switch keeps the layout;
  - card labels use `textAlign: 'start'/'end'`;
  - the canvas and the meters handle `direction()` themselves (they use the pointer's x).
  
  The rename field of a virtual device calls `ime.attach`/`ime.detach`.
- **i18n:** every text is `t('patchbay.*')` and `t('settings.sound.latency.*')` in `assets/locales/{en,es,pt}/` and every
  other UI language (the all-languages rule). Device and app names come from PipeWire and aren't translated. Numbers and
  units use the locale's formatting ("2,7 ms" in Spanish and Portuguese).

## 8. LordOS Studio and the capture indicator

- **Studio's Noise Reduction** (`lordos_voice_isolation`, an `Audio/Source`) is a microphone card in the Patchbay,
  named "LordOS Noise Reduction". A DAW can record it like any microphone. Its internals are locked (6.2, rule 3).
  Mic Mode stays the only place that rewires it.
- **Studio's camera** (v4l2loopback today, a PipeWire `Video/Source` in Studio phase 4, E-S7) is shown read-only as
  video.
- **Studio's "Virtual Microphone" idea** is covered by the Patchbay's Virtual Microphone (7.3): route a DAW, a
  soundboard or Studio's processed voice into calls. If Studio later gets a voice-effects chain, it appears as a node
  here, with no special case.
- **Capture indicator:** the Patchbay changes nothing in how the indicator names apps (`appid_of_lineage`,
  `pwguard_sandbox_pick`). It extends what counts as recording: JACK inputs (6.4) and tainted nodes (6.3). It also shows
  in the Patchbay itself which cables carry a microphone.

## 9. Phases and effort (wall-clock agent-hours)

| Phase | What | Agent-hours | Parallel with |
|---|---|---|---|
| **0. Verify** | On the dev VM (never this PC's config): install `pipewire-jack` and `ardour`, `audacity`, `lmms`; Flathub REAPER, Bitwig and Ardour if the Store offers them. `pw-dump` of JACK clients (their `media.class`, rule 6.4). Thread policy of a JACK client (`chrt -p`). Xruns at 256, 128 and 64 with the desktop busy (`pw-top`). Check what Ardour's Debian package Recommends. Record every package in `docs/VM-SETUP.md`. | 3–4 | — |
| **1. JACK + low latency** | Package lists (Recommends, ISO, Pi, install.sh), `lordos-pipewire-jack.conf` and the postinst `ldconfig`; `pwproto.c` lifted from `pwguard.c` (no change in behaviour, `pwguard-test` still passes) plus fuzz; `pwgraph.c`: connection, metadata bind, `set_property`, events; `lord.sound.latency()`/`setLatency()`; `settings.json` key and `MIGRATIONS` entry; Settings → Sound section with warnings; `sound-cli latency`; tests with a private daemon | 10–12 | 2 (after its design) |
| **2. Real time for apps** (if D4-a) | polkit rule, its tests (a JACK client thread gets `SCHED_FIFO` ≤ 20 through rtkit; lord-server's rlimit still 0), AGENTS.md entry; D4-b (Realtime portal) only if approved | 4–6 | 1 |
| **3. Graph and security** | Registry model in `pwgraph.c` (nodes, ports, links, clients, verified identity shared with the guard); link create and destroy; `pwgraph_link_allowed` with unit tests; guard: JACK input classification (6.4) and the transitive taint (6.3), `pwguard-test` cases, `tests/fwlinux/mic.sh` extended with a cable | 12–14 | 4 |
| **4. Patchbay app** | `apps/patchbay/` (Machines' kit), `sdk/patchbaymodel.js` and tests, `<Cables>` node (`ui/cables.c`, `engine-test` damage cases), drag to link, refusal reasons, RTL mirror, i18n in every language, `web/src/apps.html` and icon | 14–16 | 3 (against a mock graph first) |
| **5. Virtual devices, scenes, meters, MIDI** | `adapter` null sinks, `sound.virtualDevices`; scenes and restore by verified identity; per-channel pulse meters and tap sinks; MIDI colours; xrun counter (profiler events: Object POD skip); Pro Audio profile for non-Bluetooth cards (`sndcard.c`) | 10–12 | 4 |
| **6. End to end and docs** | VM e2e (`tools/vm/e2e/`): a JACK client linked by drag, a scene restored after login, a no-mic app denied a cable, the indicator lit by a JACK recording; real screenshots; `docs/SOUND.md` sections; AGENTS.md entries; CHANGELOG, paper, features, FAQ in en/es/pt; site build | 5–6 | — |
| **Total** | | **≈ 60–75** | critical path ≈ **25–30 h** wall clock with 3 agents |

A first useful release could be phases 0, 1, 2 and 3 plus a minimal 4: JACK and low latency for everyone, the Patchbay
with links. Phase 5 can follow in the next release.

## 10. Decisions for the maintainer

| # | Decision | Recommendation |
|---|---|---|
| **D1** | Name and id of the app | "Audio Patchbay", id `patchbay`. Keep "Lord Mixer" for a later faders view. |
| **D2** | Where it lives | A new native app. Settings → Sound gets only the low-latency section and an "Open Patchbay" row. |
| **D3** | Packages | `pipewire-jack` in `lordos`'s Recommends, on the ISO, the Pi image and `install.sh`. Ship `/etc/ld.so.conf.d/lordos-pipewire-jack.conf` so PipeWire's libjack is the system's. Never `jackd2`. |
| **D4** | Real time for app threads | D4-a: a polkit rule letting rtkit grant bounded real time (its own caps, ≤ 20) to LordOS session users in the `pipewire` group with no seat. lord-server's hard `RLIMIT_RTPRIO = 0` stays. D4-b (Realtime portal for Flatpak) after it. **New exception.** |
| **D5** | Native protocol for the graph | Option (a): a second native connection in lord-server (`sound/pwgraph.c` on `pipewire-0`, codec shared with the guard) that may write the `settings` metadata (`clock.force-quantum`, `clock.force-rate` only), create links (`link-factory`), destroy links and create null sinks (`adapter` with `support.null-audio-sink` only). No other factory, metadata key or module. **New AGENTS.md entry**, no new library or helper. |
| **D6** | The guard's transitive capture taint and JACK input classification | Approve both. It fixes a gap that exists today with `pw-link`, and it's needed before cables ship. |
| **D7** | Where scenes and virtual devices are stored | `settings.json` (already protected). No new file. |
| **D8** | Kernel `preempt=full` / `threadirqs` | Not now. Measure in phase 0. If 64 frames needs it, it's a later closed `admin.c` action. |
| **D9** | Video in the Patchbay | Shown read-only, never linked. |
| **D10** | Per-port meters | Pulse streams plus hidden tap sinks in lord-server. No libpipewire helper. |
| **D11** | Locked nodes | lord-server's own streams (Machines, meters, taps, the sound wave), Studio's Noise Reduction internals and shared screens: read-only. |
| **D12** | Battery behaviour | Off by default. A warning on battery, and an offer from Power Saver, never an automatic change. |
| **D13** | Default of the mode | "Standard" (no forced quantum) for everyone. The mode is opt-in per user. |
