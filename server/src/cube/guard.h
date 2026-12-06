/* guard.h — what the cube may do now (agent S implements guard.c; docs/CUBE.md "Security"). Interface owned by the
 * engine (E): input.c consumes a CubeEnv each tick and refuses to open / closes on any guard.
 *
 * cube_guard_env fills every field from lord-server's own state, never from JavaScript:
 *   killed      LORD_CUBE=0 in the environment or lordos.cube=0 on /proc/cmdline (read once)
 *   gpu         a display composes on the GPU (gpu_active and some output with a GPU index)
 *   software    the renderer is a software one (llvmpipe, softpipe, swrast)
 *   capture     any capture runs: media_needs_cpu (recording), mirror_watchers/mirror_clients (remote desktop),
 *               share_watching (screen share), cast_running (ScreenCast / window share), an agent's screenshot
 *   prompt      paint_safety_prompt(): a system prompt or Screenshots' selection
 *   locked      the greeter, or the lock sent (cube_guard_locked(1) from lord.session.lock until the monitor is back)
 *   agent       hands_injecting(): an AI agent's input is being delivered now
 *   display_ok  no rotated display, no mirrored setup */
#ifndef LORD_CUBE_GUARD_H
#define LORD_CUBE_GUARD_H

#include "input.h"

void cube_guard_env(CubeEnv *e);
void cube_guard_locked(int on);     /* js_sys.c lord.session.lock (1); main.c when the monitor shows the session (0) */

#endif
