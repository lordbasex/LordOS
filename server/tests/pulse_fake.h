/* pulse_fake.h — a pretend sound server for the tests: enough of the PulseAudio native protocol (sound/pulse.c) for
 * lord-server's sound client (sound/snd.c) and its recordings (media/maudio.c), with two microphones, an output and the
 * output's monitor that don't exist. No sound goes in or out of it.
 *
 * It says what it was asked for, one line each, in out:
 *   client NAME
 *   record STREAM SOURCE MEDIA        a recording stream: the source by name, by "#index", or "default"
 *   close STREAM                      that stream deleted
 *   gone CLIENTS STREAMS              a connection ended (how many are left, and how many of its streams were open)
 * and takes one command per line from in: "unplug NAME", "plug NAME", "hold" and "release" (answers to recording
 * streams kept and then given, as a slow server's), "level V" (a packet of samples of that level to every open stream).
 * The end of in ends it. */
#ifndef PULSE_FAKE_H
#define PULSE_FAKE_H

#include "../src/sound/pulse.h"

#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

typedef struct { uint32_t index; const char *name, *desc; int monitor_of, there; } FakeSource;
static FakeSource fake_src[] = {
    { 11, "alsa_input.desk", "Desk Mic", -1, 1 },
    { 12, "alsa_input.usb", "USB Mic", -1, 1 },
    { 13, "alsa_output.speakers.monitor", "Monitor of Speakers", 21, 1 },
};
#define FAKE_NSRC (int)(sizeof fake_src / sizeof fake_src[0])
typedef struct { int fd; uint8_t *in; size_t len; int sub; uint32_t ch[32]; int nch; } FakeClient;
typedef struct { int fd; uint8_t *d; size_t n; } FakeHeld;
static FakeClient fake_cl[16];
static FakeHeld fake_held[16];
static int fake_ncl, fake_nheld, fake_hold;
static uint32_t fake_next = 1;

static void fake_write(int fd, const uint8_t *d, size_t n) { while (n) { ssize_t w = send(fd, d, n, MSG_NOSIGNAL); if (w <= 0) return; d += w; n -= (size_t)w; } }
static void fake_send(int fd, TsOut *t, int may_hold) {
    size_t n = ts_finish(t);
    if (may_hold && fake_hold && fake_nheld < 16) {
        FakeHeld *h = &fake_held[fake_nheld++];
        *h = (FakeHeld){ fd, malloc(n), n };
        memcpy(h->d, t->d, n);
    } else fake_write(fd, t->d, n);
    ts_free(t);
}
static void fake_reply(TsOut *t, uint32_t tag) { ts_init(t); ts_u32(t, PA_CMD_REPLY); ts_u32(t, tag); }
static void fake_dev(TsOut *t, uint32_t index, const char *name, const char *desc, uint32_t monitor, const char *monitor_name) {
    uint8_t map[1] = { 0 };
    uint32_t vol[1] = { PA_VOLUME_NORM };
    ts_u32(t, index); ts_str(t, name); ts_str(t, desc);
    ts_ss(t, PA_SAMPLE_S16LE, 1, 48000); ts_cmap(t, 1, map);
    ts_u32(t, 0); ts_cvol(t, 1, vol); ts_bool(t, 0);
    ts_u32(t, monitor); ts_str(t, monitor_name);
    ts_u64(t, 0); ts_str(t, "fake"); ts_u32(t, 0);
    const char *kv[] = { "device.bus", "usb" };
    ts_proplist(t, kv, 1);
    ts_u64(t, 0);
    ts_u32(t, PA_VOLUME_NORM); t->d[t->len - 5] = 'V';   /* the base volume: a u32 with its own type */
    ts_u32(t, 0); ts_u32(t, 65536); ts_u32(t, PA_INVALID_INDEX);
    ts_u32(t, 0); ts_str(t, NULL);                    /* no ports */
    ts_u8(t, 0);                                      /* no formats */
}
static void fake_source(TsOut *t, const FakeSource *s) {
    fake_dev(t, s->index, s->name, s->desc, s->monitor_of < 0 ? PA_INVALID_INDEX : (uint32_t)s->monitor_of, s->monitor_of < 0 ? NULL : "alsa_output.speakers");
}

static void fake_command(FakeClient *c, const uint8_t *d, size_t n, FILE *out) {
    TsIn t;
    TsOut o;
    ts_in(&t, d, n);
    uint32_t cmd = ts_get_u32(&t), tag = ts_get_u32(&t);
    fake_reply(&o, tag);
    switch (cmd) {
    case PA_CMD_AUTH: ts_u32(&o, 32); break;
    case PA_CMD_SET_CLIENT_NAME: ts_u32(&o, 1); break;
    case PA_CMD_SUBSCRIBE: c->sub = 1; break;
    case PA_CMD_GET_SERVER_INFO: {
        uint8_t map[1] = { 0 };
        ts_str(&o, "pretend"); ts_str(&o, "1"); ts_str(&o, "nobody"); ts_str(&o, "nowhere");
        ts_ss(&o, PA_SAMPLE_S16LE, 1, 48000);
        ts_str(&o, "alsa_output.speakers"); ts_str(&o, "alsa_input.desk");
        ts_u32(&o, 1); ts_cmap(&o, 1, map);
        break;
    }
    case PA_CMD_GET_SINK_INFO_LIST: fake_dev(&o, 21, "alsa_output.speakers", "Speakers", 13, "alsa_output.speakers.monitor"); break;
    case PA_CMD_GET_SOURCE_INFO_LIST: for (int i = 0; i < FAKE_NSRC; i++) if (fake_src[i].there) fake_source(&o, &fake_src[i]); break;
    case PA_CMD_GET_SOURCE_INFO: {
        uint32_t ix = ts_get_u32(&t);
        for (int i = 0; i < FAKE_NSRC; i++) if (fake_src[i].there && fake_src[i].index == ix) fake_source(&o, &fake_src[i]);
        break;
    }
    case PA_CMD_CREATE_RECORD_STREAM: {
        uint8_t f, ch, map[PA_CHANNELS_MAX];
        uint32_t rate;
        ts_get_ss(&t, &f, &ch, &rate); ts_get_cmap(&t, map);
        uint32_t ix = ts_get_u32(&t), id = fake_next++;
        const char *name = ts_get_str(&t);
        char who[64];
        if (name) snprintf(who, sizeof who, "%s", name);
        else if (ix != PA_INVALID_INDEX) snprintf(who, sizeof who, "#%u", ix);
        else snprintf(who, sizeof who, "default");
        fprintf(out, "record %u %s\n", id, who);
        if (c->nch < 32) c->ch[c->nch++] = id;
        ts_u32(&o, id); ts_u32(&o, id); ts_u32(&o, 65536); ts_u32(&o, 4096);
        fake_send(c->fd, &o, 1);
        return;
    }
    case PA_CMD_DELETE_RECORD_STREAM: {
        uint32_t id = ts_get_u32(&t);
        for (int i = 0; i < c->nch; i++) if (c->ch[i] == id) { c->ch[i] = c->ch[--c->nch]; fprintf(out, "close %u\n", id); break; }
        break;
    }
    default: break;                                   /* anything else: an empty answer */
    }
    fake_send(c->fd, &o, 0);
}

static void fake_event(uint32_t type, uint32_t index) {
    for (int i = 0; i < fake_ncl; i++) if (fake_cl[i].sub) {
        TsOut o;
        ts_init(&o); ts_u32(&o, PA_CMD_SUBSCRIBE_EVENT); ts_u32(&o, PA_INVALID_INDEX);
        ts_u32(&o, PA_SUB_SOURCE | type); ts_u32(&o, index);
        fake_send(fake_cl[i].fd, &o, 0);
    }
}

/* one command of the test; -1 at the end of in */
static int fake_order(char *l) {
    l[strcspn(l, "\n")] = 0;
    if (!strcmp(l, "hold")) fake_hold = 1;
    else if (!strcmp(l, "release")) {
        fake_hold = 0;
        for (int i = 0; i < fake_nheld; i++) { fake_write(fake_held[i].fd, fake_held[i].d, fake_held[i].n); free(fake_held[i].d); }
        fake_nheld = 0;
    } else if (!strncmp(l, "level ", 6)) {
        float v[256];
        for (int i = 0; i < 256; i++) v[i] = (float)atof(l + 6);
        for (int i = 0; i < fake_ncl; i++) for (int k = 0; k < fake_cl[i].nch; k++) {
            size_t n;
            uint8_t *p = ts_data_packet(fake_cl[i].ch[k], v, sizeof v, &n);
            if (p) fake_write(fake_cl[i].fd, p, n);
            free(p);
        }
    } else for (int i = 0; i < FAKE_NSRC; i++) {
        if (!strncmp(l, "unplug ", 7) && !strcmp(l + 7, fake_src[i].name)) { fake_src[i].there = 0; fake_event(PA_SUB_REMOVE, fake_src[i].index); }
        if (!strncmp(l, "plug ", 5) && !strcmp(l + 5, fake_src[i].name)) { fake_src[i].there = 1; fake_event(PA_SUB_NEW, fake_src[i].index); }
    }
    return 0;
}

/* listens on path (its folder must exist) until in ends */
static int fake_run(const char *path, int in, FILE *out) {
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", path);
    unlink(path);
    int l = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (l < 0 || bind(l, (struct sockaddr *)&a, sizeof a) || listen(l, 8)) { perror("pulse-fake"); return 1; }
    setvbuf(out, NULL, _IOLBF, 0);
    fprintf(out, "ready\n");
    char line[512];
    size_t ln = 0;
    for (;;) {
        struct pollfd p[18] = { { in, POLLIN, 0 }, { l, POLLIN, 0 } };
        int k = fake_ncl;
        for (int i = 0; i < k; i++) p[2 + i] = (struct pollfd){ fake_cl[i].fd, POLLIN, 0 };
        if (poll(p, (nfds_t)(2 + k), -1) < 0) continue;
        for (int i = k - 1; i >= 0; i--) if (p[2 + i].revents) {
            FakeClient *c = &fake_cl[i];
            uint8_t *b = realloc(c->in, c->len + 65536);
            if (!b) return 1;
            c->in = b;
            ssize_t r = recv(c->fd, c->in + c->len, 65536, 0);
            if (r <= 0) {
                close(c->fd); free(c->in);
                int open_ = c->nch;
                fake_cl[i] = fake_cl[--fake_ncl];
                fprintf(out, "gone %d %d\n", fake_ncl, open_);
                continue;
            }
            c->len += (size_t)r;
            size_t off = 0;
            while (c->len - off >= PA_DESCRIPTOR_SIZE) {
                uint32_t len, ch, fl;
                uint64_t o;
                pa_descriptor_read(c->in + off, &len, &ch, &o, &fl);
                if (c->len - off < PA_DESCRIPTOR_SIZE + (size_t)len) break;
                if (ch == 0xffffffffu) fake_command(c, c->in + off + PA_DESCRIPTOR_SIZE, len, out);
                off += PA_DESCRIPTOR_SIZE + (size_t)len;
            }
            memmove(c->in, c->in + off, c->len - off);
            c->len -= off;
        }
        if (p[1].revents) {
            int fd = accept(l, NULL, NULL);
            if (fd >= 0 && fake_ncl < 16) fake_cl[fake_ncl++] = (FakeClient){ .fd = fd };
            else if (fd >= 0) close(fd);
        }
        if (p[0].revents) {
            ssize_t r = read(in, line + ln, sizeof line - 1 - ln);
            if (r <= 0) { unlink(path); return 0; }
            ln += (size_t)r;
            char *nl;
            while ((nl = memchr(line, '\n', ln))) {
                char one[512];
                size_t n = (size_t)(nl - line) + 1;
                memcpy(one, line, n); one[n] = 0;
                memmove(line, line + n, ln - n);
                ln -= n;
                fake_order(one);
            }
        }
    }
}
#endif
