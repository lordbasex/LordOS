/* js_cube.h — lord.cube: the cube's closed JS API (js_cube.c, docs/CUBE.md). The shell's main realm only: never an
 * isolated app's context, and not on the community allowlist (jst_policy default-deny). */
#ifndef LORD_JS_CUBE_H
#define LORD_JS_CUBE_H

#include "quickjs.h"

typedef struct {
    float (*aspect)(void);      /* the main GPU display's width / height (the prism's shape); 0 when none */
    void (*opened)(void);       /* after a successful open: main.c takes the input grab and schedules frames */
    int (*out_of)(const char *connector);   /* the display driven now with that connector: its index, or -1 */
    /* the live background of display `connector` (media/cubebg.h): its media id, 0 none; on 0 every one is closed */
    int (*background)(int on, const char *connector, int nfaces);
    void (*warm)(void);         /* the cube may open soon (a style that supports it asked): main.c prepares its programs
                                 * and models between frames (cube/view.h cube_view_prepare) */
} JsCubeHost;
void js_cube_host(const JsCubeHost *h);
void js_cube_register(JSContext *c, JSValue lord);

#endif
