/* droid_gpu.h — which graphics card Android may start on (docs/ANDROID-GPU.md; AGENTS.md X3 android-start gpu=renderD<n>).
 *
 * Android draws with Mesa on one render node, the one lord-server itself renders on, so its buffers are in a layout this
 * desktop's own driver reads. The shell sends that node's name in android-start's argument; root checks the name again
 * and lord-droid checks the node (a DRM render node, the kernel's name for it, the person's own access). This only
 * decides whether to offer it: a refusal here means Android draws with the processor, as before. No root, nothing is run,
 * no node is opened. */
#ifndef LORD_DROID_GPU_H
#define LORD_DROID_GPU_H

#include <stddef.h>
#include <sys/types.h>

/* what the desktop knows of its own GPU (gpu/gpu.h GpuInfo, gpu_active) */
typedef struct {
    int active, dmabuf;                 /* it composes on the GPU; it imports dma-bufs */
    const char *renderer, *render_node; /* GL_RENDERER; "/dev/dri/renderD129" */
} DroidGpuFacts;

/* why: "" when the card is offered (render, card and name set), else (render "", card "")
 *   "gpu"       the desktop doesn't draw on a GPU, or can't import its buffers (LORD_GPU=0, no 3D, a virtio-gpu without it)
 *   "software"  the renderer is software (llvmpipe, also behind a virgl)
 *   "node"      no render node of the shape android-start takes, or the person can't open it
 *   "driver"    Android's image has no driver for this card (droidgpu_driver_ok)
 * card: the card's identity, "<kernel driver>:<vendor>:<device>" ("amdgpu:1002:67df"): never the renderD number, which
 * can change from one start of the computer to the next */
typedef struct { const char *why; char render[16], card[64], name[96]; } DroidGpu;

/* The kernel drivers of the cards Android's image can draw on: LordOS's image is built with Mesa's radeonsi (amdgpu),
 * iris, crocus and i915 (i915, xe) and virgl (a virtio-gpu with 3D, whose device's driver is "virtio-pci" in a PC). Not nouveau, nor radeon's cards before GCN (r600
 * isn't built), nor NVIDIA's own driver, which isn't Mesa's. */
int droidgpu_driver_ok(const char *driver);
/* GL_RENDERER as a person reads it: up to the first " (" ("AMD Radeon RX 580 Series"), printable ASCII only */
void droidgpu_name(const char *renderer, char *out, size_t n);
/* sys and dev: "/sys" and "/dev" (tests: a fake tree; there the node's own number isn't checked) */
void droidgpu_offer(const DroidGpuFacts *f, const char *sys, const char *dev, DroidGpu *out);

/* The process id of Android's System UI (its name as the kernel cuts it, "ndroid.systemui"), looked for in the processes
 * of Android's cgroup (its cgroup.procs) through proc ("/proc"); 0 when there is none. It is the first program of Android
 * that draws, so on a card Android can't draw on it dies and is started again, over and over, while the launcher counts as
 * up (seen with a virtio-gpu without 3D): the start's watch counts its changes (sdk/androidgpumodel.js). */
int droidgpu_systemui(const char *cgroup, const char *proc);

#endif
