/* sttseg.h — cutting a dictation into pieces at the pauses (docs/VOICE.md "Dictation": the text appears while the
 * person speaks). A plain energy detector over 20 ms frames of the 16 kHz audio lord-server already holds, with a noise
 * floor that follows the room: when speech is followed by STT_SEG_PAUSE_MS of quiet, what was said is one piece for
 * lord-stt. A stretch with no pause is cut at STT_SEG_MAX_SECONDS, at the quietest point of its last seconds. Quiet and
 * noise alone never make a piece. Plain C, no I/O: tests/stt_seg_test.c runs it under ASan and UBSan. */
#ifndef LORD_STT_SEG_H
#define LORD_STT_SEG_H

#include "sttproto.h"

#define STT_SEG_FRAME        (STT_RATE / 50)        /* 20 ms */
#define STT_SEG_PAUSE_MS     1200                   /* this much quiet after speech ends a piece */
#define STT_SEG_PAD_MS       300                    /* kept before the first and after the last word of a piece */
#define STT_SEG_MIN_SPEECH_MS 200                   /* less speech than this is a click or a cough: no piece */
#define STT_SEG_ONSET_FRAMES 3                      /* consecutive loud frames that count as speech starting */
#define STT_SEG_MAX_SECONDS  28                     /* a piece with no pause is cut here (Whisper's window is 30 s) */
#define STT_SEG_LOOKBACK_MS  6000                   /* … at the quietest point of its last seconds */
#define STT_SEG_MAX_SAMPLES  ((size_t)STT_RATE * STT_SEG_MAX_SECONDS)
#define STT_SEG_MAX_FRAMES   (STT_SEG_MAX_SAMPLES / STT_SEG_FRAME)
#define STT_SEG_FLOOR_MIN    0.0001                 /* the noise floor's range (RMS, full scale 1) */
#define STT_SEG_FLOOR_MAX    0.2
#define STT_SEG_RATIO        3.0                    /* speech is this many times the floor (about 9.5 dB) … */
#define STT_SEG_ABS_MIN      0.0035                 /* … and never under this (about -49 dBFS) */
#define STT_SEG_STEADY_FRAMES 100                   /* 2 s of loud frames with no gap: more likely a noise than speech */
#define STT_SEG_CAL_FRAMES   15                     /* the first 300 ms measure the room: never speech */

typedef struct {
    float pcm[STT_SEG_MAX_SAMPLES];     /* the piece being heard: n samples, the first nf frames looked at */
    size_t n, nf;
    float rms[STT_SEG_MAX_FRAMES];
    unsigned char sp[STT_SEG_MAX_FRAMES];   /* the frame was speech */
    double floor;                       /* the room's noise (RMS) */
    double cal;                         /* the first STT_SEG_CAL_FRAMES frames set it: their energy, summed */
    int seen;
    int started;                        /* speech began in this piece */
    int run;                            /* loud frames in a row */
    size_t speech, quiet;               /* speech frames in the piece; quiet frames since the last speech */
    unsigned long idle_frames;          /* frames since the last speech, over every piece */
    int level;                          /* the last frame's loudness, 0–100 (stt_level) */
} SttSeg;

/* a piece is ready: n samples at 16 kHz, valid only during the call */
typedef void (*SttSegEmit)(void *u, const float *pcm, size_t n);

void stt_seg_init(SttSeg *s);
/* n more samples; emit is called for every piece that ends inside them, in order */
void stt_seg_feed(SttSeg *s, const float *in, size_t n, SttSegEmit emit, void *u);
/* the end (Stop): what was said since the last piece, if anything was */
void stt_seg_flush(SttSeg *s, SttSegEmit emit, void *u);
/* ms of quiet since the last speech (since the start when nothing was said yet) */
unsigned long stt_seg_idle_ms(const SttSeg *s);

/* A piece's text that is one of the lines Whisper writes for audio with no words (the credits of the subtitles it
 * learned from): 1 to drop it. Only whole, short texts; text is what stt_text_clean left. */
int stt_text_is_filler(const char *text);

#endif
