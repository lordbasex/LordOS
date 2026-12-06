/* js_cube.h — lord.cube: the cube's closed JS API (js_cube.c, docs/CUBE.md). The shell's main realm only: never an
 * isolated app's context, and not on the community allowlist (jst_policy default-deny). */
#ifndef LORD_JS_CUBE_H
#define LORD_JS_CUBE_H

#include "quickjs.h"

typedef struct {
    float (*aspect)(void);      /* the main GPU display's width / height (the prism's shape); 0 when none */
    void (*opened)(void);       /* after a successful open: main.c takes the input grab and schedules frames */
} JsCubeHost;
void js_cube_host(const JsCubeHost *h);
void js_cube_register(JSContext *c, JSValue lord);

#endif
