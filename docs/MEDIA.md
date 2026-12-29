# Media: Photos, Player, Screenshots, Camera and Recorder (M9)

Five preinstalled native LordOS apps, plus a sandboxed helper, `lord-media`. It is the only LordOS
program that links FFmpeg, and only to decode and encode. The player, audio/video sync, the
interface and compositing are our own.

| App | id | What it does |
|---|---|---|
| **Photos** | `photos` | Photo library of the pictures folder (XDG, `~/Pictures` in English) with thumbnails and a viewer: zoom, panning, rotation, full screen, slideshow, animated GIF and basic editing (crop, rotate, brightness and contrast) saved as a copy; **Move to Trash** (0.8.8.8, GitHub #119) from the File menu, a right click on a thumbnail, the viewer's toolbar or Delete / ❖⌫, on one picture or a selection (❖-click, Shift-click, ❖A); a picture in a cloud account is deleted there after asking, as in Files (`apps/photos/trash.js`); an image dragged from Files opens with the other images in its folder, several become the viewer's list (0.8.8.8) |
| **Player** | `player` | Video with synced audio, time bar, volume, `.srt` and in-track subtitles, full screen, picture in picture; music library by artist and album with covers, queue, shuffle and repeat; media keys and the Control Center; music and videos dragged from Files play right away, a folder adds its music and videos in name order, and with ⌥ held they go to the end of the queue (0.8.8.8) |
| **Screenshots** | `screenshots` | Screen (a file per display), window or area on any display (crosshair, magnifier with the pixel's color; C copies it), a color picker, copy the text in an area (T, OCR in the sandboxed `lord-ocr` helper; Transcribe Ⓣ in the editor, on any picture), timer, to the clipboard or to `~/Pictures/Screenshots`, floating thumbnail and annotation editor (arrow, box, text, blur); record the screen to MP4 with optional microphone |
| **Camera** | `camera` | V4L2 preview, JPEG photo, H.264 + AAC video, mirror, choose camera |
| **Recorder** | `recorder` | Record the microphone, waveform, list, rename, trim and export to Opus, MP3 or WAV |

The names are generic and the icons are our own, drawn with nodes like those of the other apps.
We took the way the apps of popular desktop systems work, never their logos or their design.

## Screenshots (VM 119, real lord-server, Proxmox `screendump`)

| | |
|---|---|
| ![photo library](photos-library.png) | ![avif](photos-avif.png) |
| Photo library: thumbnails made by lord-media (PNG, JPEG, WebP, BMP, HEIC, AVIF and GIF) | Viewer with an AVIF |
| ![zoom](photos-zoom.png) | ![edit](photos-edit.png) |
| Rotated 90° and at 150 % | Editing: crop, brightness and contrast live; "Save as copy" |
| ![albums](music-albums.png) | ![playing](music-now-playing.png) |
| Music library by album, with covers from the tags | Playing: queue, shuffle and repeat |
| ![control center](media-control-center.png) | ![video](video-subtitles.png) |
| The Control Center with what's playing | A 1080p video with `.srt` subtitles |
| ![mkv](video-subtitles-mkv.png) | ![full screen](video-fullscreen.png) |
| Subtitles from an MKV's track | Full screen |
| ![picture in picture](video-picture-in-picture.png) | ![open with](media-open-with.png) |
| Picture in picture over Files | Files: video thumbnails and "Open with → Player" |
| ![panel](screenshots-panel.png) | ![permission](screenshots-permission.png) |
| The old Screenshots panel (❖⇧5; now a floating toolbar, picture to be retaken) | The system asks for the screen permission the first time |
| ![area](screenshots-area.png) | ![annotate](screenshots-annotate.png) |
| Capturing an area over the frozen screen | Editor: arrow, box, blur and text, at full resolution |
| ![recording](screen-recording-in-progress.png) | ![frame](screen-recording-frame.png) |
| Recording the screen (orange microphone indicator) | A frame of the recorded MP4: protected Notes comes out black |
| ![camera](camera.png) | ![recorder](recorder-recording.png) |
| Camera (v4l2loopback test pattern; see "Tests"), with mirror and the green dot | Recorder: live level |
| ![waveform](recorder.png) | ![trim](recorder-trim.png) |
| The recording with its waveform | Trim and export |
| ![rtl](media-rtl.png) | |
| The Player in Arabic (right to left) | |

### Protected windows

| On screen | In the screenshot | On remote desktop |
|---|---|---|
| ![screen](protected-window-screen.png) | ![screenshot](protected-window-capture.png) | ![remote](protected-window-remote.png) |
| Calculator, opened protected, looks normal on the display | The screenshot: the protected fill with its lock and label, Notes beside it as shown | What `media_composed` hands the remote desktop, the screen-sharing API and a recording |

The same windows are the fill when a Linux app shares a screen or a window through the ScreenCast portal (0.8.8.8, see
"Sharing a screen or a window with a Linux app" below). Up to 0.8.9.5 the fill was black. Pictures from
`tests/protected_headless.sh` (headless, 2026-11-23); every path is listed in [PRIVACY.md](PRIVACY.md), "Protected windows".

### The markup editor on any picture (0.8.8.4, issue #30)

| | |
|---|---|
| ![redact](markup-redact.png) | ![crop](markup-crop.png) |
| Opened from Photos (**Markup**): Pixelate over the executable and command line, Redact (solid fill) over the PID and the user, an arrow and text | **Crop**: a free rectangle drawn around the dialog, with corner handles; the presets Free, Original, Square, 16:9 and 4:3 are in the bar |
| ![photos](photos-edit-crop-size.png) | ![files](files-quick-preview-markup.png) |
| Photos → Edit: a 16:9 crop resized by its corner and moved, Size 640 × 360 with Keep proportions; the saved copy was 640 × 360 | Files' Quick Preview (Space) has **Markup** for pictures |

- **Where it lives:** `apps/screenshots/editor.jsx` (the editor), `sdk/imageeditmodel.js` (rectangles, presets, sizes,
  save names; `server/tests/imageedit_model_test.mjs`), `server/src/media/imgops.c` (resize, quarter turns, solid fill,
  pixelate; `build/imgops-test`). `openMarkup(path)` in `sdk/media.js` opens it from Photos and Files.
- **Pixels stay in lord-server:** a file is decoded by lord-media (`media.image`), copied into a capture source
  (`media.crop` of the whole picture) and turned upright by its orientation tag (`media.rotate`). Each crop, resize or
  turn makes a new source from the annotated picture, so undo goes back over the annotations and then over the last six
  steps. The new calls (`resize`, `rotate`) take only an id and whole numbers, checked in C (sides 1..8192, turns -3..3);
  the annotations' `fill` and `pixelate` take only coordinates, clamped and finite.
- **Saving uses the existing paths:** `media.saveImage` (lord-media encodes PNG or JPEG into a new file that never
  replaces another), then, for **Save** over a PNG or JPEG, `lord.fs.trash` on the previous version and `lord.fs.rename`
  of the new one into its place. Nothing new can write files or run commands.
- **Transparency:** captures are opaque; a picture opened with an alpha channel keeps it through the annotations
  (premultiplied "over"), crops, resizes and turns, is drawn as transparent in the editor, and is saved as RGBA PNG.
- **Photos → Edit's Size** is a new `width`/`height` for `media.edit`: lord-media scales the cropped picture
  (`lm_to_bgra`) before encoding, at the full resolution of the file.
- **Tested on VM 116** (isolated headless session, 2026-11-05): a capture cropped to 16:9 and saved in place (1280 × 720,
  the original in the Trash); a 1280 × 800 PNG cropped to 619 × 617, resized to 400 × 399 and saved in place and as a
  copy; a JPEG turned and saved in place as a 941 × 1672 JPEG; a transparent PNG redacted and saved as a copy (the
  corners still alpha 0); a WebP saved as a PNG copy (1600 × 1065); a GIF opened from Files; a JPEG with orientation 6
  shown upright.

## Architecture

```
 apps (React)  Photos · Player · Screenshots · Camera · Recorder
      │         <MediaView media={id}/> · sdk/media.js (media, usePlayer, nowPlaying)
      ▼
 lord-server   ui/js_media.c (lord.media, validation and permissions)
      │        media/media.c   helpers, jobs, thumbnails, paths
      │        media/mview.c   draws the media node (direct copy, zoom, rotation, mipmaps)
      │        media/capture.c screenshots, recording, remote desktop, protected windows
      │        media/maudio.c  PipeWire streams for media (playback and recording)
      │        media/annot.c   annotations
      │   SEQPACKET socket + fds (media/proto.h)   shared memory (frames, audio)
      ▼
 lord-media    media/helper/*  (FFmpeg + libva; sandbox; no network or files)
```

### Network streams: `lord-stream` (0.8.8.10)

Cameras, streams and TV channels for the desktop's **Video** widget and the Player's **Streams** (maintainer's approval
2026-11-16). `lord-media` keeps no network at all; a second binary does this one job.

- **What it is:** lord-media's own player (`helper/lm_play.c`) built with `LM_NET` as `lord-stream`, plus the M3U
  reader (`media/stream/ls_m3u.c`). It refuses every other job. lord-server launches it like lord-media
  (`media_spawn_stream`: fixed path next to lord-server, no arguments, `LANG` only, the socket on fd 3).
- **Addresses** (`media/streamurl.c`, `tests/streamurl_test.c`, checked in lord-server and again in the helper):
  `rtsp`, `rtsps`, `rtmp`, `rtmps`, `rtmpt`, `srt`, `rtp`, `udp`, `http`, `https` (HLS, DASH, MPEG-TS, MJPEG), printable
  ASCII without spaces, quotes, `|` or backslashes, at most 2048 bytes. FFmpeg's `protocol_whitelist` is the
  network-only list (`STREAM_FF_PROTOCOLS`): never `file:`, `pipe:`, `concat:` or `data:`.
- **Sandbox:** the helpers' one (`sandbox_apply_helper`) with `network = 1`: socket(2) only for AF_INET/AF_INET6,
  plus connect, bind (UDP: RTP ports, multicast) and sendmmsg/recvmmsg (glibc's resolver); never AF_UNIX, netlink or
  socketpair; no exec or fork; read-only the system's libraries and what name resolution and TLS read
  (`/etc/resolv.conf`, `/etc/hosts`, `/etc/nsswitch.conf`, `/etc/ssl`…). It runs in `lordos-net-streams.scope`, the
  firewall app **`lordos:streams`** ("Cameras & TV" in Monitor → Network). `build/sandbox-test helper-net`.
- **Never stuck:** every open and read is bounded (20 s to open, 6 s without data on a live stream; an
  `interrupt_callback` also ends a read when lord-server stops it). A live stream that ends was lost: the helper says
  `media.streamLost` and exits; the desktop shows Reconnecting and starts a new one after 1, 2, 4… 30 s
  (`sdk/streams.jsx` `useStream`, `sdk/streammodel.js`). A wrong address or password stays failed. A live stream
  without sound follows its frames' timing (bursts of segments are not dropped as late); an address with a duration
  (a film over HLS) seeks and ends like a file.
- **TLS (0.8.9):** https, HLS and DASH over https, rtmps and https M3U lists check the server's certificate against
  the system's CAs (`/etc/ssl/certs/ca-certificates.crt`) and its host name (`lm_tls_verify` in `helper/lm_io.c`:
  `tls_verify=1` and `ca_file` on the first open and, through the context's `io_open`, on every nested one, since
  FFmpeg's demuxers don't pass those options on to playlists, segments and keys). FFmpeg checks nothing unless asked,
  so before 0.8.9 any server was accepted (Claude Security). A self-signed server now fails with
  `media.streamCannotOpen`. **rtsps is the exception:** FFmpeg 7.1's RTSP demuxer opens its `tls://` connection with no
  options at all, so its certificate can't be checked; an rtsps camera is encrypted against someone listening but not
  protected from someone in the middle, the same as plain rtsp. Checked with `build/lordstream-e2e`: a self-signed
  https list is refused ("Peer certificate failed verification"), a public https list and a public HLS stream work.
- **The form (0.8.10):** the address is asked for in three fields, Address, User and Password (hidden), in the
  Player and in the widget (`sdk/streamfields.jsx`). An address pasted or typed with `user:password@` is split into
  them by itself (`sdk/streammodel.js` `typedAddress`: the credentials end at the last `@` of the host part, are
  percent-decoded, and are percent-encoded again when the address is put together to play). An address is never shown
  with credentials (`shownAddress`): not under the picture, in the saved list, in a list's channels or as the title.
- **Passwords:** an address may carry `user:password@`; the desktop keeps the address without it and the password in
  the keyring (Passwords, owner `player`, service `stream:<scheme>://<host:port>`), and puts it back only inside the
  job's parameters. Nothing writes it to settings.json, a file or a command line.
- **M3U lists:** an http(s) list is read by lord-stream (at most 4 MB and 5000 channels, parsed in the sandbox) and its
  channels reach JS rebuilt by lord-server (`m3u_result`: each address checked again); a list file in the home folder
  is parsed in JS by the same rules (`parseM3U`).
- **Checked** with `build/lordstream-e2e` against local servers made with FFmpeg (HLS, DASH, SRT, UDP, RTP,
  HTTP MPEG-TS, MJPEG, RTMP), an http M3U list, a public HTTPS HLS stream (DNS and TLS in the sandbox), and RTSP from
  a webcam served by VLC on 127.0.0.1 (VLC refuses RTSP over TCP, so lord-stream falls back to UDP by itself; a camera
  starts with a 1 s analysis, the first frame in about 4 s there; stopping VLC was noticed within a second). Not yet:
  ONVIF discovery; NDI (closed SDK: not possible).

### LordOS Studio: `lord-studio` (since 0.8.9.5, phases 0 and 1)

The camera's effects (docs/CAMERA-STUDIO-PLAN.md): background blur, a background picture and the mirror, for every
LordOS app that picks the "LordOS Studio" camera in `lord.media.cameras()` (device `studio`; isolated apps through
`BOP_CAMERA`). Opening it starts **`lord-studio`**, lord-media's camera job built with `LM_STUDIO`
(`server/src/media/studio/`): the same `MK_CAMERA` ring, photo, video and companion link, with each decoded picture
passed through the pipeline first (`stcam.c` → `stfx.c`).

- **Fds only**, all opened by lord-server (`media/mstudio.c`): the real camera the person chose in the popover (kept by
  its USB bus id), the render node, the segmenter's model (`assets/studio/models/`, SHA-256 checked against
  `studio/models.h`) and, with `MM_STUDIO_BG`, a background picture that the helper decodes itself. The effects travel
  as numbers (`MM_STUDIO`: mode, blur, mirror) to every running source at once; `MM_STUDIO_STATS` comes back once a
  second (frames, the segmenter's and the composite's µs, GPU or not).
- **The pipeline**: one pass over the frame for the guide grid (a quarter of the frame) and the segmenter's 256×144 input;
  MediaPipe's Selfie Segmenter on our own inference (`nn.c`); temporal smoothing; the fast guided filter; a blur that
  keeps the person's pixels out of the background, or a picture fitted to cover; the composite on the GPU (GLES 3 on
  the render node, like lord-bench) or on the CPU. Measured numbers: docs/CAMERA-STUDIO-PLAN.md 3.3 (720p: about
  11 ms a frame with an RX 580, 17 ms on the CPU).
- **The popover**: `sdk/studio.jsx`, from the camera capture item's "Video effects" (`sdk/capturestatus.jsx`).
- **Tests**: `build/studio-nn-test`, `build/studio-test`, `tests/studio_model_test.mjs` (`make test`),
  `build/studio-helper-test` (`make test-full`), `tests/studio_headless.sh` (screenshots, no camera opened).
- **Phase 2, the loopback** (with the optional `lordos-studio-camera` package; docs/CAMERA-STUDIO-PLAN.md 11.2): one
  more lord-studio per session with `loopback=1` (`stcam_hub`): fds = render node, model and `/dev/video50`; the idle
  card at 1 fps with no camera, the real camera only by `MM_STUDIO_CAM` while a reader streams (`MM_STUDIO_READERS`,
  from v4l2loopback's client-usage event) or the popover previews it; YUYV out with `write()`. LordOS apps that choose
  "LordOS Studio" then read the device through lord-media like any camera, so one lord-studio serves them all.
  `build/studio-hub-test` and `tests/studio_package_test.sh` (`make test`).

### The `lord-media` helper

- **How it's launched:** lord-server launches it on demand (`media_spawn`), with a fixed path:
  `<lord-server folder>/lord-media`, which must be owned by root or the user and not writable by
  others. It takes no arguments, the environment is minimal and the socket goes on fd 3. There is
  one per player, camera or recording, and two *workers* for short jobs (thumbnails and probes in
  the background; images, edits and exports in the foreground). Workers exit on their own after
  20 s without work. A one-shot `MK_HWPROBE` helper lists, once per boot, which codecs VA-API
  decodes on the render nodes it gets (`lm_hwprobe.c`, for "Video in the browser": see
  [VIDEO.md](VIDEO.md)). A one-shot `MK_VBENCH` helper (0.8.6, LordBench) gets no fds at all: it makes
  its test clips in memory and answers only fixed `MM_BENCH` records (`lm_vbench.c`, lord-server's side in
  `bench/lbvideo.c`; see [BENCHMARK.md](BENCHMARK.md)).
- **It never receives a path.** lord-server validates each path with the same rules as `lord.fs`
  (home folder and the user's mounts), opens the file and passes it the fd.
  - Outputs are created as temporary files next to the destination. When they finish well they're
    renamed with `RENAME_NOREPLACE`, so a file is never overwritten.
  - The camera (`/dev/videoN`) and the render node (`/dev/dri/renderD*`, for VA-API) are opened by
    lord-server too.
  - Audio doesn't arrive as a socket (see "Audio").
- **Sandbox:** the one the helpers share, `sandbox_apply_helper` from `sec/sandbox.c` (the same as
  lord-doc). It's applied before reading a byte of the file and before initializing VA-API:
  - Landlock: read-only `/usr/lib`, `/usr/share`, `/etc/ld.so.cache` and `/sys/devices`; nothing
    from the home folder, `/tmp`, `/dev` or `/run`;
  - seccomp with TSYNC: no `socket`/`connect`/`bind`, no `exec`, `clone` only for threads, and
    `ioctl` only from the DRM/dma-buf (VA-API) or V4L2 (camera) classes when needed;
  - `no_new_privs`, no capabilities, `PR_SET_DUMPABLE=0`, no core dumps and the
    `app-lordos-media.scope` cgroup with a memory cap.

  `build/media-test sandbox` tests it from outside: opening `/etc/passwd` or `/home`, creating in
  `/tmp`, an AF_INET or AF_UNIX `socket`, `fork` and `exec`: all fail.
- **If it crashes, the desktop carries on.**
  - lord-server never waits for the helper: non-blocking socket, small messages.
  - The shared memory the helper sends must come sealed against shrinking (`F_SEAL_SHRINK`, it is
    checked): a compromised helper can't bring lord-server down with `SIGBUS`.
  - When the socket closes, the window gets `closed` (`crashed: true`) and shows a notice. The
    process is waited for or killed.
  - Tested with a real bug (a queue overflow at the end of the file, now fixed): the segfault ended
    up in the kernel log, the Player showed the notice and the rest of the desktop carried on.
- **Hardware acceleration:** `hwaccel=vaapi|v4l2request|none`, selectable with
  `LORD_MEDIA_HWACCEL`; `LORD_MEDIA_HW=0` turns it off.
  - With VA-API, the driver (radeonsi or iHD) decodes and the NV12 frame is downloaded to scale it.
  - `v4l2request` (Raspberry Pi 5 HEVC, 0.8.7): Raspberry Pi's FFmpeg, a DRM device over the render node and two exact
    device files for this job only (`docs/WALLPAPERS.md`).
  - If there is no driver, the decoder carries on in software without interruption.
  - (0.8.7) If the hardware decoder fails during a file, 8 decoder failures in a row or 8 frames in a row
    that can't be read back from the hardware (`lm_hwfall.h`; counted apart, since a driver can decode every frame and
    hand over none; a frame clears its own count, so one damaged packet changes nothing) make the player open a software
    decoder and seek to where it was. A failure the decoder doesn't report is not seen. Tested with both failures faked after 30 frames
    (`build/lord-media-hwfall`, `HWFALL=2` for the read-back, `build/media-test play`, the helper's sandbox on, VM 116 under
    load from other jobs): a 640 × 360 H.264 clip with no audio, five runs of each, 119 frames received in 4 s and a largest gap
    of 40–100 ms (decoder) and 38–61 ms (read-back) against 35–92 ms without a failure. With sound (a 1920 × 1080 H.264 and AAC file through PipeWire, 6 s, two runs with the decoder failure, one with each other case), the switch
    is a seek: the audio left in the ring is dropped, the largest gap was 229–272 ms (decoder) and 309 ms (read-back) against 48 ms, playback ended 0.2–0.6 s
    behind the run without a failure, and audio and video stayed in step (mean offset at most about 2 ms). That build fakes the failure on a software decoder: **it has not run on real VA-API hardware.**

### Video frames: a single copy

1. lord-media decodes and scales each frame (swscale, with the video's BT.709/601 color matrix)
   **to the exact size it's shown at**. lord-server tells it the node's box with `MM_SIZE`.
2. It writes it into one of three slots of a sealed memfd and announces `MM_FRAME`. lord-server
   replies `MM_ACK` when it starts showing it, and from then on the previous ones are free. If no
   slot is free, the frame is dropped instead of waiting.
3. The `media` node copies the slot straight onto the canvas (`canvas_blit`): that's the
   compositing copy, there is no other. With zoom, rotation or mirror (Photos, Camera) an
   intermediate image of the visible size is built, bilinear and with mipmaps for large photos,
   which is reused as long as nothing changes.
4. **Painting from the video:** if everything that changed in the frame is inside an opaque video
   (`media_cover_node`), `paint.c` doesn't paint what lies below it in paint order (background,
   windows behind, the Dock's blur); it walks those nodes only for their clips. The layers on top
   (controls, subtitles) are painted as usual. It brought lord-server's cost with a 1080p video
   down from 42 % to 11–13 % of a core in a window, and from 92 % to 14 % in full screen (see
   "Measurements"). It isn't used on the GPU path, which builds its window list there.

On the GPU path (`GPU.md`) the node is painted into the UI texture, and only the region that
changed is uploaded.

**NV12 and zero-copy (since 0.8.9.6.2, [MOVING-WALLPAPERS.md](MOVING-WALLPAPERS.md)):** while the GPU composes, a
moving wallpaper's player (`play()` with `ambient`) asks lord-media for NV12 instead of BGRA (`MM_FORMAT`, `MF_NV12`: the decoder's 4:2:0 planes in the
same sealed memfd ring, 1.5 bytes a pixel, no RGB conversion in lord-media, never larger than the video), and then for the VA-API surface
itself as dmabufs (`MM_DMAFRAME`, checked by `mp_dma_check` and the
driver's modifier list). lord-server converts either on the GPU with the video's matrix into one texture
(`gpu_yuv_convert`) that every view draws below the UI, so a new frame is a present, not a repaint (`mambient.c`). The
ring's layout comes from `mp_ring_layout` on both sides (strides and offsets are never sent). The CPU's pixels of such a
frame are made only where needed: a capture, a lost GPU (`cpu_read`), and the strips under a blurred node over a moving
wallpaper (`nv_blur_strips`), converted (`nv12.c`) or read back row by row. Without GPU composition BGRA is asked, as
before, and so does the Player for now (a window's rounded corners clip its video only on the CPU path).

### Audio: PipeWire belongs to lord-server, not the helper

The PipeWire socket (PulseAudio protocol) allows loading modules, recording other streams and
changing the output, so a compromised decoder must not have it. Audio goes through shared memory
(`media/aring.h`):

- **Playback:**
  - lord-media writes PCM (s16, 48 kHz, stereo) into a 1.4 s ring that lord-server creates (sealed
    memfd).
  - lord-server owns the PipeWire stream (`maudio.c`, with the asynchronous client `mpulse.c`) and
    copies from the ring when PipeWire asks (`REQUEST`).
  - The stream shows up as "Player" in Settings → Sound, and the volume is set there.
- **The clock:**
  - After each `GET_PLAYBACK_LATENCY`, every 40 ms while playing, lord-server writes into the
    ring's page which byte is being heard (`read_index − output latency`) and at which
    `CLOCK_MONOTONIC` instant, with a seqlock.
  - lord-media reads it without locks or round trips and presents each frame when
    `pts ≤ clock + 4 ms`; if it's late, it drops it.
  - Without audio, the clock is the system clock. If lord-server stops reading the ring for more
    than 2 s (PipeWire went down), the video carries on with the system clock.
- **Recording** (microphone, after the permission): the other way around. lord-server owns the
  recording stream and writes into the ring; lord-media reads it for the Recorder's WAV or the AAC
  of screen and camera recordings.
- **Seek:** lord-media bumps `serial` and `discard_to`; lord-server drops what came before and
  does a `FLUSH` of the stream.
- **Distrust:** lord-server never trusts the shared header (the other side can write it). It uses
  its own size and its own cursor and bounds everything (`ar_write_t`, `ar_read_t`,
  `ar_avail_t`): the worst that can happen is lost or repeated audio.

### Protected windows

`wm.setProtected(id, true)` (SDK), or `wm.open(app, { protected: true })` and `"protected": true` in a manifest (locked:
it can't be turned off), marks a window as protected, like the capture protection of other desktop systems (KeePassXC
uses it). The Passwords app uses it (`"protected": true` in its manifest). It looks normal on screen and comes out as
**the protected fill** (an opaque neutral box with a lock and "Protected window", `paint_protected_fill`; black up to
0.8.9.5) in the list below. The whole list of paths, and the rule that holds them, is in [PRIVACY.md](PRIVACY.md),
"Protected windows":

- **Screenshots** (`lord.media.screenshot`): the tree is painted again onto a separate canvas in
  "capture mode" (`paint_capture`). A node with `protected` is the fill, and whatever is
  on top of the protected window shows as usual.
- **Screen recording and remote desktop** (`server/src/remote`): if there is any protected window,
  a second canvas is kept in capture mode, repainted only in the region that changed. If there is
  none, the frame is used as is, at no cost. `media_composed` in `main.c` gives that canvas to the
  remote (`mirror_frame`) and to the recording.
- **Password surfaces:** every password field (`TextInput secure`) and the keyring and polkit prompts are protected
  nodes (since 0.8.9.5; a password is never captured, PRIVACY.md).
- **A window alone** (Screenshots' window capture, `until`): a protected window is refused with nothing painted for it
  (`paint_capture_until` returns -1 when the window is, holds or is inside a protected node; `media.protectedWindow`),
  and Screenshots does not crop a capture of the screen instead (since 0.8.9.5, GitHub #219).
- **Thumbnails:** the floating thumbnail and the Screenshots editor come from the same capture.
- **Linux apps (Wayland):** the content, its popup menus and the full screen of a protected window
  also come out as the fill (`wl.c`, `node_protected`); a full screen only on the display it covers.
- **A media source's own pixels** (`saveImage`, `copyImage`, `pixels`, `ocr`, `crop`, `resize`, `rotate`; a machine's
  card picture, screenshot, recording and snapshot picture; Remote Desk's card picture): refused for a source shown in a
  protected window (`media_src_exportable`, `media.protectedWindow`).

How it works:

- The SDK sets the `protected` prop on the window's frame (`WindowShell`, title bar included) and on the node of its
  content (`AppHost`).
- The engine stores it in `Node.protect` (`lord.setProp(id, 'protected', bool)`).
- Screen recording composites on the CPU. Since 0.8.4 a remote desktop viewer no longer does: the
  GPU path reads the composed frame back (`gpu_read_next`), except while a protected window is on
  screen, when the session composites on the CPU so the window can be painted as the fill (`REMOTE.md`); a read-back
  is never sent while one is on screen.
- Screenshots has a menu item "Privacy → Protect the front window from screenshots" to use it with
  any window.

### Permissions

Screenshots' own `screen` permission starts allowed (pressing the key is the request; a "Don't Allow" saved in Settings →
Privacy wins; `perm_builtin_default`, PRIVACY.md). Anything lord-server refuses or cannot do is thrown with its code
(`media.denied.screen`, `media.captureFailed`, `media.protectedWindow`…) and `media.screenshot` passes it on; only a
prompt answered no gives `null`.

Screen, microphone and camera go through the system permissions (`sec/perms.c`, `PRIVACY.md`):

- the SDK asks for the permission with `requestPermission` (the system draws the prompt);
- `js_media.c` checks again in C that the saved decision is "allow": `permitted()`; isolated `.lpk` apps go through the broker,
  and their camera through `BOP_CAMERA` (`sec/brokercam.c`, `PRIVACY.md`);
- while in use, the green and orange dots in the menu bar light up (`markDeviceUse`).

### Shortcuts (global, also with a Linux app in front)

| Shortcut | What it does |
|---|---|
| ❖⇧3 or Print Screen | Capture the whole screen |
| ❖⇧4 | Capture an area (Space: a window; Esc cancels) |
| ❖⇧5 | Screenshots toolbar (`apps/screenshots/toolbar.jsx`); if recording, stops the recording |
| ← → ↑ ↓, Enter, Space, Esc | The toolbar's, only while it has the keyboard: from when it opens until a press outside it, another window in front or a text field with the focus; a press on it gives them back (GitHub #554) |
| Media keys (play/pause, next, previous, stop) | LordOS's Player while it plays; otherwise the Linux player that plays, or the one active last (see "Linux players") |
| Player: Space, ← →, ⇧← ⇧→, ↑ ↓, F | Pause, ±5 s, ±30 s, volume, full screen |
| Photos: ← →, + −, 0, 1, R, F, Space, ❖P | Previous/next, zoom, fit, 100 %, rotate, full screen, slideshow, print |
| Recorder: R, Space | Record or stop, play |

❖⇧3/4/5 weren't used by anyone (see `FILES.md`, `NOTES.md`, `TERMINAL.md`). The compositor
passes the media keys and Print Screen to LordOS even when a Wayland app has focus (`wl_key`).

### Linux players (MPRIS, 0.8.8.8)

Browsers, video and music players publish `org.mpris.MediaPlayer2.<name>` on the session bus. lord-server
follows them on its own connection (`server/src/hw/mpris.c`, with Passwords' D-Bus client
`server/src/vault/dbus.c`, no new library): `NameOwnerChanged` and `ListNames` say which players exist, `GetAll`
reads `Identity`, `PlaybackStatus`, `Metadata` (`xesam:title`, `xesam:artist`, `xesam:album`, `mpris:length`,
`mpris:trackid`, `mpris:artUrl`), `Position` and the `Can*` properties, and `PropertiesChanged` and `Seeked` keep
them current. Only the name's current owner is listened to.

- **Never waits.** Every call is asynchronous; a reply that doesn't come within 3 s is forgotten, and the
  controls (`PlayPause`, `Play`, `Pause`, `Next`, `Previous`, `SetPosition` or `Seek`) go without asking for one.
- **Bounded.** At most 16 players and 48 calls in flight. Strings are cut to their field at a UTF-8 boundary with
  control characters removed (`server/src/hw/mprismeta.c`); lengths and positions are clamped to a week; a seek is
  clamped to the track's length. Cover art is kept only when it is a local file (`file://`, no `..`, no query):
  remote and `data:` art is dropped, and the local picture is shown through lord-media's thumbnails like any other.
- **Only the desktop.** `lord.mpris` (`list()`, `control(name, cmd, ms)`, `refresh()`, `server/src/ui/js_hw.c`)
  exists in the desktop's own context; isolated apps have no broker message for it.
- **The media keys** go to LordOS's Player while it plays; otherwise to the Linux player that plays (the one that
  started last when several do); with nothing playing, to whichever was active last, so a paused track resumes
  (`sdk/mprismodel.js`, `server/tests/mpris_model_test.mjs`). Control Center's Now Playing lists up to three: the
  one the keys reach first, then the others. A click on a Linux player's bar seeks when it can.

Checked on VM 127 with mpv and its MPRIS plugin: the tile showed the title and the app, its pause button paused
and resumed mpv, and the play/pause key did the same.

### SVG icons (0.8.8.8)

Many icons of Linux apps exist only as SVG: the tray's symbolic icons (`audio-volume-high`, which the
volume applet asks for, lives only in `Adwaita/symbolic/status/audio-volume-high-symbolic.svg`) and
apps that ship no PNG. lord-media draws them with **nanosvg** (`third_party/nanosvg`, vendored
unmodified, approved on 2026-11-10); `lord-server` never parses an SVG.

- **Where icons come from.** `server/src/iconfind.c` finds an icon name's file: PNG first, as before,
  then SVG, then symbolic SVG (`WAYLAND.md`, "Tray icons" and the launcher's icons). An `<Image>` whose
  `src` is an `.svg` file, or `svg:<px>:<rrggbb|->:<absolute path>` (`sdk/iconsrc.js`: the size it's
  shown at times 2, 16–256 px, and for a symbolic icon the color), goes to `server/src/media/svgicon.c`.
- **What lord-server does.** It checks the path after `realpath` (`iconfind_svg_allowed`: a `.svg`
  under `/usr/share`, `/usr/local/share`, `/opt`, the Flatpak exports, the user's icon folders or a web app's icon folders, `~/.cache/lordos/web/icons` and `~/.config/lordos/web/icons`),
  opens it with `O_NOFOLLOW`, checks it's a regular file of at most 1 MB and sends the fd in a
  `MW_SVG` job to the foreground worker (`v[1]` = side, `v[2]` = `0xRRGGBB` or -1). No path or
  parameter text goes to the helper. In app mode (`--app`) nothing is asked for.
- **What lord-media does** (`helper/lm_svg.c`, after `sandbox_apply_helper`): reads at most 1 MB from
  the fd, counts the markup's elements (at most 20 000) and nesting (at most 64 levels) with a dry run
  of nanosvg's own tokenizer (`nsvg__parseXML` with counting callbacks, on a copy), so the limits apply
  to exactly what the parser will build: a separate scan would read quotes, comments, CDATA, `<?` and
  `<!` as XML does, while nanosvg ends every tag at its first `>`, and a file could hide 100 000 nested
  groups from it. Then it parses it, then checks what the rasterizer would face before it runs: at most 4 000 shapes
  and 200 000 points, every number finite, every point within 128 sides of the picture, gradients with
  finite stops and a sane transform, strokes no wider than the picture and dashes no shorter than a
  quarter pixel. It answers premultiplied BGRA in a sealed memfd and `{"width","height"}`. A symbolic
  icon keeps each pixel's coverage and takes the color, as other desktops do for `-symbolic` icons.
  Errors are codes (`media.svgTooLarge`, `media.svgTooComplex`, `media.notAnImage`).
- **Time.** A `MW_SVG` job has 3 s (`SVG_JOB_MS` in `media.c`): past that the worker is killed, and
  the next job starts a new one. A real icon takes a few milliseconds.
- **No answer isn't a refusal.** Only an answer of lord-media that says no to the file leaves its icon empty for good. When
  there was none (killed for being slow, crashed, not started, no room in the queue), the computer may just have been busy: until
  0.8.10.5-beta that icon stayed empty for the rest of the session. Now it is asked for again by itself while something shows it, after 5 s, 15 s, 1 min and 5 min, and
  then no more. A file made to hang the helper costs five times 3 s of a worker at the most, over more than six minutes, also when it is shown and hidden
  over and over (its tries stay with it in the cache). A retry waits until the foreground worker has nothing to do, one runs at a time, and
  after one with no answer none starts for 5 s, so an icon asked for the first time waits for one of them at the most. The path and the file are checked again each time.
- **The cache.** The pictures live in lord-server's image cache (`image_get_ext`, `ui/image.c`) under
  path, modification time, size, side and color: the Dock and the bar showing one icon draw it once,
  a file that changes is drawn again, and idle pictures are dropped with the other idle images.
- **Tests.** `build/svgrast-test` (`make test`): a valid icon, a symbolic one recolored, the aspect,
  malformed markup, huge and infinite numbers, a huge stroke, tiny dashes, a gradient with NaN stops,
  deep nesting, too many elements and points, a file over 1 MB, and nesting or elements hidden from a
  separate scan in quotes, comments, CDATA, `<?` and `<!`. `build/media-test svg` (`make
  test-full`): the same kind of files through the real helper and its sandbox. `build/svgicon-test` (`make test`): what is
  asked for again, when, and its limits. `build/iconfind-test`:
  the lookup order. `server/tests/iconsrc_test.mjs`: the `src` the SDK builds.
- **Checked on VM 127**: the volume applet's symbolic tray icon is drawn in the bar's text color.

### Sharing a screen or a window with a Linux app (0.8.8.8)

A browser's video call, a recorder or a chat app asks through `org.freedesktop.portal.ScreenCast`, which
lord-server serves itself (`server/src/ui/portal.c`, no `xdg-desktop-portal`). The person picks a display or a
window in LordOS's own chooser every time (no choice is remembered), and a pill in the screen-sharing indicator
shows the share with a Stop button. The pixels are painted again in capture mode, as Screenshots does, so protected
windows such as Passwords are black. The frames go out through the sandboxed helper `lord-screencast`
(`server/src/cast/lordscreencast.c`), the only binary that links `libpipewire-0.3`. Checked on VM 127 with a
browser's screen-sharing test page. The details are in `WAYLAND.md` ("Sharing a screen or a window") and
[SCREEN-SHARING.md](SCREEN-SHARING.md).

## API

### `lord.media` (`server/src/ui/js_media.c`)

| Function | What it does |
|---|---|
| `play(app, path, { loop, native, autoplay, audio, hw, volume, music, appName })` | Player → id. `native`: original size (GIF in Photos) |
| `control(id, 'play'\|'pause'\|'seek'\|'volume'\|'audioTrack'\|'subTrack'\|'loop', value)` | |
| `view(id, { fit, zoom, cx, cy, rotate, mirror, background, brightness, contrast })` | How it's drawn in `<MediaView>` |
| `image(app, path)` → id | Decoded photo (`ready` event) |
| `thumb(path, side)` | Path in `~/.cache/lordos/thumbs` or `null` while it's being made (`thumb` event) |
| `probe(path)`, `waveform(path, bars)`, `poster(path, side)` + `take(id)` | Jobs (`job` event); `poster` leaves RGBA pixels |
| `edit(app, path, output, { rotate, brightness, contrast, cx, cy, cw, ch, refw, width, height, format, quality })` | Edited copy (Photos → Edit; `width` × `height` is the new size after the crop, both sides 1..8192 or neither) |
| `transcode(app, path, output, { format: 'opus'\|'mp3'\|'wav', from, to })` | Export audio with trimming |
| `screenshot(app, { x, y, width, height, display, until, also })` → id, `crop`, `annotate(base, ops, dest)` | Screenshots (`screen` permission). `until`: a window's frame node (`wm.frameNode(id)`); the screen is painted up to that window and no further (`paint_capture_until`), so a window capture is the window whole, without the windows, menus or Dock that covered it (#70). `also`: up to 8 nodes painted over it afterwards, each only if it is still on screen: the window's sheets (`wm.sheetNodes(id)`, a `<Layer name="modal">` its app opened, such as Settings → Wallpaper's file dialog), which a window capture used to leave out (#58) |
| `resize(id, width, height)`, `rotate(id, quarterTurns)` → id | The markup editor (0.8.8.4, issue #30): a new picture from a capture or a decoded image; whole sides 1..8192, turns -3..3, anything else refused in C (`server/src/media/imgops.c`) |
| `saveImage(id, output, { format })`, `copyImage(id)` | PNG/JPEG to a file or to the clipboard |
| `screenRecord(app, output.mp4, { mic, source, fps, region: { x, y, w, h }, cursor })` (region: a part of the main display, logical px; cursor: 0 leaves the pointer out), `audioRecord(app, output.wav, { source })`, `stop(id)` | Recordings (`screen`, `microphone` permissions). `source`: the microphone, by its `name` in `lord.sound`'s state; one that isn't there now, or an output's monitor, is the system's instead (`snd_mic_source`, `server/src/sound/snd.c`) |
| `cameras()`, `camerasAsync()` → req (the same list from an `fsasync.c` worker, answered through `__lordFsReply`; the SDK's `useCameras()`, `sdk/cameras.js`, lists again on a `video4linux` uevent), `camera(app, device, { width, height })`, `photo(id, output, mirror)`, `cameraRecord(id, output \| null, { mic, mirror, source })` | Camera (`camera` permission); `source` as above, only with `mic` and the `microphone` permission |
| `info(id)`, `close(id)`, `protectedCount()`, `hwaccel()` | |

Events: `__lordMedia(id, type, data)`. Types: `info`, `pos`, `state`, `sub`, `stats`, `level`,
`ready`, `error`, `closed`, `done`, `photo`, `video`, `job` and `thumb`.

(Since 0.8.10.5) Where a function takes an `output` path it also takes the number of a file made with
`lord.fs.createAsync(path, 'media')`, and `play` and `image` one opened with `lord.fs.readAsync(path, 'file')` (docs/FILES.md, "A file that a
helper fills"). The SDK's `media` always does so for outputs; `imageAsync` and `playAsync` do for what is opened.

### `@lordos/sdk`

- `media` (the above with promises and permissions), `usePlayer(id)` (the state survives the app
  being remounted), `nowPlaying`/`useNowPlaying`, `linuxPlayers`/`useLinuxPlayers` (the Linux players, read-only),
  `NowPlayingTile` (for a theme's Control Center),
  `useThumb(path)`, `mediaFormatTime` and `userDirs()`.
- `<MediaView media={id} />` (runtime) and the `protected` prop.
- Windows:
  - `wm.setProtected(id, on)`;
  - `wm.setFullscreen(id, on)`: the SDK draws it on top of everything, and Esc exits;
  - `wm.setPip(id, frame | null)`: a small frameless window, always on top and draggable.

  They're painted by `FloatingWindows`, which `startShell` puts in place, so themes don't have to
  do anything.
- `useWindowState(key, initial)`: a window's state that survives it changing place (full screen or
  picture in picture).

## Files and Files (the app)

- **Thumbnails:**
  - they go in `~/.cache/lordos/thumbs/<sha256 of path, date, size and side>.png`;
  - the background worker makes them;
  - the ones that fail aren't requested again during the session;
  - Files uses them for videos, audio covers and the images stb doesn't read (WebP, HEIC, AVIF).
- **"Open with":** Photos for images and Player for audio and video, both as the default option.
- **Quick Preview:** the one in Files (from the documents agent) uses `media.poster`.
- **Where things are saved:**
  - screenshots in `~/Pictures/Screenshots`;
  - camera in `~/Pictures/Camera`;
  - recordings in `~/Music/Recordings`;
  - with xdg-user-dirs the user's folders are respected, and the subfolder's name follows the
    language (`Capturas`, `Cámara`, `Grabaciones` in Spanish).
- **Music library:** saved in `~/.cache/lordos/music.json`, by path, size and date. Only the tags
  of what changed are read again.

## Measurements (VM 119)

Big Buck Bunny 1080p H.264 at 30 frames/s with MP3 audio. VM with 4 vCPU (Xeon Silver 4108 at
1.8 GHz) and virtio-gpu without 3D, so it composites on the CPU and **there is no VA-API**.

| Test | lord-server | lord-media | Frames |
|---|---|---|---|
| `media-test` (no compositor, 960×540) | — | 37–43 % | 30.0/s, 0 dropped in 60 s |
| In the session, windowed (~958×539), before painting from the video | 41.5 % | 38–42 % | |
| In the session, windowed, after | 10.9–13.0 % | 38–49 % | 1962 of 1968 shown, **0 dropped** (60 s) |
| Full screen (1280×720), before | 92.1 % | 50 % | |
| Full screen, after | 14.1–14.7 % | 52–54 % | 14 dropped out of 1971 (0.7 %), when switching to full screen |
| With VA-API | **not measured here** | **not measured here** | The VM has no driver (`vainfo` fails). On the AMD PC (RX 580, `build/motion-bench`, no display): see [MOVING-WALLPAPERS.md](MOVING-WALLPAPERS.md), "Measurements" |

CPU as % of one core, from `/proc/<pid>/stat` over 20–60 s; with the video, the VM's total CPU
stays at ~20 %. A/V sync measured inside the player (`|frame pts − audio clock|` when presenting
it, not counting vblank):

| | Mean | Maximum |
|---|---|---|
| Before (lord-media with the PipeWire socket, latency on the same stream) | 0.97–1.01 ms | 25–28 ms |
| Now (lord-server ring + seqlock clock), `media-test` | 1.7–1.9 ms | 4–10 ms |
| Now, in the session (60 s) | 0.55 ms | 31 ms (at startup) |

The test clip is a `testsrc2` with a 100 ms beep every second (`sync.mp4`). In both versions
playback starts with a bit of silence while PipeWire fills the buffer (~0.3 s).

Others: 256 px thumbnail of a 1080p video, 150 ms; decoding 0.5 to 1.4 MP photos, 50–120 ms
(HEIC 118 ms); screen recording with libx264 `veryfast`, variable rate (it only encodes when
something changes), 0 dropped frames.

**To measure VA-API on the AMD PC** (live ISO):
1. `vainfo`: it must say radeonsi and list `H264`.
2. Play a 1080p video and look in `/var/log/lordos/users/$USER/compositor.log` for the playback summary line
   (`media: playback (…): …, VA-API, …`).
3. With `python3 server/tests/media_cpu.py 30` (or `top`), compare against
   `LORD_MEDIA_HWACCEL=none`.

## Tests

- `make -C server build/mpris-test` (the Linux players' properties, clamps and cover art, without a bus) and
  `node server/tests/mpris_model_test.mjs` (where the media keys go), both in `make test`.
- `make -C server build/lord-media build/media-test` (needs FFmpeg's `-dev` packages; if they're
  missing, `make` builds everything else without `lord-media`).
- `build/media-test probe|thumb|image|wave|export|edit|play|sandbox|svg` launches `lord-media` the same
  way lord-server does, with no arguments and with fds:
  - `play` measures frames, drops, A/V offset and CPU, with audio through `maudio.c` as in the
    session;
  - `sandbox` checks the sandbox.
- **On VM 119**, with lord-server installed as in the `.deb` (`/usr/lib/lordos`,
  `lordos.service`), the screenshots above were taken:
  - all the apps;
  - permissions;
  - media keys (`sendkey audioplay`);
  - Control Center;
  - full screen and picture in picture;
  - screenshots with a protected window in the screenshot, the recording and remote desktop;
  - clipboard (`wl-paste -t image/png` receives the PNG);
  - camera and recorder;
  - RTL (Arabic).
- **Samples** (free licenses):
  - Big Buck Bunny (Blender Foundation, CC BY 3.0);
  - the EPs "Erase un EP" by Soroa and "Pilorama" by Bulbajar (archive.org, CC BY 3.0), with the
    covers embedded for the test;
  - images from Google's WebP gallery, Wikimedia Commons (rotating earth, public domain), Nokia
    HEIF and link-u (AVIF).
- **Camera:** the VM has no webcam. It was emulated with `v4l2loopback` (`/dev/video10`, "Camara
  virtual (v4l2loopback)") fed by `ffmpeg` (`testsrc2` 1280×720 YUYV), as a
  `lordos-test-camfeed` service.
- **Microphone:** a `module-null-sink` + `module-remap-source` ("Micrófono virtual") with a clip in
  a loop (`lordos-test-micfeed`).

## Pending

- **VA-API in a full session on the AMD PC**: the zero-copy path, NV12 and the loop cache were measured there with
  `build/motion-bench` (no display, [MOVING-WALLPAPERS.md](MOVING-WALLPAPERS.md)); the three-monitor session itself
  still needs measuring. NV12 and zero-copy are used by moving wallpapers only, not yet by the Player (its window's rounded corners clip its video on the CPU path; drawn by the GPU below the UI they would need a rounded clip there).
- **LordBench's video workloads with hardware decoding (maintainer's decision):** `MK_VBENCH` gets no fds and no ioctl
  classes; a hardware workload needs the render node and `SANDBOX_IOCTL_DRM` for that job, which widens its sandbox.
- **Image subtitles** (PGS, DVD): only text ones today.
- **Playback speed** and saved **playlists**.
- **Screenshots:** record only an area (today, the whole screen) and record system audio (today,
  the microphone).
- **Protected windows:** the theme's frame and the title are still visible in screenshots (only
  the content is black).
- **Photos:** save as WebP (there's no encoder without libwebp), metadata (EXIF) in the copy and
  custom albums.
- **Markup editor:** Save in place only for PNG and JPEG (WebP, GIF, BMP, TIFF, HEIC and AVIF get a PNG copy); the
  JPEG written in place carries no EXIF; Photos keeps showing the old picture after a Save from the editor until it
  is opened again; no free-hand drawing, highlighter or shapes other than the box.
- **Full screen:** once (it didn't happen in two more tries) playback stopped when entering it; the
  cause still needs finding.
