/* portal_away_stubs.c — what src/remote/mirror.c calls besides the portal and the sharing API, for portal_away_test.c: nothing happens in them.
 * A file of its own: these headers and the harness's stand-ins don't mix. */
#include <stddef.h>
#include <stdint.h>
#include "../src/par.h"
#include "../src/canvas.h"
#include "../src/cube/guard.h"
#include "../src/hands/hands.h"
#include "../src/media/mstream.h"
#include "../src/safe/safe.h"
#include "../src/secret/secfield.h"
#include "../src/secret/seckeep.h"
#include "../src/vault/vclient.h"
int canvas_parallel_on(void) { return 0; }
void par_rows(int j0, int j1, ParFn fn, void *ctx) { fn(ctx, j0, j1); }
void cube_guard_session(const char *json) { (void)json; }
void hands_away(void) {}
int safe_moment(const char *why) { (void)why; return 0; }
void secfield_wipe_all(void) {}
void seckeep_wipe_all(void) {}
void vc_lock_all(const char *why) { (void)why; }
void vc_session_password(const char *pass) { (void)pass; }
void mstream_init(const MStreamOut *out) { (void)out; }
void mstream_want(int codec, int viewers, int audio, unsigned kbps, int fps) { (void)codec; (void)viewers; (void)audio; (void)kbps; (void)fps; }
void mstream_frame(const uint32_t *px, int stride, int w, int h, const int *box) { (void)px; (void)stride; (void)w; (void)h; (void)box; }
void mstream_frame_gone(void) {}
void mstream_keyframe(int codec) { (void)codec; }
void mstream_tick(void) {}
double mstream_timeout(void) { return -1; }
int mstream_info(int codec, int *hw, int *fps, long *enc100) { (void)codec; (void)hw; (void)fps; (void)enc100; return 0; }
