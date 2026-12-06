/* sstub.c — fail-closed stand-ins for agent S's guard.c and snap.c (guard.h, snap.h), weak so S's files replace them
 * when they are linked. Until then the cube never opens (killed) and keeps no snapshot. */
#include "guard.h"
#include "snap.h"

#include <string.h>

__attribute__((weak)) void cube_guard_env(CubeEnv *e) { memset(e, 0, sizeof *e); e->killed = 1; }
__attribute__((weak)) void cube_guard_locked(int on) { (void)on; }
__attribute__((weak)) void cube_snap_host(const CubeSnapHost *h) { (void)h; }
__attribute__((weak)) int cube_snap_take(const char *id) { (void)id; return 0; }
__attribute__((weak)) void cube_snap_forget(const char *id) { (void)id; }
__attribute__((weak)) void cube_snap_lost(void) {}
__attribute__((weak)) GpuTex *cube_snap_face(int gpu, const char *id) { (void)gpu; (void)id; return NULL; }
