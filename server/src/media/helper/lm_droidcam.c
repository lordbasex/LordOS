/* lm_droidcam.c — the camera for Android apps (MK_DROIDCAM; docs/ANDROID-CAMERA.md, LordOS-bridge X22).
 *
 * One lord-media per session writes the person's "LordOS Android" v4l2loopback device, which lord-droid lends to their
 * Android. Two fds, both opened and checked by lord-server: the loopback, at the start, and the real camera, only while
 * lord-server says so (MM_STUDIO_CAM, the same message as LordOS Studio's hub). The device takes one format for good,
 * MJPEG 1280×720 at 30, because Android's camera service takes nothing else and asks only once.
 *
 * Nothing is written while nobody reads: v4l2loopback's client-usage event says when a reader comes, lord-server hears
 * it (MM_STUDIO_READERS) and decides. A camera that gives MJPEG at that size goes through untouched; any other is decoded,
 * fitted and encoded here. Until the camera's first picture, and whenever it isn't to be seen, a reader gets a card. */
#ifdef LM_DROIDCAM                        /* lord-media only: not lord-studio, not lord-stream */
#include "lm.h"
#include "../droidcamhub.h"
#include "../studio/stout.h"              /* the cards, the client-usage event */

#include <errno.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>

#define CARD_MS 200                       /* a reader without a camera gets 5 cards a second: its app stays alive */
#define JPEG_MAX ((size_t)DROIDCAM_W * DROIDCAM_H * 2)

static struct {
    AVCodecContext *enc;
    AVFrame *pic;                         /* DROIDCAM_W × DROIDCAM_H, full-range 4:2:0 */
    AVPacket *pkt;
    struct SwsContext *sws;
    int64_t n;
} mj;

static int mj_init(void) {
    const AVCodec *c = avcodec_find_encoder(AV_CODEC_ID_MJPEG);
    mj.enc = c ? avcodec_alloc_context3(c) : NULL;
    mj.pic = av_frame_alloc();
    mj.pkt = av_packet_alloc();
    if (!mj.enc || !mj.pic || !mj.pkt) return -1;
    mj.enc->width = DROIDCAM_W;
    mj.enc->height = DROIDCAM_H;
    mj.enc->pix_fmt = AV_PIX_FMT_YUVJ420P;
    mj.enc->time_base = (AVRational){ 1, DROIDCAM_FPS };
    mj.enc->flags |= AV_CODEC_FLAG_QSCALE;
    mj.enc->global_quality = 4 * FF_QP2LAMBDA;
    mj.enc->thread_count = 2;
    mj.enc->thread_type = FF_THREAD_SLICE;                /* no frame of delay */
    if (avcodec_open2(mj.enc, c, NULL) < 0) return -1;
    mj.pic->format = AV_PIX_FMT_YUVJ420P;
    mj.pic->width = DROIDCAM_W;
    mj.pic->height = DROIDCAM_H;
    return av_frame_get_buffer(mj.pic, 0) < 0 ? -1 : 0;
}

static void mj_free(void) {
    avcodec_free_context(&mj.enc);
    av_frame_free(&mj.pic);
    av_packet_free(&mj.pkt);
    sws_freeContext(mj.sws);
    mj.sws = NULL;
}

/* src fitted into the device's size, black around it, as a JPEG in mj.pkt (unref it after); 0 or -1 */
static int mj_encode(const AVFrame *src) {
    int x, y, w, h;
    if (droidcam_fit(src->width, src->height, DROIDCAM_W, DROIDCAM_H, &x, &y, &w, &h)) return -1;
    mj.sws = sws_getCachedContext(mj.sws, src->width, src->height, src->format, w, h, AV_PIX_FMT_YUVJ420P, SWS_BILINEAR, NULL, NULL, NULL);
    if (!mj.sws || av_frame_make_writable(mj.pic) < 0) return -1;
    if (w != DROIDCAM_W || h != DROIDCAM_H) {
        memset(mj.pic->data[0], 0, (size_t)mj.pic->linesize[0] * DROIDCAM_H);
        for (int k = 1; k < 3; k++) memset(mj.pic->data[k], 128, (size_t)mj.pic->linesize[k] * (DROIDCAM_H / 2));
    }
    uint8_t *dst[4] = { mj.pic->data[0] + (size_t)y * mj.pic->linesize[0] + x, mj.pic->data[1] + (size_t)(y / 2) * mj.pic->linesize[1] + x / 2,
                        mj.pic->data[2] + (size_t)(y / 2) * mj.pic->linesize[2] + x / 2, NULL };
    sws_scale(mj.sws, (const uint8_t *const *)src->data, src->linesize, 0, src->height, dst, mj.pic->linesize);
    mj.pic->pts = mj.n++;
    mj.pic->quality = mj.enc->global_quality;
    if (avcodec_send_frame(mj.enc, mj.pic) < 0 || avcodec_receive_packet(mj.enc, mj.pkt) < 0) return -1;
    if (mj.pkt->size > 0 && (size_t)mj.pkt->size <= JPEG_MAX) return 0;
    av_packet_unref(mj.pkt);
    return -1;
}

static int put(int loop, const uint8_t *p, size_t n) {
    ssize_t r;
    do r = write(loop, p, n);
    while (r < 0 && errno == EINTR);
    if (r != (ssize_t)n && errno != EAGAIN) LM_DBG("android camera: write: %s", strerror(errno));
    return r == (ssize_t)n ? 0 : -1;
}

typedef struct { int loop, sent; } RawOut;
/* a camera's own JPEG straight to the device */
static void raw_out(void *arg, const uint8_t *p, size_t n) {
    RawOut *o = arg;
    size_t len = droidcam_jpeg(p, n, JPEG_MAX);
    if (len) o->sent = !put(o->loop, p, len);
}

/* the two cards, as JPEGs of our own; 0 or -1 */
static int make_cards(uint8_t *card[2], size_t len[2]) {
    AVFrame *b = av_frame_alloc();
    if (!b) return -1;
    b->format = AV_PIX_FMT_BGRA;
    b->width = DROIDCAM_W;
    b->height = DROIDCAM_H;
    int ok = av_frame_get_buffer(b, 0) >= 0;
    uint8_t *tight = ok ? malloc((size_t)DROIDCAM_W * DROIDCAM_H * 4) : NULL;
    for (int k = 0; ok && k < 2; k++) {
        ok = tight != NULL;
        if (!ok) break;
        st_card_bgra(k ? ST_CARD_OFF : ST_CARD_IDLE, tight, DROIDCAM_W, DROIDCAM_H);
        av_image_copy_plane(b->data[0], b->linesize[0], tight, DROIDCAM_W * 4, DROIDCAM_W * 4, DROIDCAM_H);
        ok = !mj_encode(b);
        if (!ok) break;
        len[k] = (size_t)mj.pkt->size;
        card[k] = malloc(len[k]);
        if (card[k]) memcpy(card[k], mj.pkt->data, len[k]);
        av_packet_unref(mj.pkt);
        ok = card[k] != NULL;
    }
    free(tight);
    av_frame_free(&b);
    return ok ? 0 : -1;
}

/* The device keeps its last pictures and would hand them to the next reader: once the camera is closed they are cards.
 * More of them than any buffer count the module takes (max_buffers, 4 in our file). */
static void forget_pictures(int loop, const uint8_t *card, size_t n) {
    for (int i = 0; i < 32; i++) put(loop, card, n);
}

static void failed(const char *why) {
    LM_LOG("android camera: %s", why);
    lm_error("camera.startFailed");
    mp_sendv(LM_SOCK, MM_STATE, 0, MS_FAILED, 0, 0, 0);
}

/* the fixed format and frame rate, before anything is written */
static int set_format(int loop) {
    struct v4l2_format f;
    memset(&f, 0, sizeof f);
    f.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
    f.fmt.pix.width = DROIDCAM_W;
    f.fmt.pix.height = DROIDCAM_H;
    f.fmt.pix.pixelformat = V4L2_PIX_FMT_MJPEG;
    f.fmt.pix.field = V4L2_FIELD_NONE;
    f.fmt.pix.sizeimage = (uint32_t)JPEG_MAX;
    f.fmt.pix.colorspace = V4L2_COLORSPACE_JPEG;
    if (ioctl(loop, VIDIOC_S_FMT, &f) || f.fmt.pix.pixelformat != V4L2_PIX_FMT_MJPEG || f.fmt.pix.width != DROIDCAM_W || f.fmt.pix.height != DROIDCAM_H)
        return -1;
    struct v4l2_streamparm p;
    memset(&p, 0, sizeof p);
    p.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
    p.parm.output.timeperframe.numerator = 1;
    p.parm.output.timeperframe.denominator = DROIDCAM_FPS;
    if (ioctl(loop, VIDIOC_S_PARM, &p)) LM_DBG("android camera: S_PARM: %s", strerror(errno));
    return 0;
}

/* every waiting client-usage event; 1 when there is something to tell */
static int usage(int loop, DroidCamUse *use) {
    int changed = 0;
    struct v4l2_event ev;
    for (int k = 0; k < 16; k++) {
        memset(&ev, 0, sizeof ev);
        if (ioctl(loop, VIDIOC_DQEVENT, &ev)) break;
        int n = st_client_usage(ev.type, ev.u.data, sizeof ev.u.data);
        if (n >= 0) changed |= droidcam_use_event(use, n, ev.sequence);
    }
    return changed;
}

static void tell(DroidCamUse *use, int cam_open, int show, int why) {
    int64_t v[6] = { use->readers, cam_open, show, why, use->arrived, 0 };
    if (!mp_send(LM_SOCK, MM_STUDIO_READERS, 0, v, NULL, 0, NULL, 0)) use->arrived = 0;
}

void lm_droidcam(const char *params, int loop) {
    uid_t uid = (uid_t)mp_param_int(params, "uid", -1);
    struct v4l2_capability cap;
    memset(&cap, 0, sizeof cap);
    /* lord-server checked it already; the helper doesn't trust that either: only this person's device, or the shared one */
    if (loop < 0 || ioctl(loop, VIDIOC_QUERYCAP, &cap) || strcmp((const char *)cap.driver, DROIDCAM_DRIVER) ||
        droidcam_card((const char *)cap.card, uid) < DROIDCAM_SHARED) { failed("not this person's Android loopback"); return; }
    if (set_format(loop)) { failed("the loopback refused MJPEG 1280x720 (another writer?)"); return; }
    struct v4l2_event_subscription sub;
    memset(&sub, 0, sizeof sub);
    sub.type = ST_EVENT_CLIENT_USAGE;
    sub.flags = V4L2_EVENT_SUB_FL_SEND_INITIAL;
    if (ioctl(loop, VIDIOC_SUBSCRIBE_EVENT, &sub)) { failed("this v4l2loopback doesn't say who reads (0.13 or later does)"); return; }
    uint8_t *card[2] = { NULL, NULL };
    size_t card_len[2] = { 0, 0 };
    AVFrame *frame = av_frame_alloc();
    LmCam *cam = NULL;
    int cam_fd = -1, passthrough = 0, show = 0, quiet = 0, why = DCW_NONE, stop = 0;
    DroidCamUse use = { 0 };
    long shown = 0;
    if (!frame || mj_init() || make_cards(card, card_len)) { failed("no JPEG encoder"); goto done; }
    /* one picture before the lend: from now on the device announces a camera that captures */
    if (put(loop, card[0], card_len[0])) { failed("the first picture wasn't written"); goto done; }
    mp_sendv(LM_SOCK, MM_STATE, 0, MS_PLAYING, 0, 0, 0);
    usage(loop, &use);                                      /* somebody may read already: Android outlived the last writer */
    tell(&use, 0, 0, DCW_NONE);
    static char payload[MP_PAYLOAD_MAX + 1];
    double next_card = 0;
    while (!stop) {
        /* a reader waits for a picture: the card, until the camera's first one (cam opens in a moment, or not at all) */
        int cards = use.readers > 0 && !quiet && (!cam || !shown);
        double now = lm_now_ms();
        int timeout = cards ? (int)(next_card > now ? next_card - now : 0) : -1;
        struct pollfd pf[3] = { { LM_SOCK, POLLIN, 0 }, { loop, POLLPRI, 0 }, { cam ? cam_fd : -1, POLLIN, 0 } };
        if (poll(pf, 3, timeout) < 0) { if (errno == EINTR) continue; break; }
        if (pf[0].revents & (POLLHUP | POLLERR)) break;
        int changed = 0;
        if (pf[0].revents & POLLIN) {
            MediaMsg m;
            int fds[MP_MAX_FDS], r;
            while ((r = mp_recv(LM_SOCK, &m, payload, sizeof payload, fds, 0)) != -1) {
                if (r == 0 || m.type == MM_STOP) stop = 1;
                else if (m.type == MM_STUDIO_CAM) {
                    int want = m.v[0] == DROIDCAM_SHOW_CAMERA ? DROIDCAM_SHOW_CAMERA : m.v[0] == DROIDCAM_SHOW_OFF ? DROIDCAM_SHOW_OFF : DROIDCAM_SHOW_IDLE;
                    quiet = m.v[2] == 1;
                    if (cam && (want != DROIDCAM_SHOW_CAMERA || fds[0] >= 0)) {
                        lm_cam_close(cam);
                        cam = NULL;
                        close(cam_fd);
                        cam_fd = -1;
                        if (fds[0] < 0) forget_pictures(loop, card[want == DROIDCAM_SHOW_OFF], card_len[want == DROIDCAM_SHOW_OFF]);
                        next_card = 0;
                    }
                    why = DCW_NONE;
                    shown = 0;
                    if (want == DROIDCAM_SHOW_CAMERA && fds[0] >= 0) {
                        const char *code = NULL;
                        errno = 0;
                        cam = lm_cam_open_fps(fds[0], DROIDCAM_W, DROIDCAM_H, DROIDCAM_FPS, &code);
                        int busy = errno == EBUSY;          /* a USB camera in use refuses the format already */
                        if (cam) {
                            int cw = 0, ch = 0;
                            uint32_t pf4 = 0;
                            lm_cam_size(cam, &cw, &ch, &pf4);
                            passthrough = pf4 == V4L2_PIX_FMT_MJPEG && cw == DROIDCAM_W && ch == DROIDCAM_H;
                            cam_fd = fds[0];
                            fds[0] = -1;
                            LM_LOG("android camera: open, %dx%d %.4s, %s", cw, ch, (const char *)&pf4, passthrough ? "as it comes" : "encoded here");
                        } else {
                            why = !busy && code && !strcmp(code, "camera.unsupportedFormat") ? DCW_FORMAT : DCW_BUSY;
                            LM_LOG("android camera: %s", code ? code : "not opened");
                        }
                    }
                    show = want;
                    changed = 1;
                }
                for (int i = 0; i < MP_MAX_FDS; i++) if (fds[i] >= 0) close(fds[i]);
                if (stop) break;
            }
        }
        if (pf[1].revents & (POLLERR | POLLHUP) && !(pf[1].revents & POLLPRI)) break;       /* the module goes away */
        if (pf[1].revents & POLLPRI) {
            int was = use.readers;
            if (usage(loop, &use)) {
                if (!was || use.arrived) next_card = 0;
                changed = 1;
            }
        }
        if (cam && (pf[2].revents & (POLLIN | POLLERR | POLLHUP))) {
            RawOut o = { loop, 0 };
            int got = passthrough ? lm_cam_read_raw(cam, raw_out, &o) : lm_cam_read(cam, frame);
            if (got < 0) {                                      /* unplugged: the card again, and lord-server hears it */
                LM_LOG("android camera: the camera went away");
                lm_cam_close(cam);
                cam = NULL;
                close(cam_fd);
                cam_fd = -1;
                why = DCW_GONE;
                forget_pictures(loop, card[0], card_len[0]);
                next_card = 0;
                changed = 1;
            } else if (got && passthrough) shown += o.sent;
            else if (got && !mj_encode(frame)) {
                shown += !put(loop, mj.pkt->data, (size_t)mj.pkt->size);
                av_packet_unref(mj.pkt);
            }
        }
        if (changed) tell(&use, cam != NULL, show, why);
        if (use.readers > 0 && !quiet && (!cam || !shown) && lm_now_ms() >= next_card) {
            int k = show == DROIDCAM_SHOW_OFF;
            put(loop, card[k], card_len[k]);
            next_card = lm_now_ms() + CARD_MS;
        }
    }
done:
    if (cam) { lm_cam_close(cam); close(cam_fd); forget_pictures(loop, card[0], card_len[0]); }
    av_frame_free(&frame);
    mj_free();
    free(card[0]);
    free(card[1]);
}
#endif
