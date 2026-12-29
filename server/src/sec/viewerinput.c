/* viewerinput.c — see viewerinput.h */
#include "viewerinput.h"

static int last, delivering;

void viewer_press(int viewer) { last = viewer; }
void viewer_deliver(int on) { delivering = on; }
int  viewer_owns_input(void) { return delivering || last; }
