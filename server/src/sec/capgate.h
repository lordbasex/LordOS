/* capgate.h — whether this lord-server may reach a camera or a microphone at all (docs/HANDS.md "QA mode").
 *
 * A QA desktop (lord-server --headless --hands-qa, started by lordos-mcp --headless) is a private desktop nobody sees,
 * used by an agent alone: it gets no camera and no microphone (maintainer, 2026-12-04). main.c closes the gate once,
 * before anything runs, and nothing opens it again for the life of the process. Every place in lord-server that opens
 * a video4linux node or starts a capture stream asks here, so there is one rule and one place to test:
 *
 *   capgate_video_open   the only open(2) of a /dev/video* node in lord-server (the camera list, the Camera, LordOS
 *                        Studio and its loopback, an isolated app's camera, the V4L2 decoder probe);
 *   capgate_closed       before a capture stream over PipeWire's PulseAudio protocol (media/maudio.c: every recording,
 *                        Dictation, a call's and a machine's microphone, a monitor of what plays too; sound/snd.c: the
 *                        input level meter and the spectrum) and before a USB camera or sound device goes into a
 *                        machine (ui/js_vm.c).
 *
 * With the gate closed the apps see what a computer without a camera or a microphone shows: an empty camera list, a
 * device that does not open (ENODEV), no capture stream. tests/capgate_test.c checks the gate and that no other file in
 * src/ opens a video node; tests/hands_e2e.py checks that no process of a QA desktop holds one.
 *
 * It is not a sandbox: a program started on that desktop (a Terminal, a Linux app) is the same user and can still open
 * the devices itself (docs/HANDS.md "QA mode": real isolation needs namespaces). */
#ifndef LORD_SEC_CAPGATE_H
#define LORD_SEC_CAPGATE_H

/* closes the gate for good (--hands-qa); there is no way to open it again */
void capgate_close(void);
int  capgate_closed(void);

/* open(dev, flags) for a video4linux node ("/dev/video" and one or two digits); -1 with ENODEV while the gate is
 * closed, -1 with EINVAL for any other path */
int  capgate_video_open(const char *dev, int flags);

#endif
