# Android on the graphics card

*In development. Its code is already in 0.8.10.5 and in use there, but it isn't finished: Settings → Android → Graphics goes back to the processor. Tried on one real graphics card, an AMD RX 580 ("Tests").* Android apps (LordOS-bridge) drew with the
processor on every computer: `lord-droid` takes `--gpu`, the root action `android-start` takes `gpu=renderD<n>` (AGENTS.md,
X3), and nothing sent it. Now the desktop does.

## Which card

The one lord-server renders on, never another: Android's buffers are then in a layout this desktop's own driver reads,
also on a computer with two cards. `server/src/droid/droid_gpu.c` decides whether it is offered; it runs nothing and opens
no node. `lord.android.state().gpu` is `{ render, card, name, why }`, and `why` says the reason when there is no card:

| `why` | When |
|---|---|
| `gpu` | the desktop composes on the CPU (`LORD_GPU=0`, a virtio-gpu without 3D, a session off the monitor) or can't import dma-bufs |
| `software` | the renderer is software: llvmpipe, also behind a virgl |
| `node` | no `renderD128`–`renderD255` node, or the person can't open it |
| `driver` | Android's image has no driver for the card |

The image (`lordos-android-image` 17.0+b26, its Mesa's build options) has radeonsi, iris, crocus, i915 and virgl, so the
kernel drivers taken are `amdgpu`, `i915`, `xe` and a virtio-gpu with 3D. It has no nouveau, no r600 (the `radeon` driver's
cards), and NVIDIA's own driver isn't Mesa's.

`sdk/androidsys.js` adds `gpu=renderD<n>` to `android-start`'s argument. Root checks the word (`droida_render_ok`) and
`lord-droid` checks the node: a character device of DRM's major with that number, the kernel's own name for it, and that
the person can open it (a child with the person's ids reopens it). No new root action, word or privilege.

## The way back

A start with the card is watched for as long as it takes to settle (`sdk/androidgpumodel.js`). It failed when:

- Android is gone (`GPU_GONE_MS`), or its launcher isn't up in 3 minutes;
- its system services went down twice before staying up 30 s;
- its System UI was started again three times. It is the first of Android's programs that draws; on a card Android can't
  draw on it dies over and over while the launcher counts as up (seen on a virtio-gpu without 3D);
- at any time, also long after the start, lord-server couldn't import two of its composer's buffers: its windows would
  stay empty.

Then Android is stopped and started **once** without the card. When that start works, the card is remembered in
`settings.android.gpuFailed`, by its driver and PCI ids and by the installed images, and a notification says so. The next
starts go without it until the images or the card change, or the person presses *Try the Card Again*. If Android doesn't
start without the card either, nothing is concluded about the card. An app opened while Android was starting
waits through the second start; one already launched when the card failed has to be opened again.

`settings.android.gpuTry` counts the starts that never got an answer (the computer hung, the session died): after two, the
card counts as failed too. It is saved before Android touches the card.

## The choice

Settings → Android → Graphics: the graphics card (the default) or the processor (`settings.android.gpu`), and which one
Android draws with now, read from the state file `lord-droid` writes (`render=`). A choice applies at the next start; the
page offers to restart Android.

## The frames

Android's composer sends each layer as one dma-buf with one plane, over `zwp_linux_dmabuf_v1` version 3, and picks its
layout among the modifiers lord-server lists for that card. A card whose driver names none (AMD's before Vega) sends the
implicit one, and lord-server imports it without naming it either. The composer never leaves the card the desktop renders
on, so on a computer with two cards both sides still speak of the same one.

- **A video's layer** is YUV with its planes one after another in that one buffer, which the composer doesn't say:
  lord-server finds them from Android's layout and checks that they lie inside the buffer (`server/src/wl/droidbuf.h`).
- **A layer that can't be shown** (another format, or a 16-bit game or a video while the desktop is off the GPU) stays empty.
  Refusing it is a protocol error that ends the composer's connection, and with it every Android window. The four 32-bit
  formats are still refused: a card that can't import those can't show Android, and it is started again on the processor.
- **Off the GPU** (the session in the background, a recording, a remote viewer) Android's buffer in a layout it doesn't
  name is read through the driver before it is taken for linear.

## Seeing it without `nsenter`

```sh
grep render= /run/lordos-android/$(id -u)/state                                   # render=renderD129: the card; render=: the processor
sudo /usr/lib/lordos/bin/lord-droid logs $(id -u) | grep -a "GPU:" | tail -1      # the card lord-droid gave it, and its driver
```

To see what Android's processes really loaded, Mesa or the software renderer:

```sh
for p in $(cat /sys/fs/cgroup/system.slice/lordos-android-$(id -u).service/android/cgroup.procs); do
  sudo grep -qa libgallium_dri /proc/$p/maps && echo "$(cat /proc/$p/comm): Mesa"
  sudo grep -qa vulkan.pastel /proc/$p/maps && echo "$(cat /proc/$p/comm): the processor"
done
```

## Tests

`build/droid-gpu-test` (the offer, with a fake `/sys`), `build/droid-admin-test` (`render=`), `build/droidbuf-test` (a video's
planes), `droidbuf_headless.sh` (a refused layer never ends the composer's connection), `android_gpu_model_test.mjs` (the plan,
the watch, the memory), `android_gpu_scene.mjs` (the whole way back, and Settings).

By hand, 2026-12-24, on virtual machines with a virtio-gpu without 3D that a test build of lord-server offered as a card
(image b26, `lord-droid` 0.0.4):

- Android really started on it: the System UI kept dying, Android was stopped and started once without the card, the card was
  remembered and the notification shown.
- Buffers whose import fails (`droidbuf-client android AB24`, with the desktop composing through Mesa's llvmpipe; Android
  itself drawing with the processor, so that nothing else could fail): refused as Android came up, and refused a minute after
  a start that had settled, with a window open. Both times one start without the card within 5 s; three more refusals after
  that changed nothing.

On a real card, 2026-12-24: an AMD Radeon RX 580 (`amdgpu`, `renderD129`), image b26, `lord-droid` 0.0.4:

- 32 of Android's processes used Mesa and none the software renderer.
- No buffer was refused.
- A 2D game was drawn right, at about 6 % of one processor core.
- A game that took about nine cores when Android drew with the processor took under 5 % of one.

**Not tried:** an Intel card, two cards working at once, video layers, and long use.

## Known limits

- Tux Rider, a GLES 1 game, shows an empty window, and not because of the renderer: with software rendering Android draws it (its
  own screenshot has the game's menu). The game makes its `SurfaceView` with the application's context, the image then names that
  layer without its task, and the composer leaves out layers it can't give to a window. The fix belongs in the image.
- `lord-droid` sets `ro.hardware.vulkan=intel` for every Intel card, also those before Gen 9, whose Vulkan driver is
  `intel_hasvk`: apps that need Vulkan may not find it there.
- The card is offered only while the desktop is on the GPU: Android started from a remote session draws with the processor.
