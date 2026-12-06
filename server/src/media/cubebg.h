/* cubebg.h — the cube's live background: the desktop's background IS the aquarium (docs/CUBE.md "The live background";
 * maintainer, 2026-12-06: "Cube has no wallpaper").
 *
 * A style that lists "cube" in supports and "background": "aquarium" in its theme.json asks for it per display
 * (lord.cube.background, ui/js_cube.c; sdk/cube.js CubeBackground). Each display gets a media source that lord-server
 * owns, with no helper: its picture is a GPU render target the cube engine draws the tank into (cube/view.c
 * cube_view_background: the same tank the cube holds, seen from just in front of its glass) and the compositor shows
 * below the UI like a moving wallpaper (wl_paint_media, media_src_present: a new picture is a present, never a UI
 * repaint). Nothing of a desktop is ever in it, so it is an ordinary readable picture (screenshots, frosted glass).
 *
 * When and how often (cube/bgpace.h): paused while no view of it shows (covered by opaque windows, a full-screen app,
 * the screen off), on the lock screen, while the cube shows, and for good with the kill switch, on the CPU path, with
 * a software renderer or once the cube was turned off as too slow; at most 24 pictures a second and never faster than
 * the display, 12 on battery or idle, 5 when idle long; Reduce motion: one picture. Without a GPU there is no source:
 * the style shows its still picture of the tank. */
#ifndef LORD_MEDIA_CUBEBG_H
#define LORD_MEDIA_CUBEBG_H

/* The source for display `out` (its GPU output) named `connector`, made or kept: its media id, 0 when there is no GPU
 * composition or no room. nfaces: the cube's face count now (the same tank). */
int    cubebg_open(const char *connector, int out, int nfaces);
void   cubebg_release_all(void);           /* the style changed, the session ended: every source closed */
/* Every pass of the main loop: visibility, the pace, the pictures drawn and presented. Returns ms until it wants to run
 * again (-1: nothing to wait for). */
double cubebg_tick(int unseen, double idle_ms, double refresh_hz, float main_aspect);
void   cubebg_lost(void);                  /* the GPU context is gone: its textures forgotten (inside gpu_shutdown) */
/* (logs, tests) pictures drawn and the last one's GL time (ms) */
void   cubebg_stats(long *pictures, double *last_ms);

#endif
