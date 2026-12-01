/* mailimpp.h — the parsers of lord-mailimport (docs/MAIL.md "Import and export"; approved by the maintainer on
 * 2026-11-30, Mail roadmap stage 7): mbox (mboxo/mboxrd, Thunderbird, Apple Mail's .mbox/mbox), one .eml (a message of
 * a Maildir folder is one), and Outlook's .pst (Unicode PST, [MS-PST]). Pure code over a buffer: every input is hostile,
 * every offset and size is checked against the file, every loop and allocation is bounded. Also the request and answer
 * lines of the helper, read strictly by lord-server (mailimpc.c) and lord-maild (mailimpd.c). */
#ifndef LORD_MAIL_MAILIMPP_H
#define LORD_MAIL_MAILIMPP_H

#include <stddef.h>
#include <stdint.h>

enum { MI_MBOX = 1, MI_EML, MI_PST };

#define MI_MSG_MAX      (64u << 20)     /* one message; a bigger one is skipped and counted */
#define MI_CHUNK_MAX    (64u << 20)     /* the output of one run (at least one message) */
#define MI_FOLDER_MAX   256             /* a PST folder's name (UTF-8 bytes) */
#define MI_LINE_MAX     160

/* One message for the output. folder: the PST folder's name ("" for mbox/eml). Returns 0 to go on, 1 to stop here
 * (the chunk is full: the same message is the next run's first), -1 on a write error. */
typedef int (*MiEmit)(void *ctx, const char *folder, const uint8_t *msg, size_t len);

typedef struct {
    uint64_t count;     /* messages written */
    uint64_t skipped;   /* too large, broken or not mail (contacts, appointments…) */
    uint64_t next;      /* the cursor for the next run: a byte offset (mbox) or a message ordinal (pst) */
    int done;           /* nothing left after next */
    char error[24];     /* "" or why the file can't be read: "format", "pst-version", "pst-encryption", "pst-corrupt" */
} MiResult;

/* Runs from cursor `from`; stops when emit returns 1 or the file ends. 0, or -1 with r->error set. */
int mi_mbox(const uint8_t *f, size_t n, uint64_t from, MiEmit emit, void *ctx, MiResult *r);
int mi_eml(const uint8_t *f, size_t n, uint64_t from, MiEmit emit, void *ctx, MiResult *r);
int mi_pst(const uint8_t *f, size_t n, uint64_t from, MiEmit emit, void *ctx, MiResult *r);

/* "<mbox|eml|pst> <cursor> <max bytes>\n" */
int  mi_request_line(int fmt, uint64_t cursor, uint64_t max, char *out, size_t cap);
int  mi_request_parse(const char *s, size_t n, int *fmt, uint64_t *cursor, uint64_t *max);
/* "ok <count> <skipped> <next> <0|1>\n" or "error <[a-z-]{1,23}>\n" */
int  mi_answer_line(const MiResult *r, char *out, size_t cap);
int  mi_answer_parse(const char *s, size_t n, MiResult *r);

/* The output of a run, one frame per message: "M <len> <folder as lower hex, or ->\n" + len bytes + "\n".
 * mi_frame_next reads one frame from buf at *pos (0 ok, 1 end, -1 malformed); folder gets the decoded name. */
int  mi_frame_head(size_t len, const char *folder, char *out, size_t cap);
int  mi_frame_next(const uint8_t *buf, size_t n, size_t *pos, const uint8_t **msg, size_t *len, char *folder, size_t fcap);

/* mbox export: the "From " line for a message and the body with every line matching ^>*From  quoted once more
 * (mboxrd). Returns malloc'd text, NULL on overflow. */
char *mi_mbox_entry(const char *raw, size_t len, const char *from_addr, int64_t date, size_t *out_len);

#endif
