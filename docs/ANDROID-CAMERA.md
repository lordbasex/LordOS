# The camera for Android apps

*In development, in no release. Checked on a virtual machine with a virtual camera only; no real camera has been tried yet.*

An Android app (a camera, a video call, a messenger) can use the computer's camera once the person turns on
**Settings → Android → Privacy → Camera**. It is off at first. The hooks are X19–X24 of
LordBridge's `docs/PHASES.md`, approved by the maintainer on 2026-12-07.

## How a picture gets there

```
real camera ──fd──▶ lord-media (job "android camera") ──write()──▶ /dev/video5x "LordOS Android <uid>"
   opened by lord-server,                 sandboxed                        v4l2loopback
   only while Android reads                                                    │ lent by root: one node in
                                                                               ▼ Android's private /dev
                                              Android's external camera HAL ──▶ cameraserver ──▶ the app
```

Android never gets the real camera's node. It gets a node of a **v4l2loopback** device that belongs to that person, and
lord-server decides what is written into it: the camera, or a drawn card that says the camera is off or can't be used.

| Piece | Where |
|---|---|
| Root: lend and return (`android-camera lend\|return`) | `server/src/droid/droid_admin.c`, which runs `lord-droid camera <uid> lend\|return` |
| When to lend, open, close, and what to say | `server/src/media/droidcamhub.c` (pure), `mdroidcam.c` |
| The writer | `server/src/media/helper/lm_droidcam.c` |
| An AI agent's doing or the person's | `server/src/droid/droidagent.h`, `server/src/sound/sndroid.h` |
| The switch, the notes, the chosen camera | `sdk/androidcam.js`, `sdk/androidcammodel.js`, `apps/settings/Android.jsx` |
| The devices | `lordos-studio-camera`: `/dev/video51`–`54`, "LordOS Android 1000"–"1003" |

## When the real camera is open

Only while **all** of this holds; when any of it stops, it is closed (1–2 s after an app closes):

- the switch is on, and no "no camera" restriction for Android, in Settings → Privacy or the firewall;
- the session isn't a QA desktop (`--hands-qa`);
- Android runs and isn't paused, and root lent it the device;
- something streams from the device, and it is Android: if another program of the session has it open too, the camera closes;
- the stream wasn't set off by an AI agent (below).

The green indicator by the clock follows the open camera itself, not the request: it is on exactly while lord-media holds the
camera, under the name "Android apps". Android has one camera service for all its apps, so LordOS can't tell which app it is;
Android's own indicator can. "Turn off" there turns the switch off.

## Which camera

One at a time: the first one, or the one chosen in Settings → Android when there are two or more; changing it works during a
call. Android sees one camera, facing the front, whatever is behind it: picking another happens in LordOS, not in the app.

Cameras that give MJPEG are passed on as they come; YUYV and the others are encoded by lord-media. 1280x720, up to 30 frames
a second. If another app has the camera, it is unplugged, or its format isn't supported, the app shows a card, one
notification says why, and LordOS tries again every few seconds for as long as the app waits.

## AI agents (Hands)

The camera and the microphone are the person's at every level (docs/HANDS.md, "The camera and the microphone"). The switches
are closed to agents, and an agent's click on an app's own camera button doesn't open the camera either. Android doesn't say
which click made an app open the camera, so an opening counts as the agent's when any of these holds:

1. the last input on the computer was the agent's;
2. the agent acted less than 10 s ago, even if the person pressed something since;
3. the last press, key or launch that reached Android was the agent's.

It is decided when a stream begins, also when it was closed and opened faster than LordOS could look (v4l2loopback numbers its
events, so a missed one shows), and holds until nobody streams. The card and a notification say to open the camera again
oneself. For Android's microphone the same rule mutes the recording for as long as it lasts, with a notification; the person's
own mute or unmute in LordOS wins, from then on. The sound server remembers our mute and puts it back on the next recording: if
that one is the person's, it is undone in its first 3 seconds; a mute seen later is their choice. When the sound server or
the connection to it starts again, an agent's recording stays muted (`sound/sndroid.h`).

**A camera or a recording that is on already** can't tell the agent's shutter from the person's, so no press, wheel step or key
of an agent goes to any Android window while the camera is open for Android or an Android app records with sound; the call is
answered "person-only". That includes what LordOS sends for the agent a moment later: a panel's paste, the on-screen keyboard's
taps, an input method's text, or what a timer of the desktop does for it. Whose it is, is decided when it is asked for, and it is
looked at again when it goes. The other way round, while the last input on the computer is the agent's, text that comes without a
press of the person's (dictation, a phone that shares its keyboard) doesn't go to Android either until they press something.

Everything LordOS sends to a client as input goes through one function, `wl__input` (`wl/wl.c`), and the rule is
`droidagent_gate` (`droid/droidagent.h`): keys, buttons, both wheels, gestures, touch, pen and pad, text, a drop, the keyboard's
focus, sizes and the close button. Moves, releases, the clipboard's offers and window states always go; an agent's focus is noted, as
an app may open the camera when it comes to the front. `server/tests/wl_input_gate_test.mjs` reads `server/src/wl`, lists every
event sent there and fails for a new one that isn't gated or named as not being input. A route to Android that isn't Wayland (LordBridge's
control socket sends launches, shared files, sizes and stops, never input) has to call `droidagent_gate` itself if it ever does.

What LordOS can't tell apart:

- **An app that waits.** If an agent's click makes an app open the camera more than 10 s later, and meanwhile the person has
  used some Android app, the opening looks like the person's.
- **One Android app from another.** If the person's app is streaming and Android hands the camera to an app an agent opened,
  that is a new stream and is refused; but which app it is LordOS never knows.
- **A recording begun in the 10 seconds after the sound server came back**, when an agent's was muted before: it is muted too,
  and the person unmutes it or records again.
- **The start of a recording.** The microphone is muted when the sound server says that a recording began. On the test machine
  nothing was heard before that, but nothing guarantees it.

## The package and the kernel module

`lordos-studio-camera` (Store → LordOS Studio's camera) installs Debian's own `v4l2loopback-dkms`, unchanged, and a file of
module options that now lists six devices: LordOS Studio's (`video50`), OBS's (`video49`) and four for Android, for the first
four people of the computer. The first two keep their numbers and names. If something is using the module during the update, the
new devices appear after a restart, and Settings → Android says so. With Secure Boot on, the module's key has to be enrolled as
before; nothing changes there.

The size Android's camera service refuses (v4l2loopback announces 4 bytes a pixel for MJPEG and the service takes up to 3) is fixed
in the Android image, not in the module (X21). **With an image that doesn't have that patch, a camera app can't start the
camera**, though Settings says it is ready: the patched image has to be published with this or before it.

## Limits

- The question the first time an app asks for the camera isn't possible with what was approved: Android tells an app "there is
  no camera" unless a device is lent, and lending before the person agrees is what the switch is there to avoid.
- A fifth person of a computer has no device; Settings says so.
- When the session is restored after signing in, an Android camera app that was open opens again, and so does the camera, with
  the indicator on.
- A program of the same person sees "LordOS Android <uid>" in its list of cameras while Android runs; opening it closes the
  camera to both.
- One app tried, Fossify Camera 1.5 (CameraX), lists the camera and doesn't open it, whichever way the camera faces; the reason isn't
  known. Open Camera works, for photos, the live picture and video with sound. No messenger or video call app has been tried.
- An Android camera app whose window stays open keeps the camera while another Android app is in front: Android keeps both running.
  Close the first one's window.
- When Android's camera service itself ends, the camera closes and the app keeps its last picture until it is opened again.
- Where Android draws with the processor, some apps' live picture is black (those that use a `SurfaceView`), and photos are right.
- Sensors and location (X25, X26) aren't built.

## Tests

`server/build/droidcam-test` (when to open, agents, what an agent's input may do, whose mute a recording has, the module's options, a fuzz of the option parser and the events),
`tests/wl_input_gate_test.mjs`, `tests/droid_admin_test.c` (root's side), `tests/android_camera_model_test.mjs`, `tests/android_camera_scene.mjs`,
`tests/studio_package_test.sh`; in LordBridge, `prototype/android/camera-test.sh <uid>` attacks lend and return on a test VM.
