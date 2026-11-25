# Next plans

Everything the maintainer has asked for that isn't released yet, in one place, so nothing is lost between sessions.
Each item says where its design or code lives and what is still open. Estimates are wall-clock hours at the project's
pace (parallel agents plus integration and tests), not person-days. Kept up to date with every release; items move to
`ROADMAP.md`'s release sections when they ship.

Last updated: 2026-11-25, after 0.8.9.6.1-beta.

## 0.8.9.6.2-beta (in progress)

| Item | State | Where |
|---|---|---|
| **Toolkit audit:** `lordos-testbench --toolkits` scores GTK 3, GTK 4, Qt 5, Qt 6 (Wayland and X11) and plain X11 from 0 to 100 % over the 48 Wayland globals, plus a global score and a toolkit × protocol matrix. A native installed command; LordOS gains no GTK or Qt dependency (Python harnesses that run only when the toolkit's bindings are already installed). | Being built (workflow `toolkit-audit`) | branches `feat/toolkit-audit`, `feat/ta-*`; `docs/TOOLKIT-AUDIT.md` when merged |
| **Toolkit audit, visible mode:** the test bench's "Frameworks" screen and Settings → Hardware report show each test window doing its steps on screen, with ✓/✗ live; `--show` in the terminal. | After the audit workflow | — |
| **Hardware report:** optional "framework compatibility" section with those scores, validated, labelled (`toolkit:<name>-<backend>-fail`) and kept in the signed snapshot as an optional field (format 1 unchanged). | In the audit workflow | — |
| **#250** settings and clipboard saves off the interface's thread (HDD freezes) | Done | `fix/issue-250`, merged in `test/integration-08962` |
| **#251** lord-server raises its open-files limit; apps get 1024 back before exec | Done | `fix/issue-251`, merged in `test/integration-08962` |
| **#252** Screenshots: each display's capture, thumbnail and editor stay on that display | Done; needs a two-monitor look on real hardware | `fix/issue-252`, merged in `test/integration-08962` |

## Next version (after 0.8.9.6.2)

### Desktop icons in every theme — built, not released

- **What:** the Desktop folder's files, optional places (Home, Trash, drives) and app launchers on the desktop of Flow,
  Classic, Workspaces and Celeste; Files' selection, rename (F2, Enter, slow click), menus, clipboard and Trash; drag and
  drop with Files and Linux apps (a Thunderbird message dropped on the desktop is saved as `.eml`, the last case of
  #188); the read-only `lord.fs.watch`.
- **State:** built and integrated on `feat/desktop-icons` (worktree `di-integ`), security review done (5 issues fixed),
  `make test` 331/0, headless scenes in the four themes in English and Arabic.
- **Open:** "Add to Desktop" in each theme's app launcher; the VM 127 check with a real Thunderbird drop; the
  shortcut arrow's corner in right-to-left; paper and site.
- **Design:** `docs/drafts/DESKTOP-ICONS.md`.

### Remote desktop (port 5673): improvements 2 to 5

Improvement 1 (VA-API on the compositor's GPU, one frame in flight, rate and colour) shipped in 0.8.9.6.1.

| # | Change | Expected gain | Effort |
|---|---|---|---|
| 2 | RTP `playout-delay` (min 0, max 0): browsers hold no frames | 15–60 ms less click-to-pixel in Chrome and Edge | ~1 h |
| 3 | GPU path: read back only the damaged region, asynchronously (fence fd) | lord-server CPU while watched drops sharply, above all on the Pi | ~2 h |
| 4 | Damage into the encoder: convert only changed rects to YUV, x264 `mb_info` | Pi 5: from 13–17 ms per frame to a few ms | ~2 h |
| 5 | Packet pacing, RTT from receiver reports, keyframe size cap | Fewer stalls and freezes on Wi-Fi | ~1–2 h |

Decisions still open: D1 zero copy (dmabuf + sync_file fds into lord-media, a new kind of helper input), D3 a GPU
capture mode for protected windows, D4 Constrained High profile, D5 libva directly, D6 a display picker for 5673.
Also measured in 0.8.9.6.1: on this PC VA-API caps 1080p near 65 fps and adds ~8 ms per frame against libx264 on the
i9; worth a "prefer CPU encoder when it is faster" rule. Design: `docs/drafts/REMOTE-5673-OPTIMIZATION.md`.

### Lord Desk (`lordos-desk`)

- **What:** a native, LordOS-exclusive remote-desktop app on the go-link Desk network (signalhub, TURN, 9-digit codes,
  links). It is 100 % compatible, unchanged, with the go-link Desk clients: iOS and iPadOS (App Store), Android and the
  desk.go-link.org web viewer. The UI is in the style of Machines. It shares the capture and encode pipeline with 5673,
  and its About says it uses the go-link network.
- **Plan:** grow `server/src/remote/rtc.c` into a shared `server/src/rtc/` (full ICE agent, SDP offer, data channels,
  TWCC). A sandboxed network helper `lord-desk-net` handles the network; picture, sound and input go through the
  screen-sharing API. libjuice is only a fallback for ICE.
- **Before code:** the decisions:
  - the WebRTC stack;
  - the helper and its AGENTS.md entries;
  - the screen-share prompt;
  - unattended access and where the device key lives;
  - the go-link attribution text;
  - the end of the `go-link-desk-lordos` port (import its `device.json`).

  Also first: push go-link's `feat/lordos-app` and `feat/lordos-build`, which exist only on the maintainer's machine.
- **Depends on:** 5673 improvements 1 (done) and 3.
- **Effort:** a few days. The real wait is the tests with the iPhone and iPad apps.
- **Design:** `docs/drafts/NATIVE-REMOTE-APP.md`.

### Pro audio: low latency, JACK and a patchbay

- **What:**
  - a "low-latency audio" switch in Settings → Sound (PipeWire's quantum and rate, showing the resulting ms);
  - JACK for DAWs (Ardour, REAPER, Bitwig, LMMS) through `pipewire-jack`;
  - a native **patchbay** app with virtual cables between apps and devices: nodes as cards, ports per channel,
    drag a cable from an output to an input, audio/MIDI/video colours, virtual cables ("Virtual Cable 1"), saved scenes
    that reconnect when apps come back, level meters per port;
  - integration with LordOS Studio's virtual camera and microphone.
- **Key technical point:** the PulseAudio protocol LordOS speaks today can't link arbitrary ports. The patchbay needs
  PipeWire's native protocol, either in LordOS's own C client or in a sandboxed helper (a new exception). A rule is
  needed so that no one can divert the microphone without the capture indicator showing it.
- **Design:** `docs/drafts/PRO-AUDIO.md` (being written; branch `docs/pro-audio`).

### Community themes: a Claude Code plugin, installing and approving themes, app skins

- **What:**
  - a Claude Code plugin (`lordos-theme-kit`, its own repository) with skills, the theme docs and the Wayland tables,
    to create, check, screenshot and package themes, and publish them as an issue;
  - installing community themes on a normal LordOS (the missing security piece, THEMES-PLAN.md stage 2);
  - approved themes get a star in a `LordOS-themes` repository, like LordOS-wallpapers, and show as "Verified";
  - app skins, up to Files reshaped as the XP Explorer.
- **Rule:** we take ideas and build our own; code only with a license that allows it, credited.
- **Design:** `docs/drafts/COMMUNITY-THEMES.md`. To decide after 0.8.9.6.2.

### Smaller items

- **NVIDIA:** `strace` of `lord-nvgpu` on real NVIDIA hardware, and reports from the testers asked in #235, #224 and
  #157 (Monitor → GPU → Copy report). Any syscall or ioctl they need goes through review before being allowed.
- **go-link Desk port** (until Lord Desk replaces it): `Depends: lordos (>= 0.8.9.6~)`, one version for both builds,
  `Conflicts`/`Replaces: go-link-desk`, a camera picker (LordOS Studio is now in the camera list), a notice when a
  protected password field drops the visitor's keys, the autostart toggle. Store placement and the go-link author key
  are the maintainer's decisions.
- **Hardware page:** done in 0.8.9.6.1 time (16 reports, board names). New reports go into the signed snapshot with
  `sign-hwsnapshot.sh` as they arrive.
- **Issues waiting for their reporters:** #187 (doesn't start after an update), #227 (MediaTek Wi-Fi on the live ISO,
  fixed by the next ISO), #241 (iCloud calendar selection, a feature), #250/#251 (follow-up data asked).
