/* snap.h — the other desktops' faces (agent S owns snap.c and this header's full version; docs/CUBE.md "Pixels of
 * other desktops"). The engine (E) calls only what is declared here; S's snap.h replaces this file on merge.
 *
 * S's rules: composed on the GPU (gpu_compose_to, gpuext.h) with every protected / secret-field / handsDeny /
 * person-only box filled before it is kept (fail closed); tagged no-readback (gpu_tex_noread); 128 MB budget (64 MB on
 * a Pi), LRU then lower resolution; all freed on lock, logout, theme change, session switch and GPU loss. */
#ifndef LORD_CUBE_SNAP_H
#define LORD_CUBE_SNAP_H

typedef void (*CubeSnapFree)(void *tex);

int   cube_snap_take(const char *id);                    /* lord.cube.snapshot(id): 1 kept on at least one display */
void *cube_snap_tex(int out, const char *id);            /* the prism pass's face (a GpuTex, no-readback), or NULL */
void  cube_snap_forget(const char *id, CubeSnapFree fr); /* "*" every one */
void  cube_snap_free_all(void);

#endif
