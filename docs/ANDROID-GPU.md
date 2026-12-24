# Android on the graphics card

*In development, not in any release. Not tried on a real graphics card yet.* Android apps (LordOS-bridge) drew with the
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

- Android is gone (`GPU_GONE_MS`), or its launcher isn't up in 2 minutes;
- its system services went down twice before staying up 30 s;
- its System UI was started again three times. It is the first of Android's programs that draws; on a card Android can't
  draw on it dies over and over while the launcher counts as up (seen on a virtio-gpu without 3D).

Then Android is stopped and started **once** without the card. When that start works, the card is remembered in
`settings.android.gpuFailed`, by its driver and PCI ids and by the installed images, and a notification says so. The next
starts go without it until the images or the card change, or the person presses *Try the Card Again*. If Android doesn't
start without the card either, nothing is concluded about the card. An app being opened waits through the second start.

`settings.android.gpuTry` counts the starts that never got an answer (the computer hung, the session died): after two, the
card counts as failed too. It is saved before Android touches the card.

## The choice

Settings → Android → Graphics: the graphics card (the default) or the processor (`settings.android.gpu`), and which one
Android draws with now, read from the state file `lord-droid` writes (`render=`). A choice applies at the next start; the
page offers to restart Android.

## Seeing it without `nsenter`

```sh
grep render= /run/lordos-android/$(id -u)/state                                   # render=renderD129: the card; render=: the processor
sudo /usr/lib/lordos/bin/lord-droid logs $(id -u) | grep -a "GPU:" | tail -1      # the card lord-droid gave it, and its driver
```

## Tests

`build/droid-gpu-test` (the offer, with a fake `/sys`), `build/droid-admin-test` (`render=`), `android_gpu_model_test.mjs`
(the plan, the watch, the memory), `android_gpu_scene.mjs` (the whole way back, and Settings).
