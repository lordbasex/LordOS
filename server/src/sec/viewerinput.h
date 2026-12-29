/* viewerinput.h — is what happens now the doing of someone who looks at this session from another place? (the remote desktop,
 * remote/mirror.c, and the screen-sharing API, share/share.h) A few answers are only for the person at the computer: which
 * program may share the screen, and what it gets to see (lord.portal.castAllow, cast, shot and color; docs/WAYLAND.md). A
 * viewer sees those questions as anybody does; main.c, where every input enters, says here whose each press is. */
#ifndef LORD_SEC_VIEWERINPUT_H
#define LORD_SEC_VIEWERINPUT_H

/* A key or a button went down: a viewer's (1), or of a device of this computer (0). */
void viewer_press(int viewer);
/* The button event handed to JavaScript now is a viewer's (1), or that is over (0). */
void viewer_deliver(int on);
/* 1 while a viewer's button event is being handled, and after a viewer's press until one of this computer's (what a
 * handler leaves for later is still theirs). */
int  viewer_owns_input(void);

#endif
