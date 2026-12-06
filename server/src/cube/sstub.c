/* sstub.c — fail-closed stand-ins for agent S's guard.c and snap.c (guard.h, snap.h), weak so S's files replace
 * them when they are linked. Until then the cube never opens (killed), keeps no snapshot, and input that is not the
 * person's still closes it. */
#include "guard.h"
#include "snap.h"
#include "gate.h"

#include <string.h>

__attribute__((weak)) void cube_guard_env(CubeEnv *e) { memset(e, 0, sizeof *e); e->killed = 1; }
__attribute__((weak)) int cube_guard_killed(void) { return 1; }
__attribute__((weak)) int cube_guard_input(int origin) {
    if (origin == CUBE_IN_PERSON) return 0;
    cube_gate_foreign();                    /* no pending activation survives foreign input, open or not */
    return cube_core_foreign_input();
}
__attribute__((weak)) int cube_snap_take(const char *id) { (void)id; return 0; }
__attribute__((weak)) void *cube_snap_tex(int out, const char *id) { (void)out; (void)id; return NULL; }
__attribute__((weak)) void cube_snap_forget(const char *id, CubeSnapFree fr) { (void)id; (void)fr; }
__attribute__((weak)) void cube_snap_free_all(void) {}
