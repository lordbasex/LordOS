/* upsproto.h — what lord-server and lord-upscale agree on for an image upscaling job (docs/AI.md "Image"; AGENTS.md
 * "lord-upscale"). Plain C, no ncnn: lord-server checks with it what it sends and what comes back, the helper checks
 * the request with the same code, and tests/upscale_proto_test.c fuzzes it.
 *
 * A job is one DQ_UPSCALE request on lord-doc's wire (src/doc/proto.h) to a lord-upscale session:
 *   fd 0: a memfd with exactly w × h premultiplied ARGB32 pixels (stride w × 4), the picture lord-media decoded;
 *   JSON {"w","h","model":"x4plus"|"x4plus-anime","tile":0|32..UPS_TILE_MAX,"threads":0|1..UPS_THREADS_MAX}.
 * The answer is DR_PROG {"done","total"} once per tile, then DR_IMG {"w","h","backend":"vulkan"|"cpu"} with the
 * result (premultiplied ARGB32 in a sealed memfd), or DR_ERR with one code of a closed list.
 *
 * Limits (the maintainer's design, 2026-11-28: "up to 4×, capped at 3840×2160"):
 *   - the input is at most UPS_IN_MAX_SIDE on a side and UPS_IN_MAX_PIXELS in all (Full HD's area): Real-ESRGAN is for
 *     small pictures, and a larger one would come out barely larger after the cap;
 *   - the network always enlarges 4×; the result is then scaled down (area filter, same aspect) to at most
 *     UPS_OUT_MAX_PIXELS (3840 × 2160's area) and UPS_OUT_MAX_SIDE on a side, for both models. 1920×1080 → 3840×2160,
 *     960×540 → 3840×2160 (the whole 4×), 640×480 → 2560×1920. */
#ifndef LORD_UPSCALE_PROTO_H
#define LORD_UPSCALE_PROTO_H

#include <stddef.h>
#include <stdint.h>

#define UPS_SCALE          4
#define UPS_IN_MAX_SIDE    4096
#define UPS_IN_MAX_PIXELS  (1920L * 1080L)
#define UPS_OUT_MAX_SIDE   7680
#define UPS_OUT_MAX_PIXELS (3840L * 2160L)
#define UPS_TILE_MIN       32
#define UPS_TILE_MAX       400
#define UPS_TILE_PAD       10                 /* each tile is read with this many pixels of its neighbours around it */
#define UPS_THREADS_MAX    64
#define UPS_PARAM_MAX      (1L << 20)         /* a model's .param, bytes */
#define UPS_BIN_MAX        (128L << 20)       /* a model's .bin, bytes */

enum { UPS_MODEL_NONE = 0, UPS_MODEL_X4PLUS, UPS_MODEL_ANIME, UPS_MODEL_COUNT };

/* refusals, also the DR_ERR codes (ups_err_name) */
enum { UPS_OK = 0, UPS_E_REQUEST, UPS_E_SIZE, UPS_E_TOO_LARGE, UPS_E_MODEL, UPS_E_PIXELS, UPS_E_MEMORY, UPS_E_ENGINE,
       UPS_E_COUNT };

typedef struct {
    int w, h;                /* the input */
    int model;               /* UPS_MODEL_* */
    int tile;                /* 0: the helper chooses */
    int threads;             /* 0: the helper chooses */
    int out_w, out_h;        /* what comes back (ups_out_size) */
} UpsReq;

/* "x4plus" → UPS_MODEL_X4PLUS, "x4plus-anime" → UPS_MODEL_ANIME, anything else UPS_MODEL_NONE */
int ups_model_id(const char *name);
const char *ups_model_name(int model);          /* NULL for an unknown one */
/* the model's files in the models folder: "realesrgan-x4plus.param" / ".bin"; NULL for an unknown one */
const char *ups_model_param(int model);
const char *ups_model_bin(int model);
const char *ups_err_name(int err);              /* "bad-request", "too-large", … */

/* The result's size for a w × h input: 4× scaled down to the caps, the aspect kept (each side at least 1).
 * UPS_OK, UPS_E_SIZE (a side < 1) or UPS_E_TOO_LARGE (over the input's caps). */
int ups_out_size(long w, long h, int *out_w, int *out_h);

/* The request's JSON (len bytes, not necessarily NUL-terminated) and the size of the pixels' memfd, checked: every
 * field of the right type and range, no field it doesn't know, the memfd at least w × h × 4 bytes. UPS_OK and *out
 * filled, or a refusal. */
int ups_parse_request(const char *json, size_t len, uint64_t fd_size, UpsReq *out);

/* Writes the request's JSON for r (w, h, model, tile, threads) into buf. Its length, or 0 if it doesn't fit. */
size_t ups_format_request(const UpsReq *r, char *buf, size_t cap);

/* lord-server's check of the helper's DR_IMG: exactly the size the request said, a backend of the closed list.
 * backend (may be NULL) gets "vulkan" or "cpu". UPS_OK or UPS_E_REQUEST. */
int ups_check_reply(const char *json, size_t len, const UpsReq *r, char *backend, size_t bn);

/* Tiles of t × t pixels over a w × h input: how many. 0 for bad arguments. */
int ups_tile_count(int w, int h, int t);

/* The tile size for a device with `budget_mb` of memory (0: the processor). As upstream's realesrgan-ncnn-vulkan:
 * 200 from 1900 MB, 100 from 550, 64 from 190, else 32; the processor 128. */
int ups_auto_tile(long budget_mb, int on_gpu);

/* Area-average scale of premultiplied ARGB32 from sw × sh to dw × dh (dw ≤ sw, dh ≤ sh): every output pixel is the
 * exact coverage-weighted mean of the input pixels under it. */
void ups_area_downscale(const uint32_t *src, int sw, int sh, uint32_t *dst, int dw, int dh);

#endif
