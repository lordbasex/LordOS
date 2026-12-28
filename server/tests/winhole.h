/* winhole.h: what tests/winhole_gpu.c gives tests/winhole_test.c. */
#ifndef WINHOLE_H
#define WINHOLE_H
#include "../src/canvas.h"
#include <stdint.h>
/* the frame the GPU shows for this UI scene: its pixels top-down in px (scene->w × scene->h). 0 on success */
int winhole_compose(const Canvas *scene, void (*layer)(int), uint32_t *px);
const char *winhole_renderer(void);
#endif
