/* pwguard_fake.h — a pretend PipeWire for pwguard_test.c: a socket where pwguard_start looks for the real one, on which the
 * test announces clients, nodes and links with the properties it wants. Checks what the capture indicator says of nodes
 * whose properties lie (each is the word of the program that asked for the node). */
#include <sys/resource.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>

typedef struct { uint8_t b[4096]; size_t n; } FkPod;
static void fk_u32(FkPod *p, uint32_t v) { memcpy(p->b + p->n, &v, 4); p->n += 4; }
static void fk_int(FkPod *p, uint32_t type, uint32_t v) { fk_u32(p, 4); fk_u32(p, type); fk_u32(p, v); fk_u32(p, 0); }
static void fk_str(FkPod *p, const char *s) {
    size_t n = strlen(s) + 1;
    fk_u32(p, (uint32_t)n); fk_u32(p, 8);
    memcpy(p->b + p->n, s, n); p->n += n;
    while (p->n % 8) p->b[p->n++] = 0;
}
static size_t fk_open(FkPod *p) { size_t at = p->n; fk_u32(p, 0); fk_u32(p, 14); return at; }
static void fk_close(FkPod *p, size_t at) { uint32_t n = (uint32_t)(p->n - at - 8); memcpy(p->b + at, &n, 4); }
static void fk_dict(FkPod *p, va_list ap) {                     /* key, value, ..., NULL; a NULL value leaves its key out */
    const char *kv[40];
    int n = 0;
    for (const char *k; (k = va_arg(ap, const char *));) { const char *v = va_arg(ap, const char *); if (v && n < 38) { kv[n++] = k; kv[n++] = v; } }
    size_t d = fk_open(p);
    fk_int(p, 4, (uint32_t)n / 2);
    for (int i = 0; i < n; i++) fk_str(p, kv[i]);
    fk_close(p, d);
}

static int fk_fd = -1;
#define FK_IDS 40000
static uint8_t fk_closed[FK_IDS];                             /* what the guard had PipeWire close */
static uint32_t fk_proxy[FK_IDS];                                  /* what the guard bound: global → its proxy */
static char fk_said[4096] = "[]";
static void fk_emit(const char *kind, const char *json) { (void)kind; snprintf(fk_said, sizeof fk_said, "%s", json); }

static void fk_send(uint32_t id, uint32_t op, const FkPod *p) {
    uint32_t h[4] = { id, op << 24 | (uint32_t)p->n, 0, 0 };
    if (write(fk_fd, h, 16) != 16 || write(fk_fd, p->b, p->n) != (ssize_t)p->n) perror("fake pipewire");
}
/* lets the guard read, and notes what it bound */
static void fk_turn(void) {
    static uint8_t in[1 << 21];
    static ssize_t n;
    pwguard_dispatch();
    pwguard_tick();
    ssize_t got, o = 0;
    for (int i = 0; i < 64; i++) { while ((got = recv(fk_fd, in + n, sizeof in - (size_t)n, MSG_DONTWAIT)) > 0) n += got; pwguard_dispatch(); }
    while (o + 16 <= n) {
        uint32_t id, op;
        memcpy(&id, in + o, 4); memcpy(&op, in + o + 4, 4);
        if (o + 16 + (op & 0xffffff) > n) break;
        PwPod body = { in + o + 16, op & 0xffffff }, f;
        int32_t g, px;
        if (id == 2 && op >> 24 == 1 && !pwpod_struct_field(body, 0, &f) && !pwpod_int(f, &g) && !pwpod_struct_field(body, 3, &f) && !pwpod_int(f, &px) && g >= 0 && g < FK_IDS)
            fk_proxy[g] = (uint32_t)px;
        if (id == 2 && op >> 24 == 2 && !pwpod_struct_field(body, 0, &f) && !pwpod_int(f, &g) && g >= 0 && g < FK_IDS) fk_closed[g] = 1;
        o += 16 + (op & 0xffffff);
    }
    n -= o;
    memmove(in, in + o, (size_t)n);
}
static int fk_burst;                                            /* many at once: the guard reads them later */
static void fk_global(uint32_t id, const char *type, ...) {
    FkPod p = { .n = 0 };
    size_t s = fk_open(&p);
    fk_int(&p, 4, id); fk_int(&p, 4, 0777); fk_str(&p, type); fk_int(&p, 4, 3);
    va_list ap;
    va_start(ap, type); fk_dict(&p, ap); va_end(ap);
    fk_close(&p, s);
    fk_send(2, 0, &p);
    if (!fk_burst) fk_turn();
}
static void fk_client(uint32_t id, int pid) {
    char v[16];
    snprintf(v, sizeof v, "%d", pid);
    fk_global(id, "PipeWire:Interface:Client", (char *)NULL);
    FkPod p = { .n = 0 };
    size_t s = fk_open(&p);
    fk_int(&p, 4, id); fk_int(&p, 4, 1);
    size_t d = fk_open(&p);
    fk_int(&p, 4, 1); fk_str(&p, "pipewire.sec.pid"); fk_str(&p, v);
    fk_close(&p, d);
    fk_close(&p, s);
    fk_send(fk_proxy[id], 0, &p);
    fk_turn();
}
/* node.info: running, and the SPA factory of a node the daemon made (NULL: a client's own node has none) */
static void fk_info_(uint32_t id, int running, ...) {
    if (!fk_proxy[id]) return;
    FkPod p = { .n = 0 };
    size_t s = fk_open(&p);
    for (int i = 0; i < 6; i++) fk_int(&p, 4, i ? 0 : id);
    fk_int(&p, 3, running ? 3 : 1);
    fk_str(&p, "");
    va_list ap;
    va_start(ap, running); fk_dict(&p, ap); va_end(ap);
    fk_close(&p, s);
    fk_send(fk_proxy[id], 0, &p);
    fk_turn();
}
static int fk_lingers = 1;                                      /* the nodes made by the daemon give a false owner or none: PipeWire takes that only with object.linger */
static const char *fk_ling(const char *factory) { return fk_lingers && factory && !strncmp(factory, "support.", 8) ? "true" : NULL; }
#define fk_info(id, running, factory) fk_info_(id, running, "factory.name", (const char *)(factory), "object.linger", fk_ling(factory), (char *)NULL)
static void fk_node(uint32_t id, const char *name, const char *mc, const char *client, const char *factory_id, const char *role) {
    fk_global(id, "PipeWire:Interface:Node", "node.name", name, "media.class", mc, "client.id", client, "factory.id", factory_id, "media.role", role, (char *)NULL);
}
static void fk_link(uint32_t id, const char *out, const char *in) {
    fk_global(id, "PipeWire:Interface:Link", "link.output.node", out, "link.input.node", in, (char *)NULL);
}
static void fk_gone(uint32_t id) {
    FkPod p = { .n = 0 };
    size_t s = fk_open(&p);
    fk_int(&p, 4, id);
    fk_close(&p, s);
    fk_send(2, 1, &p);
    fk_proxy[id] = 0;
    if (!fk_burst) fk_turn();
}
static void fk_wait(void) { for (int i = 0; i < 16; i++) { usleep(100000); fk_turn(); } }    /* past VOICE_GRACE_MS */

#define UNKNOWN "[{\"app\":\"\",\"mic\":1,\"camera\":0,\"screen\":0}]"

static int fk_count(uint32_t from, uint32_t to) { int n = 0; for (uint32_t i = from; i < to; i++) n += fk_closed[i]; return n; }

/* Another program fills each of the guard's tables while one records: only the one that fills them loses anything, and what
 * comes after is still followed. Microphone 50, clients 13, 19, 40 as forged_tests left them. */
static void flood_tests(void) {
    fk_client(41, 1);                                           /* the program that records */
    fk_client(42, (int)getppid());                              /* the one that floods */
    fk_node(100, "recorder", "Stream/Input/Audio", "41", "7", NULL);
    fk_global(101, "PipeWire:Interface:Port", "node.id", "100", (char *)NULL);
    fk_link(102, "50", "100"); fk_wait();
    CHECK(strcmp(fk_said, "[]"));
    char id[16];
    /* ports: 9000 in 30 nodes; then a new node's */
    for (uint32_t i = 0; i < 30; i++) fk_node(1000 + i, "f", "Whatever", "42", "7", NULL);
    for (uint32_t i = 0; i < 9000; i++) {
        snprintf(id, sizeof id, "%u", 1000 + i % 30);
        fk_burst = i % 100 != 99;
        fk_global(2000 + i, "PipeWire:Interface:Port", "node.id", id, (char *)NULL);
    }
    fk_burst = 0; fk_turn();
    CHECK(fk_count(1000, 1030) > 0);                            /* its nodes with most ports go */
    CHECK(!fk_closed[100] && !fk_closed[41] && !fk_closed[50] && !fk_closed[102]);
    for (uint32_t i = 0; i < 30; i++) fk_gone(1000 + i);
    /* nodes: 1500 of a client's own, then as many that nobody owns (made by the daemon) */
    memset(fk_closed, 0, sizeof fk_closed);
    for (uint32_t i = 0; i < 1500; i++) { fk_burst = i % 50 != 49; fk_node(12000 + i, "f", "Whatever", "42", "7", NULL); }
    fk_burst = 0; fk_turn();
    CHECK(fk_count(12000, 13500) > 400);
    fk_node(103, "mic2", "Audio/Source", "40", "19", NULL);     /* a microphone plugged in, and another program that records it */
    fk_info(103, 1, "api.alsa.pcm.source");
    fk_client(43, 1);
    fk_node(104, "recorder2", "Stream/Input/Audio", "43", "7", NULL);
    CHECK(!fk_closed[103] && !fk_closed[104] && !fk_closed[43]);
    fk_gone(102);
    CHECK(!strcmp(fk_said, "[]"));
    fk_link(105, "103", "104"); fk_wait();
    CHECK(strcmp(fk_said, "[]"));                               /* followed, so shown */
    for (uint32_t i = 0; i < 1500; i++) fk_gone(12000 + i);
    for (uint32_t i = 0; i < 1500; i++) { fk_burst = i % 50 != 49; fk_node(14000 + i, "f", "Whatever", "41", "19", NULL); }   /* they say they are the recorder's */
    fk_burst = 0; fk_turn();
    CHECK(fk_count(14000, 15500) > 400);
    fk_node(106, "p", "Stream/Output/Audio", "41", "7", NULL);
    CHECK(!fk_closed[100] && !fk_closed[103] && !fk_closed[104] && !fk_closed[106] && !fk_closed[50] && !fk_closed[41]);
    for (uint32_t i = 0; i < 1500; i++) fk_gone(14000 + i);
    /* links: 3000 between two of its nodes */
    fk_node(1100, "a", "Whatever", "42", "7", NULL); fk_node(1101, "b", "Whatever", "42", "7", NULL);
    for (uint32_t i = 0; i < 3000; i++) { fk_burst = i % 50 != 49; fk_link(16000 + i, "1100", "1101"); }
    fk_burst = 0; fk_turn();
    CHECK(fk_count(16000, 19000) > 900);
    fk_gone(105);
    CHECK(!strcmp(fk_said, "[]"));
    fk_link(107, "50", "100"); fk_wait();
    CHECK(!fk_closed[107] && !fk_closed[100] && strcmp(fk_said, "[]"));
    for (uint32_t i = 0; i < 3000; i++) { fk_burst = i % 50 != 49; fk_gone(16000 + i); }
    fk_burst = 0; fk_turn();
    /* metadata: 200 of its own, then PipeWire's */
    for (uint32_t i = 0; i < 200; i++) fk_global(20000 + i, "PipeWire:Interface:Metadata", "metadata.name", "x", "client.id", "42", (char *)NULL);
    CHECK(fk_count(20000, 20200) > 100 && !fk_closed[19] && !fk_closed[13]);
    fk_global(108, "PipeWire:Interface:Metadata", "metadata.name", "default", (char *)NULL);
    CHECK(!fk_closed[108]);
    /* clients: 400 connections of the same program */
    memset(fk_closed, 0, sizeof fk_closed);
    for (uint32_t i = 0; i < 400; i++) fk_client(21000 + i, (int)getppid());
    fk_client(44, 1);
    CHECK(fk_count(21000, 21400) > 100 && !fk_closed[40] && !fk_closed[44]);
    for (uint32_t i = 0; i < 20; i++) fk_client(21400 + i, (int)getppid());   /* now the other program is among the newest */
    CHECK(!fk_closed[44]);
    CHECK(!fk_closed[41] && !fk_closed[43]);
    CHECK(strcmp(fk_said, "[]"));                               /* and the recording is still shown */
}

/* What says too much or comes too fast, and a guard with nothing left to ask with */
static void lie_tests(void) {
    fk_gone(107);
    CHECK(!strcmp(fk_said, "[]"));
    /* a busy PipeWire: each call reads a part and answers it, so the rest of the guard's work isn't put off */
    int room = 4 << 20;
    setsockopt(fk_fd, SOL_SOCKET, SO_SNDBUFFORCE, &room, sizeof room);
    setsockopt(fk_fd, SOL_SOCKET, SO_SNDBUF, &room, sizeof room);
    FkPod l = { .n = 0 };
    size_t s = fk_open(&l); fk_int(&l, 4, 39999); fk_close(&l, s);
    uint32_t g[4] = { 2, 1u << 24 | (uint32_t)l.n, 0, 0 };
    static uint8_t some[400 * 1024];
    size_t k = 0;
    while (k + 16 + l.n <= sizeof some) { memcpy(some + k, g, 16); memcpy(some + k + 16, l.b, l.n); k += 16 + l.n; }
    size_t sent = 0;
    for (ssize_t w; sent < k && (w = send(fk_fd, some + sent, k - sent, MSG_DONTWAIT)) > 0;) sent += (size_t)w;
    struct pollfd pf = { pwguard_fd(), POLLIN, 0 };
    pwguard_dispatch();
    CHECK(sent > 300 * 1024 ? poll(&pf, 1, 0) == 1 : 1);
    if (sent <= 300 * 1024) printf("pwguard-test: the busy case skipped: the socket takes only %zu\n", sent);
    while (sent % (16 + l.n)) { ssize_t w = send(fk_fd, some + sent, (16 + l.n) - sent % (16 + l.n), MSG_DONTWAIT); if (w > 0) sent += (size_t)w; fk_turn(); }
    fk_turn();

    /* an almost full table doesn't make each thing that comes dearer: 7000 ports of one node there, 20000 that come and go */
    struct timespec c0, c1;
    fk_node(1200, "f", "Whatever", "42", "7", NULL);
    for (uint32_t i = 0; i < 7000; i++) { fk_burst = i % 100 != 99; fk_global(2000 + i, "PipeWire:Interface:Port", "node.id", "1200", (char *)NULL); }
    fk_burst = 0; fk_turn();
    double cost = 0;
    for (uint32_t i = 0; i < 20000; i++) {
        fk_burst = 1;
        fk_global(9100 + i % 50, "PipeWire:Interface:Port", "node.id", "1200", (char *)NULL); fk_gone(9100 + i % 50);
        if (i % 50 != 49) continue;
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &c0); pwguard_dispatch(); clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &c1);
        cost += (c1.tv_sec - c0.tv_sec) * 1e3 + (c1.tv_nsec - c0.tv_nsec) / 1e6;
        fk_burst = 0; fk_turn();
    }
    printf("pwguard-test: 40000 port events with 7000 ports there: %.0f ms\n", cost);
    CHECK(cost < 4000);
    fk_gone(1200);

    /* 9000 nodes made and gone, and PipeWire (this one) never gives a proxy back: what comes now can't be asked about. A
     * node the daemon made reads the microphone; and it may be one itself */
    memset(fk_proxy, 0, sizeof fk_proxy);
    for (uint32_t i = 0; i < 9000; i++) {
        fk_burst = i % 100 != 99;
        fk_node(24000 + i, "f", "Whatever", "42", "19", NULL);
        FkPod q = { .n = 0 };
        s = fk_open(&q); fk_int(&q, 4, 24000 + i); fk_close(&q, s);
        fk_send(2, 1, &q);
    }
    fk_burst = 0; fk_turn();
    fk_node(110, "x", "Whatever", NULL, "19", NULL);
    fk_link(111, "50", "110"); fk_wait();
    CHECK(!fk_proxy[110] && !fk_closed[110]);
    CHECK(strstr(fk_said, "\"mic\":1") != NULL);
    fk_gone(111);
    fk_node(112, "r", "Stream/Input/Audio", "41", "7", NULL);
    fk_link(113, "110", "112"); fk_wait();
    CHECK(strstr(fk_said, "\"mic\":1,\"camera\":1") != NULL);   /* nobody knows what it is: the worst */
    /* one comes back: it is asked, and it was nothing */
    FkPod q = { .n = 0 };
    s = fk_open(&q); fk_int(&q, 4, 3); fk_close(&q, s);
    fk_send(0, 4, &q); fk_turn(); fk_turn();
    CHECK(fk_proxy[110]);
    fk_info(110, 1, "support.null-audio-sink"); fk_wait();
    CHECK(!strcmp(fk_said, "[]"));
    fk_client(46, 1);
    CHECK(fk_proxy[46] && !fk_closed[46]);                      /* clients keep some of their own */
    fk_gone(113); fk_gone(112); fk_gone(110);

    /* properties too long to read: closed, and the guard goes on */
    size_t big = (1 << 20) + 5000;
    uint8_t *m = calloc(1, big + 16);
    FkPod p = { .n = 0 };
    s = fk_open(&p);
    fk_int(&p, 4, 23000); fk_int(&p, 4, 0777); fk_str(&p, "PipeWire:Interface:Node");
    uint32_t h[4] = { 2, (uint32_t)big, 0, 0 }, body = (uint32_t)big - 8;
    memcpy(m, h, 16); memcpy(m + 16, p.b, p.n); memcpy(m + 16 + s, &body, 4);
    signal(SIGPIPE, SIG_IGN);
    int tries = 2000;
    for (size_t o = 0; o < big + 16 && tries--;) {
        ssize_t w = send(fk_fd, m + o, big + 16 - o, MSG_DONTWAIT);
        if (w > 0) o += (size_t)w; else fk_turn();
    }
    free(m);
    fk_turn(); fk_turn();
    CHECK(fk_closed[23000]);
    CHECK(pwguard_fd() >= 0);
    if (pwguard_fd() < 0) return;                               /* it let go of PipeWire */
    fk_link(109, "50", "100"); fk_wait();
    CHECK(strcmp(fk_said, "[]"));                               /* it still follows */
    fk_gone(109);
}

static void forged_tests(void) {
    char dir[] = "/tmp/pwguardXXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    snprintf(sa.sun_path, sizeof sa.sun_path, "%s/pipewire-0-manager", dir);
    int ls = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    CHECK(!bind(ls, (struct sockaddr *)&sa, sizeof sa) && !listen(ls, 1));
    setenv("XDG_RUNTIME_DIR", dir, 1);
    pwguard_on_use(fk_emit);
    CHECK(!pwguard_start());
    fk_fd = accept(ls, NULL, NULL);
    CHECK(fk_fd >= 0);
    fk_turn();

    fk_global(13, "PipeWire:Interface:Factory", "factory.name", "client-node", (char *)NULL);
    fk_global(19, "PipeWire:Interface:Factory", "factory.name", "adapter", (char *)NULL);
    fk_client(40, (int)getpid());                               /* the guard's own process: lord-server */
    fk_node(50, "mic", "Audio/Source", "40", "19", NULL);       /* WirePlumber's in the real one; here, of who may never lose anything */
    fk_info(50, 1, "api.alsa.pcm.source");
    CHECK(!strcmp(fk_said, "[]"));

    /* its own stream isn't shown: the shell shows what it is for */
    fk_node(60, "own", "Stream/Input/Audio", "40", "7", NULL);
    fk_link(61, "50", "60"); fk_info(60, 1, NULL); fk_wait();
    CHECK(!strcmp(fk_said, "[]"));
    fk_gone(61); fk_gone(60);

    /* a node the daemon made, nobody's, with the name of Noise Reduction's own capture */
    fk_node(62, "lordos_voice_capture", "Stream/Input/Audio", NULL, "19", NULL);
    fk_link(63, "50", "62"); fk_info(62, 1, "support.null-audio-sink"); fk_wait();
    CHECK(!strcmp(fk_said, UNKNOWN));
    /* and a false microphone of Noise Reduction that somebody reads doesn't excuse it */
    fk_node(64, "lordos_voice_isolation", "Audio/Source", NULL, "19", NULL);
    fk_node(65, "own", "Stream/Input/Audio", "40", "7", NULL);
    fk_link(66, "64", "65"); fk_info(64, 1, "support.null-audio-sink"); fk_wait();
    CHECK(!strcmp(fk_said, UNKNOWN));
    fk_gone(66); fk_gone(65); fk_gone(64); fk_gone(63); fk_gone(62);
    CHECK(!strcmp(fk_said, "[]"));

    /* a node the daemon made that says it is lord-server's: an ordinary capture stream, and another class */
    static const char *const cls[] = { "Stream/Input/Audio", "Stream/Input/Audio/Internal", "Audio/Sink", "Whatever", NULL };
    for (int i = 0; i < 5; i++) {
        fk_node(70, "x", cls[i], "40", "19", NULL);
        fk_link(71, "50", "70"); fk_info(70, 1, "support.null-audio-sink"); fk_wait();
        CHECK(!strcmp(fk_said, UNKNOWN));
        fk_gone(71); fk_gone(70);
        CHECK(!strcmp(fk_said, "[]"));
    }

    /* linked and idle isn't a use; another node having the microphone on doesn't make it one */
    fk_node(72, "x", "Whatever", NULL, "19", NULL);
    fk_link(73, "50", "72"); fk_info(72, 0, "support.null-audio-sink"); fk_wait();
    CHECK(!strcmp(fk_said, "[]"));
    fk_gone(73); fk_gone(72);

    /* a camera the daemon opens that calls itself a shared screen is a camera too */
    fk_node(80, "cam", "Video/Source", NULL, "19", "Screen");
    fk_info(80, 1, "api.v4l2.source");
    fk_node(81, "r", "Whatever", NULL, "19", NULL);
    fk_link(82, "80", "81"); fk_info(81, 1, "support.null-audio-sink"); fk_wait();
    CHECK(strstr(fk_said, "\"camera\":1") != NULL);
    fk_gone(82); fk_gone(81); fk_gone(80);

    /* what the daemon made and doesn't linger is of who PipeWire says */
    fk_client(45, (int)getppid());
    fk_node(83, "x", "Whatever", "45", "19", NULL);
    fk_link(84, "50", "83"); fk_lingers = 0; fk_info(83, 1, "support.null-audio-sink"); fk_lingers = 1; fk_wait();
    CHECK(strcmp(fk_said, "[]") && strcmp(fk_said, UNKNOWN));
    fk_gone(84); fk_gone(83); fk_gone(45);
    CHECK(!strcmp(fk_said, "[]"));
    flood_tests();
    lie_tests();
    /* PipeWire goes: the loop is told when to try again, so an idle desktop doesn't stay without it, and then it is back */
    close(fk_fd);
    for (int i = 0; i < 20 && pwguard_fd() >= 0; i++) { pwguard_dispatch(); poll(NULL, 0, 5); }
    CHECK(pwguard_fd() < 0);
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    double t = ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6, left = pwguard_timeout(t);
    CHECK(left > 0 && left <= 2000);
    CHECK(pwguard_timeout(t + 5000) == 0);                      /* late already: at once */
    CHECK(pwguard_timeout(t + left - 100) > 0 && pwguard_timeout(t + left - 100) <= 101);
    pwguard_tick();
    CHECK(pwguard_fd() < 0);                                    /* not before it */
    poll(NULL, 0, (int)(left > 0 && left <= 2000 ? left : 2000) + 5);
    struct rlimit was, none;                                    /* no descriptor for it: again later, not in a loop */
    CHECK(!getrlimit(RLIMIT_NOFILE, &was));
    none = was; none.rlim_cur = 0;
    CHECK(!setrlimit(RLIMIT_NOFILE, &none));
    pwguard_tick();
    CHECK(!setrlimit(RLIMIT_NOFILE, &was));
    clock_gettime(CLOCK_MONOTONIC, &ts);
    t = ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
    CHECK(pwguard_fd() < 0 && pwguard_timeout(t) > 1000);
    poll(NULL, 0, 2005);
    pwguard_tick();
    CHECK(pwguard_fd() >= 0);
    CHECK(pwguard_timeout(t + 60000) != 0);                     /* connected: nothing to try */
    fk_fd = accept(ls, NULL, NULL);
    close(fk_fd); close(ls); unlink(sa.sun_path); rmdir(dir);
}
