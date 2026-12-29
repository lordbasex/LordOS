/* lm.h — lord-media: the LordOS media helper (see docs/MEDIA.md).
 *
 * It's the only LordOS program that links FFmpeg (libavcodec, libavformat, libswscale,
 * libswresample) and libva, and only to decode and encode: the player, the
 * synchronization and the UI are our own. lord-server launches it on demand, with a fixed path and no
 * arguments; it runs as the user, in the helpers' shared sandbox
 * (sec/sandbox.c, sandbox_apply_helper): no network, no opening files (only the descriptors that
 * lord-server passes it, including PipeWire, the render node and the camera) and with seccomp. If it crashes, the
 * desktop goes on: lord-server only sees that the socket closed. */
#ifndef LORD_MEDIA_LM_H
#define LORD_MEDIA_LM_H

#include "../proto.h"
#include "../../errcode.h"

#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/frame.h>

#define LM_SOCK 3                       /* the socket with lord-server */

extern int lm_debug;
#ifdef LM_NET
#define LM_WHO "lord-stream"
#elif defined(LM_STUDIO)
#define LM_WHO "lord-studio"
#else
#define LM_WHO "lord-media"
#endif
#define LM_LOG(...) do { fprintf(stderr, LM_WHO "[%d]: ", (int)getpid()); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } while (0)
#define LM_DBG(...) do { if (lm_debug) LM_LOG(__VA_ARGS__); } while (0)

double lm_now_ms(void);                 /* monotonic clock */


/* ---- I/O (lm_io.c) ---- */
/* Opens an input file that's already open (fd) with FFmpeg, without paths. */
AVFormatContext *lm_open_input(int fd, char *err, size_t errlen);
void lm_close_input(AVFormatContext **fmt);
#ifdef LM_NET
/* lord-stream only: an address checked against streamurl.h; network protocols only; every wait bounded */
AVFormatContext *lm_open_url(const char *url, const char *params, char *err, size_t errlen);
/* asks FFmpeg to check the server's certificate (system CAs, host name) on a network open (lm_io.c) */
void lm_tls_verify(AVDictionary **o);
void lm_net_deadline(double ms_from_now);      /* 0: none; reads past it give up (the stream is lost) */
extern volatile int lm_net_abort;              /* set when lord-server stops it: FFmpeg's waits return */
#endif
/* Output context over an fd (with seek if the fd allows it). */
AVFormatContext *lm_open_output(int fd, const char *format);
int  lm_close_output(AVFormatContext *oc, int write_trailer);
/* sealed memfd (can't shrink) of n bytes, mapped RW. */
int  lm_memfd(size_t n, void **map, const char *name);
int  lm_write_all(int fd, const void *p, size_t n);

/* VA-API: FFmpeg device over the render node lord-server passed (or NULL). */
AVBufferRef *lm_vaapi_device(int render_fd);
int lm_hwaccel_is(const char *params, const char *name);
/* /dev/videoN and /dev/mediaN of the Pi 5's HEVC decoder (rpi-hevc-dec) from sysfs; 0 if found. */
int lm_hevc_dec_paths(char *video, size_t vn, char *media, size_t mn);
/* Acceleration by name (parameter hwaccel=vaapi|v4l2request|none): NULL = software. */
AVBufferRef *lm_hw_device(const char *accel, int fd);
/* The name requested in the parameters ("vaapi" if it doesn't say; "none" if hw=0). */
const char *lm_hw_accel(const char *params, char *buf, size_t n);

/* Minimal JSON (writing) */
typedef struct { char *d; size_t len, cap; } LmBuf;
void lm_buf_printf(LmBuf *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void lm_buf_str(LmBuf *b, const char *s);      /* JSON string with escapes */
void lm_buf_free(LmBuf *b);

/* Replies to lord-server. A failed result's payload and every error are code lines (../../errcode.h),
 * never prose: the UI translates them (errors.media.*). Details go to the log (LM_LOG). */
void lm_result(uint32_t id, int status, const char *payload, int fd);
void lm_error(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* ---- images (lm_image.c) ---- */
/* Decodes the first frame (image or video at pos_ms) to BGRA. */
AVFrame *lm_decode_still(AVFormatContext *fmt, int64_t pos_ms, int *orientation, int prefer_cover);
/* Scales/converts a frame to BGRA (premultiplied if it has alpha) of the requested size. */
AVFrame *lm_to_bgra(const AVFrame *src, int w, int h, int premultiply);
/* Encodes BGRA to png/jpeg into an fd. */
int  lm_encode_image(const AVFrame *bgra, const char *format, int quality, int out_fd);
void lm_probe_json(AVFormatContext *fmt, LmBuf *b);

/* ---- frame output to lord-server (lm_out.c) ---- */
void lm_out_init(int native);           /* native: original size (without scaling to the box) */
void lm_out_format(int fmt);           /* MF_BGRA or MF_NV12 from the next frame on (MM_FORMAT) */
int  lm_out_present(AVFrame *f, int64_t pts);   /* 0 presented, 1 dropped (no slot), -1 error */
void lm_out_ack(uint32_t id);
int  lm_out_box(int w, int h);          /* MM_SIZE; 1 if it changed */
int  lm_out_redraw(void);
int  lm_out_has_box(void);
int  lm_out_has_last(void);
const AVFrame *lm_out_last(void);

/* ---- H.264/AAC encoder into MP4 (lm_enc.c) ---- */
typedef struct LmEnc LmEnc;
LmEnc *lm_enc_open(int out_fd, int w, int h, int fps, AVBufferRef *hw, int audio_rate, int audio_ch, char *err, size_t errlen);
int    lm_enc_video(LmEnc *e, const AVFrame *f, int64_t t_ms);  /* any format: it's converted */
int    lm_enc_audio(LmEnc *e, const int16_t *pcm, int samples);
int64_t lm_enc_close(LmEnc *e);         /* writes the trailer; returns the duration in ms (or <0) */
const char *lm_enc_name(const LmEnc *e);

/* ---- microphone: ring that lord-server fills (lm_io.c) ---- */
struct ARingHdr;
/* Maps and validates the ring (mono, 48 kHz). NULL if it's unusable. */
void *lm_mic_ring(int fd, size_t *len);
/* Calls fn with whatever has arrived (s16 mono). */
void lm_mic_drain(void *ring, void (*fn)(const int16_t *pcm, int samples));

/* ---- jobs ---- */
void lm_worker(void);                                   /* lm_job.c */
void lm_player(const char *params, int fd, int pulse, int render);      /* lm_play.c */
#ifdef LM_NET
void ls_m3u(const char *params);                                       /* ../stream/ls_m3u.c */
#endif
void lm_screenrec(const char *params, int out, int pulse, int render);  /* lm_rec.c */
void lm_camera(const char *params, int dev, int render);                /* lm_cam.c */
/* the capture itself (lm_cam.c): our own V4L2 with MJPEG decoded by libavcodec; the camera job and lord-studio's
 * loopback output use it. open: code is the error's code line on failure; dev stays the caller's (close it after). */
typedef struct LmCam LmCam;
LmCam *lm_cam_open(int dev, int want_w, int want_h, const char **code);
LmCam *lm_cam_open_fps(int dev, int want_w, int want_h, int fps, const char **code);
void lm_cam_size(const LmCam *c, int *w, int *h, uint32_t *pixfmt);
const char *lm_cam_card(const LmCam *c);
int  lm_cam_read(LmCam *c, AVFrame *frame);     /* after POLLIN, POLLERR or POLLHUP: 1 a picture, 0 none, -1 the device went away */
/* the same, but the buffer as the camera gave it (MJPEG, not decoded) goes to out, only during the call */
int  lm_cam_read_raw(LmCam *c, void (*out)(void *arg, const uint8_t *p, size_t n), void *arg);
void lm_cam_close(LmCam *c);
#ifdef LM_DROIDCAM
void lm_droidcam(const char *params, int loop);                         /* lm_droidcam.c */
#endif
void lm_audiorec(const char *params, int out, int pulse);               /* lm_rec.c */
void lm_hwprobe(const int *render, int n_render);                       /* lm_hwprobe.c */
void lm_stream(const char *params, int ring, const int *render, int nrender);   /* lm_stream.c */
/* the remote desktop's software encoder with its own settings (libx264, or libvpx for VP8), for LordBench */
AVCodecContext *lm_stream_sw_encoder(int vp8, int w, int h, int fps, unsigned kbps);
void lm_live(const char *params, int link, int ring);                   /* lm_live.c */
void lm_vbench(const char *params);                                     /* lm_vbench.c */
#ifdef LM_STUDIO
/* lord-studio (../studio/stcam.c): LordOS Studio's pipeline on the camera's pictures */
int  stcam_init(int model_fd, int face_fd, int render);   /* reads and checks the models (BlazeFace: -1 none); the render node stays the caller's */
void stcam_config(const MediaMsg *m);           /* MM_STUDIO */
void stcam_background(int fd);                  /* MM_STUDIO_BG: takes the fd */
AVFrame *stcam_frame(AVFrame *f);               /* the picture with the effects (BGRA), or f itself */
void stcam_tick(void);                          /* MM_STUDIO_STATS once a second */
void stcam_probe(int bg);                        /* probe=1: a self-test without a camera; bg: a background file to play, or -1 */
/* loopback=1: LordOS Studio's camera for every app (docs/CAMERA-STUDIO-PLAN.md 2.2): the loopback's output, the idle
 * card, the readers (MM_STUDIO_READERS) and the real camera only when lord-server sends it (MM_STUDIO_CAM) */
void stcam_hub(const char *params, int loop, int render);
void stcam_free(void);
#endif

#endif
