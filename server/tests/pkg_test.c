/* pkg_test.c — tests of the package engine (server/src/pkg) without root or network, and a tool
 * to run the helper's actions by hand.
 *
 *   build/pkg-test                       unit tests (versions, deb822, relations, SHA,
 *                                        RSA, Ed25519, xz/gzip, index and resolver)
 *   build/pkg-test pgp <keyring> <InRelease>        verifies a real signature
 *   build/pkg-test plan <dir> <status> [-r<to-remove>] [to-install…] [--up] [--rec] [--yes]
 *   sudo build/pkg-test run <action> [argument]     pkg-update, pkg-install "a b", pkg-autoremove…, as
 *                                        admin.c runs them (progress goes to stdout); pkg-source-add <id>
 *                                        reads <dir>/apt/catalog.json, <dir> being two folders above the
 *                                        binary (root-owned, as the lordos package installs it) */
#include "pkg/clock.h"
#include "pkg/efi32.h"
#include "pkg/crypto.h"
#include "pkg/deb.h"
#include "pkg/idx.h"
#include "pkg/match.h"
#include "pkg/pgp.h"
#include "pkg/pin.h"
#include "pkg/pkg.h"
#include "pkg/resolve.h"
#include "pkg/progline.h"
#include "pkg/status.h"
#include "pkg/xz.h"
#include "errcode.h"

#include <fcntl.h>
#include <pwd.h>
#include <stdarg.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* what admin.c gives the actions */
void admin_say(const char *kind, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    printf("%s ", kind);
    vprintf(fmt, ap);
    printf("\n");
    fflush(stdout);
    va_end(ap);
}

void admin_event(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    printf("EVENT ");
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
}

/* only mac-wifi-driver runs a program besides dpkg (modprobe): by hand in a scratch system, really; never in the tests */
int admin_run_quiet(const char *const argv[]) {
    printf("RUN");
    for (int i = 0; argv[i]; i++) printf(" %s", argv[i]);
    printf("\n");
    fflush(stdout);
    pid_t pid = fork();
    if (!pid) { execv(argv[0], (char *const *)argv); _exit(127); }
    int st = 0;
    return pid < 0 || waitpid(pid, &st, 0) < 0 || !WIFEXITED(st) ? -1 : WEXITSTATUS(st);
}

static int fails, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const uint8_t rsa_n[] = {
    0x70, 0xd2, 0xb9, 0x14, 0x94, 0x74, 0x1a, 0xa6, 0xd7, 0x9e, 0xd0, 0x90, 0x57, 0x3e, 0xf8, 0x2a, 0xeb,
    0xa7, 0x67, 0x42, 0xcc, 0x63, 0xb2, 0x44, 0x61, 0x6b, 0xc4, 0x93, 0x23, 0xa9, 0x69, 0x92, 0xcb, 0x56,
    0x93, 0x74, 0xc9, 0xa9, 0xf0, 0x5a, 0x43, 0xc7, 0xd1, 0x8d, 0xef, 0xdd, 0x2f, 0x26, 0x14, 0x4e, 0x05,
    0x24, 0xe2, 0x8c, 0xf7, 0x90, 0x07, 0x22, 0x5f, 0x66, 0xd0, 0xd9, 0xde, 0x7c, 0xc0, 0xa0, 0xf2, 0x22,
    0x5e, 0x2d, 0x5e, 0x65, 0x18, 0x05, 0x67, 0x46, 0x77, 0x56, 0x8b, 0x35, 0x0d, 0xed, 0xa3, 0x5a, 0xf1,
    0x5f, 0x1e, 0x3d, 0x45, 0x31, 0x58, 0x83, 0x07, 0xc5, 0x90, 0x7f, 0x05, 0x20, 0x91, 0x32, 0x32, 0x0f,
    0x8c, 0xa3, 0x8e, 0xdb, 0x04, 0x6c, 0x5f, 0xdb, 0xbc, 0xa1, 0xeb, 0x57, 0x48, 0xaa, 0x3f, 0x31, 0xea,
    0xdd, 0xfe, 0x2f, 0xc6, 0xf9, 0x9a, 0x39, 0x9e, 0x6b, 0x0f, 0xf7, 0x64, 0x48, 0xf4, 0xb7, 0x40, 0x6f,
    0x10, 0x0f, 0x52, 0x2c, 0xd5, 0xa9, 0x52, 0x79, 0x08, 0x22, 0x06, 0x49, 0xbf, 0x33, 0xd0, 0x99, 0xeb,
    0x9c, 0xc6, 0x6a, 0x7f, 0x6f, 0xc1, 0xaf, 0x07, 0x1e, 0x68, 0xd8, 0x57, 0x56, 0xa3, 0x63, 0x0a, 0x19,
    0x70, 0x4b, 0x71, 0x86, 0xc2, 0x2b, 0xb8, 0x9d, 0xe3, 0x96, 0x67, 0x9b, 0xbe, 0x6a, 0x61, 0xcc, 0x22,
    0x52, 0xbe, 0xab, 0x93, 0x12, 0x2c, 0xa2, 0x29, 0xa1, 0x46, 0x9b, 0x59, 0x0c, 0x63, 0x12, 0xe5, 0x6c,
    0xe2, 0xed, 0xc7, 0x6d, 0x78, 0xac, 0x79, 0x7b, 0x75, 0xeb, 0x05, 0x02, 0xc1, 0xd3, 0xb2, 0x12, 0xe3,
    0x08, 0xe2, 0x41, 0xa9, 0x02, 0xf6, 0xda, 0x28, 0xcb, 0xd3, 0xfe, 0xd4, 0x4a, 0x55, 0xa1, 0x7d, 0xf1,
    0x02, 0x25, 0xad, 0x0a, 0xd5, 0xe2, 0xc6, 0x82, 0x33, 0x2e, 0xa9, 0x6a, 0x83, 0x24, 0x9e, 0xd0, 0xaf,
    0xf5,
};
static const uint8_t rsa_sig[] = {
    0x00, 0xb0, 0x0f, 0x92, 0xe5, 0x01, 0x88, 0x1b, 0xa5, 0x4d, 0x60, 0x7d, 0x50, 0x4e, 0xfa, 0x2b, 0xa3,
    0x47, 0x05, 0x99, 0x75, 0x15, 0x26, 0xd7, 0xa4, 0x4e, 0x81, 0x6d, 0x0a, 0x10, 0x21, 0x3b, 0x91, 0xa4,
    0x37, 0x7c, 0xf7, 0xee, 0xe1, 0xbd, 0x4a, 0x3d, 0x10, 0x94, 0xd8, 0xf6, 0xd1, 0xdc, 0x9c, 0x96, 0x9d,
    0x67, 0x17, 0x82, 0x35, 0x82, 0x38, 0x72, 0x5f, 0x66, 0x11, 0x69, 0x73, 0x23, 0xa4, 0x95, 0xfe, 0x13,
    0xc6, 0xa5, 0xd4, 0xee, 0xdb, 0x91, 0x7d, 0xdc, 0x15, 0x64, 0xae, 0x06, 0xc1, 0xe5, 0x40, 0x63, 0x51,
    0x5b, 0x95, 0xc8, 0xde, 0xfd, 0x0f, 0xa0, 0xd7, 0xac, 0xba, 0xde, 0x25, 0x9e, 0x4b, 0x4b, 0xd3, 0x16,
    0x0a, 0xd8, 0x5c, 0xb1, 0x91, 0x68, 0xd0, 0x48, 0x55, 0x55, 0xa6, 0x56, 0x24, 0x6a, 0x38, 0x0a, 0x82,
    0x2b, 0x09, 0x28, 0x87, 0x68, 0x89, 0xcd, 0x8a, 0x6f, 0xcc, 0x12, 0x1f, 0xf6, 0x49, 0x3e, 0x97, 0xf5,
    0x9e, 0xfc, 0xb9, 0xf8, 0x95, 0xf6, 0xcc, 0x7c, 0x59, 0x11, 0x09, 0x25, 0x22, 0xd2, 0x82, 0x05, 0x89,
    0xec, 0x35, 0x85, 0x4e, 0xaf, 0xe7, 0xc7, 0x2f, 0xc0, 0x74, 0x6a, 0x65, 0xc1, 0xc4, 0x67, 0xb4, 0x66,
    0x9e, 0x61, 0x67, 0x9b, 0xe9, 0x00, 0x2c, 0x98, 0x02, 0x51, 0x3b, 0x25, 0x38, 0x12, 0xe7, 0xa7, 0x0c,
    0x8d, 0xdd, 0x43, 0xbe, 0x7e, 0xd9, 0xb2, 0x72, 0x99, 0x01, 0xf2, 0x26, 0x40, 0x08, 0x41, 0x24, 0x91,
    0x17, 0x2d, 0x8b, 0x7b, 0x00, 0xdd, 0x96, 0xf7, 0x10, 0xfa, 0x0b, 0xb7, 0xdb, 0xf8, 0xad, 0x67, 0xbe,
    0x6f, 0x72, 0x79, 0x3b, 0x07, 0xfe, 0x6c, 0x83, 0x33, 0x4f, 0x95, 0x13, 0x5a, 0x38, 0x4e, 0x0b, 0xf5,
    0x26, 0x91, 0x51, 0x57, 0xe6, 0x2c, 0x71, 0x17, 0x06, 0x4d, 0xe8, 0x61, 0x17, 0xfc, 0x22, 0x32, 0x69,
    0x0f,
};
static const uint8_t small_xz[] = {
    0xfd, 0x37, 0x7a, 0x58, 0x5a, 0x00, 0x00, 0x04, 0xe6, 0xd6, 0xb4, 0x46, 0x04, 0xc0, 0x37, 0x50, 0x21,
    0x01, 0x16, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xe9, 0xec, 0xcd, 0x13, 0xe0, 0x00,
    0x4f, 0x00, 0x2f, 0x5d, 0x00, 0x28, 0x18, 0x48, 0x66, 0xdb, 0xda, 0x30, 0x85, 0xfe, 0x16, 0xe5, 0x64,
    0xc7, 0x0f, 0x26, 0xc7, 0x95, 0x13, 0x7b, 0x5d, 0xaf, 0xa2, 0x3f, 0x11, 0xaa, 0x81, 0x9e, 0x85, 0x9e,
    0xd1, 0x49, 0x25, 0xe5, 0xed, 0x72, 0x7f, 0xea, 0xf5, 0x5d, 0xf4, 0x60, 0xba, 0x22, 0x0f, 0xde, 0x60,
    0x00, 0x00, 0x00, 0xb3, 0x77, 0x42, 0x90, 0x59, 0x52, 0x7b, 0xca, 0x00, 0x01, 0x53, 0x50, 0x48, 0xea,
    0x7b, 0xda, 0x1f, 0xb6, 0xf3, 0x7d, 0x01, 0x00, 0x00, 0x00, 0x00, 0x04, 0x59, 0x5a,
};
static const uint8_t small_gz[] = {
    0x1f, 0x8b, 0x08, 0x08, 0x9f, 0x08, 0xd2, 0x6a, 0x00, 0x03, 0x73, 0x6d, 0x61, 0x6c, 0x6c, 0x2e, 0x74,
    0x78, 0x74, 0x00, 0x0b, 0x48, 0x4c, 0xce, 0x4e, 0x4c, 0x4f, 0xb5, 0x52, 0xc8, 0xc8, 0xcf, 0x49, 0xe4,
    0x0a, 0x4b, 0x2d, 0x2a, 0xce, 0xcc, 0xcf, 0xb3, 0x52, 0x30, 0xd4, 0x33, 0xe0, 0x72, 0x49, 0x2d, 0x4e,
    0x2e, 0xca, 0x2c, 0x28, 0x01, 0x0b, 0x80, 0xa4, 0x89, 0x20, 0xb8, 0x00, 0xc0, 0xa7, 0x24, 0xc0, 0x50,
    0x00, 0x00, 0x00,
};

static void test_versions(void) {
    static const struct { const char *a, *b; int r; } v[] = {
        { "1.0", "1.0", 0 }, { "1.0", "1.1", -1 }, { "1.0-1", "1.0-2", -1 }, { "1:0.1", "2.0", 1 },
        { "1.0~rc1", "1.0", -1 }, { "1.0~rc1", "1.0~rc2", -1 }, { "1.0", "1.0+b1", -1 }, { "1.0a", "1.0", 1 },
        { "1.0", "1.0.0", -1 }, { "2.30-1", "2.4-1", 1 }, { "0:1.2", "1.2", 0 }, { "1.2-0", "1.2", 0 },
        { "1.2.3-1~deb13u1", "1.2.3-1", -1 }, { "6.8.2+dfsg-9+deb13u2", "6.8.2+dfsg-9", 1 }, { "1.0-1", "1.0-1.1", -1 },
        { "a", "b", -1 }, { "1.0~~", "1.0~", -1 }, { "10", "9", 1 }, { "1.001", "1.1", 0 },
    };
    for (size_t i = 0; i < sizeof v / sizeof *v; i++) {
        int r = ver_cmp(v[i].a, v[i].b);
        CHECK(r == v[i].r, "ver_cmp(%s, %s) = %d, esperaba %d", v[i].a, v[i].b, r, v[i].r);
        CHECK(ver_cmp(v[i].b, v[i].a) == -v[i].r, "ver_cmp invertido %s %s", v[i].b, v[i].a);
    }
    CHECK(ver_satisfies("2.36-9", REL_GE, "2.34", 4), ">=");
    CHECK(!ver_satisfies("2.36-9", REL_LT, "2.34", 4), "<<");
    CHECK(ver_satisfies("1.0", REL_EQ, "1.0", 3), "=");
    CHECK(deb_valid_name("libc6", 5) && deb_valid_name("g++", 3) && !deb_valid_name("Ab", 2) && !deb_valid_name("a", 1) && !deb_valid_name("a/b", 3), "nombres");
}

static void test_deb822(void) {
    const char *t = "Package: a\nDepends: b (>= 1.0) | c, d:any,\n e (<< 2) [amd64]\nDescription: corto\n largo\n .\n fin\n\nPackage: z\n";
    const char *pos = t, *end = t + strlen(t), *st, *se;
    int n = 0;
    while (d822_next_stanza(&pos, end, &st, &se)) {
        D822 it = { st, se };
        D822Field f;
        int fields = 0;
        while (d822_next_field(&it, &f)) {
            fields++;
            if (d822_is(&f, "Depends")) {
                const char *p = f.value, *e = f.value + f.vlen;
                DebRel r[8];
                int k = deb_next_group(&p, e, r, 8);
                CHECK(k == 2 && r[0].nlen == 1 && r[0].op == REL_GE && r[0].vlen == 3 && r[1].op == REL_NONE, "grupo 1");
                k = deb_next_group(&p, e, r, 8);
                CHECK(k == 1 && r[0].nlen == 1 && r[0].name[0] == 'd', "d:any");
                k = deb_next_group(&p, e, r, 8);
                CHECK(k == 1 && r[0].name[0] == 'e' && r[0].op == REL_LT, "e (<< 2) [amd64]: op %d", r[0].op);
                CHECK(deb_next_group(&p, e, r, 8) == 0, "end of groups");
            }
            if (d822_is(&f, "Description")) CHECK(f.vlen == strlen("corto\n largo\n .\n fin"), "continuation %zu", f.vlen);
        }
        CHECK(fields == (n ? 1 : 3), "campos %d", fields);
        n++;
    }
    CHECK(n == 2, "paragraphs %d", n);
}

static void test_crypto(void) {
    uint8_t o[64];
    char h[129];
    sha256("abc", 3, o);
    hex_encode(o, 32, h);
    CHECK(!strcmp(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"), "sha256 %s", h);
    Sha512 s;
    sha512_init(&s);
    sha512_update(&s, "abc", 3);
    sha512_final(&s, o);
    hex_encode(o, 64, h);
    CHECK(!strncmp(h, "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a", 64), "sha512 %s", h);
    /* RFC 8032, test 1 */
    uint8_t pk[32], sg[64];
    hex_decode("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", pk, 32);
    hex_decode("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b", sg, 64);
    CHECK(ed25519_verify(pk, sg, (const uint8_t *)"", 0) == 1, "ed25519 valid");
    sg[10] ^= 1;
    CHECK(ed25519_verify(pk, sg, (const uint8_t *)"", 0) == 0, "ed25519 alterada");
    /* RSA-2048 generated for the test (tests: e = 65537, message "LordOS pkg test") */
    static const uint8_t e[] = { 1, 0, 1 };
    uint8_t dig[32];
    sha256("LordOS pkg test", 15, dig);
    CHECK(rsa_verify(rsa_n, sizeof rsa_n, e, 3, rsa_sig, sizeof rsa_sig, HASH_SHA256, dig) == 1, "rsa valid");
    dig[0] ^= 1;
    CHECK(rsa_verify(rsa_n, sizeof rsa_n, e, 3, rsa_sig, sizeof rsa_sig, HASH_SHA256, dig) == 0, "rsa with another hash");
}

static void test_compress(void) {
    const char *want = "Package: hola\nVersion: 1.0\nDescription: hola hola hola hola hola hola hola hola\n";
    uint8_t *o;
    size_t ol;
    CHECK(!xz_decode(small_xz, sizeof small_xz, &o, &ol, 1 << 20) && ol == strlen(want) && !memcmp(o, want, ol), "xz");
    if (ol) free(o);
    ol = 0;
    CHECK(!gz_decode(small_gz, sizeof small_gz, &o, &ol, 1 << 20) && ol == strlen(want) && !memcmp(o, want, ol), "gz");
    if (ol) free(o);
    uint8_t bad[sizeof small_xz];
    memcpy(bad, small_xz, sizeof bad);
    bad[30] ^= 0x55;
    o = NULL;
    int r = xz_decode(bad, sizeof bad, &o, &ol, 1 << 20);
    CHECK(r != 0 || ol != strlen(want) || memcmp(o, want, ol), "damaged xz does not yield the same text");
    if (!r) free(o);
}

/* A small fake repository for the resolver. */
static const char *REPO =
    "Package: app\nVersion: 2.0\nArchitecture: amd64\nDepends: libfoo (>= 1.5), web-browser | firefox-esr\nRecommends: extra\nFilename: pool/a/app.deb\nSize: 100\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: app\n\n"
    "Package: libfoo\nVersion: 1.6\nArchitecture: amd64\nBreaks: oldtool (<< 3)\nFilename: pool/l/libfoo.deb\nSize: 10\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: lib\n\n"
    "Package: oldtool\nVersion: 3.0\nArchitecture: amd64\nDepends: libfoo\nFilename: pool/o/oldtool.deb\nSize: 5\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: tool\n\n"
    "Package: lynx\nVersion: 1\nArchitecture: amd64\nProvides: web-browser\nPriority: optional\nFilename: pool/l/lynx.deb\nSize: 7\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: b\n\n"
    "Package: firefox-esr\nVersion: 1\nArchitecture: amd64\nProvides: web-browser\nPriority: optional\nFilename: pool/f/ff.deb\nSize: 70\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: f\n\n"
    "Package: extra\nVersion: 1\nArchitecture: all\nFilename: pool/e/extra.deb\nSize: 1\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: e\n\n"
    "Package: mta-a\nVersion: 1\nArchitecture: amd64\nProvides: mail-transport-agent\nConflicts: mail-transport-agent\nFilename: pool/m/a.deb\nSize: 1\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: a\n\n"
    "Package: armonly\nVersion: 1\nArchitecture: arm64\nFilename: pool/x.deb\nSize: 1\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: x\n\n";

static const char *STATUS =
    "Package: libfoo\nStatus: install ok installed\nVersion: 1.0\nArchitecture: amd64\nDescription: lib\n\n"
    "Package: oldtool\nStatus: install ok installed\nVersion: 2.0\nArchitecture: amd64\nDepends: libfoo\nDescription: tool\n\n"
    "Package: user\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nDepends: oldtool\nDescription: u\n\n"
    "Package: mta-b\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nProvides: mail-transport-agent\nConflicts: mail-transport-agent\nDescription: b\n\n"
    "Package: dpkg\nStatus: install ok installed\nVersion: 1.22\nArchitecture: amd64\nEssential: yes\nDescription: d\n\n"
    "Package: user2\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nDepends: libdep | libalt\nRecommends: librec\nDescription: u2\n\n"
    "Package: libdep\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nDepends: libdeep\nDescription: d\n\n"
    "Package: libdeep\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nDescription: d\n\n"
    "Package: librec\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nDescription: r\n\n"
    "Package: libold\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nDescription: o\n\n"
    "Package: libmanual\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nDescription: m\n\n"
    "Package: gone\nStatus: deinstall ok config-files\nVersion: 1\nArchitecture: amd64\nDescription: g\n\n";

static int has(const Plan *p, int action, const char *name) {
    for (int i = 0; i < p->n; i++) if (p->items[i].action == action && !strcmp(p->items[i].name, name)) return 1;
    return 0;
}

/* A 64-bit computer with a 32-bit EFI (grubmeta.h, efi32.h): what brings the 64-bit GRUB or the BIOS one never takes the
 * place of grub-efi-ia32, whatever was confirmed; its own updates go on, and an update that can't go in with it waits
 * alone. With another firmware nothing of this applies, even if that package was installed by hand. */
#define GZ "Size: 1\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: g\n\n"
#define GCONF(a, b) "Conflicts: elilo, " a ", " b "\nReplaces: grub, " a ", " b "\n"
#define GINST(n) "Package: " n "\nStatus: install ok installed\nVersion: 2.12-9+u4\nArchitecture: amd64\n"
#define GREPO_COMMON(v) "Package: grub-common\nVersion: 2.12-9+" v "\nArchitecture: amd64\nFilename: p/gc.deb\n" GZ
#define GREPO_BIN(v) "Package: grub-efi-ia32-bin\nVersion: 2.12-9+" v "\nArchitecture: amd64\nDepends: grub-common (= 2.12-9+" v ")\nFilename: p/gib.deb\n" GZ
#define GREPO_IA32(v) "Package: grub-efi-ia32\nVersion: 2.12-9+" v "\nArchitecture: amd64\nDepends: grub-common (= 2.12-9+" v "), grub-efi-ia32-bin (= 2.12-9+" v ")\n" GCONF("grub-efi-amd64", "grub-pc") "Filename: p/gi.deb\n" GZ
static const char *const ia32_status[2] = {
    GINST("grub-common") "Description: g\n\n"
    GINST("grub-efi-ia32-bin") "Depends: grub-common (= 2.12-9+u4)\nDescription: g\n\n"
    GINST("grub-efi-ia32") "Provides: grub-efi\nDepends: grub-common (= 2.12-9+u4), grub-efi-ia32-bin (= 2.12-9+u4)\n" GCONF("grub-efi-amd64", "grub-pc") "Description: g\n\n"
    "Package: tool\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nDescription: t\n\n"
    "Package: other\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nDescription: t\n\n",
    GINST("grub-common") "Description: g\n\n"
    GINST("grub-pc") "Depends: grub-common (= 2.12-9+u4)\n" GCONF("grub-efi-ia32", "grub-efi-amd64") "Description: g\n\n" };

static int ia32_open(const char *dir, const char *repo, const char *status, Idx *x, Status *st) {
    char err[200] = "", sp[600];
    IdxBuilder *b = idxb_new();
    int s = idxb_source(b, "http://x", "test", "main", "test", "T", "T", 0, 0, 500);
    idxb_packages(b, s, repo, strlen(repo), "amd64");
    int bad = idxb_write(b, dir, "amd64", err, sizeof err);
    idxb_free(b);
    snprintf(sp, sizeof sp, "%s/status-ia32", dir);
    FILE *f = fopen(sp, "w");
    if (f) { fputs(status, f); fclose(f); }
    bad = bad || idx_open(x, dir) || status_load(st, sp, "amd64");
    unlink(sp);
    CHECK(!bad, "ia32: index and status: %s", err);
    return bad;
}

static int is_held(const Plan *p, const char *name) {
    for (int i = 0; i < p->nheld; i++) if (!strcmp(p->held[i], name)) return 1;
    return 0;
}

static void test_ia32_boot(const char *dir) {
    static const char *repo =
        GREPO_COMMON("u5") GREPO_BIN("u5") GREPO_IA32("u5")
        "Package: grub-efi-amd64\nVersion: 2.12-9+u5\nArchitecture: amd64\nDepends: grub-common (= 2.12-9+u5)\n" GCONF("grub-efi-ia32", "grub-pc") "Filename: p/ga.deb\n" GZ
        "Package: grub-pc\nVersion: 2.12-9+u5\nArchitecture: amd64\nDepends: grub-common (= 2.12-9+u5)\n" GCONF("grub-efi-ia32", "grub-efi-amd64") "Filename: p/gp.deb\n" GZ
        "Package: needs64\nVersion: 1\nArchitecture: amd64\nDepends: grub-efi-amd64\nFilename: p/n.deb\n" GZ
        "Package: needsany\nVersion: 1\nArchitecture: amd64\nDepends: grub-efi-amd64 | grub-pc | grub-efi-ia32\nFilename: p/a.deb\n" GZ
        "Package: tool\nVersion: 2\nArchitecture: amd64\nDepends: grub-efi-amd64\nFilename: p/t.deb\n" GZ;
    /* the two computers: the one with the 32-bit EFI, and any other */
    char fw[2][600], file[1400];
    for (int e = 0; e < 2; e++) {
        snprintf(fw[e], sizeof fw[e], "%s/fw%d", dir, e);
        snprintf(file, sizeof file, "mkdir -p '%s/sys/firmware/efi'", fw[e]);
        if (system(file)) perror(file);
        snprintf(file, sizeof file, "%s/sys/firmware/efi/fw_platform_size", fw[e]);
        FILE *f = fopen(file, "w");
        if (f) { fputs(e ? "64\n" : "32\n", f); fclose(f); }
    }
#if defined(__x86_64__)
    const int is32 = 1;
#else
    const int is32 = 0;                 /* only an x86-64 computer can have one */
#endif
    CHECK(efi32_firmware(fw[0]) == is32 && !efi32_firmware(fw[1]), "ia32: the firmware's word size");

    /* m 0: grub-efi-ia32 installed; 1: grub-pc. e 0: a 32-bit EFI; 1: another firmware */
    for (int m = 0; m < 2; m++) for (int e = 0; e < 2; e++) {
        Idx x;
        Status st;
        if (ia32_open(dir, repo, ia32_status[m], &x, &st)) return;
        const int kept = !m && !e && is32;
        const char *mine = m ? "grub-pc" : "grub-efi-ia32";
        for (int rm = 0; rm < 2; rm++) {
            PlanOpts o = { .allow_remove = rm, .cascade = rm, .fw_root = fw[e] };
            static const char *const ask[] = { "needs64", "grub-efi-amd64", "grub-pc" };
            Plan p;
            for (int i = 0; i < (m ? 2 : 3); i++) {
                plan_make(&x, &st, &ask[i], 1, NULL, 0, &o, &p);
                if (kept) CHECK(!p.ok && lerr_has(p.err, "pkg.conflictInstalled") && !has(&p, PA_REMOVE, "grub-efi-ia32"), "32-bit EFI: %s refused, confirmed %d: %s", ask[i], rm, p.err);
                else CHECK(p.ok == rm && has(&p, PA_REMOVE, mine), "other firmware: %s as always, confirmed %d: %s", ask[i], rm, p.err);
                plan_free(&p);
            }
            if (m) continue;
            const char *any[] = { "needsany" };
            plan_make(&x, &st, any, 1, NULL, 0, &o, &p);
            if (kept) CHECK(p.ok && has(&p, PA_INSTALL, "needsany") && !has(&p, PA_REMOVE, "grub-efi-ia32") && !has(&p, PA_INSTALL, "grub-efi-amd64"), "32-bit EFI: an alternative it satisfies: %s", p.err);
            plan_free(&p);
            /* everything: GRUB goes up, what wants the 64-bit one waits */
            o.upgrade_all = 1;
            plan_make(&x, &st, NULL, 0, NULL, 0, &o, &p);
            CHECK(p.ok && has(&p, PA_UPGRADE, "grub-efi-ia32") && has(&p, PA_UPGRADE, "grub-efi-ia32-bin") && has(&p, PA_UPGRADE, "grub-common"), "GRUB's update: %s", p.err);
            CHECK(p.nheld == 1 && is_held(&p, "tool") && !has(&p, PA_INSTALL, "grub-efi-amd64") && !has(&p, PA_REMOVE, "grub-efi-ia32"), "tool is held (%d)", p.nheld);
            plan_free(&p);
        }
        if (!m) {
            Plan p;
            PlanOpts o = { .fw_root = fw[e] };
            const char *rm[] = { "grub-efi-ia32" }, *common[] = { "grub-common" }, *tool[] = { "tool" };
            plan_make(&x, &st, NULL, 0, rm, 1, &o, &p);
            CHECK(p.ok && has(&p, PA_REMOVE, "grub-efi-ia32"), "asked for by name, it can be removed: %s", p.err);
            plan_free(&p);
            /* what it stands on isn't removed from under it */
            o.cascade = 1;
            plan_make(&x, &st, NULL, 0, common, 1, &o, &p);
            CHECK(p.ok == !kept && has(&p, PA_REMOVE, "grub-efi-ia32") == !kept, "grub-common's removal with all that needs it: %s", p.err);
            plan_free(&p);
            /* listed as a dependency nothing needs any more: an orphan elsewhere, never there */
            static const char *const autos[] = { "grub-common", "grub-efi-ia32", "grub-efi-ia32-bin" };
            o = (PlanOpts){ .orphans = 1, .autos = autos, .nautos = 3, .fw_root = fw[e] };
            plan_make(&x, &st, NULL, 0, tool, 1, &o, &p);
            CHECK(p.ok && has(&p, PA_REMOVE, "tool"), "tool removed: %s", p.err);
            CHECK(has(&p, PA_REMOVE, "grub-efi-ia32") == !kept && has(&p, PA_REMOVE, "grub-efi-ia32-bin") == !kept && has(&p, PA_REMOVE, "grub-common") == !kept, "the orphan clean-up");
            plan_free(&p);
        }
        /* a .deb file from outside: dpkg would take grub-efi-ia32 away for one that conflicts with it */
        static const struct { const char *name, *ver, *prov, *conf, *brk; int hits; } file_[] = {
            { "grub-efi-amd64", "2.12-9+u5", NULL, "elilo, grub-efi-ia32, grub-pc", NULL, 1 },
            { "grub-pc", "3", NULL, NULL, NULL, 1 },                                      /* only the installed one says it */
            { "other-grub", "1", "grub-pc", NULL, NULL, 1 },
            { "other-grub", "1", NULL, "grub-efi", NULL, 1 },                             /* what it provides */
            { "other-grub", "1", NULL, NULL, "grub-efi-ia32 (<< 3)", 1 },
            { "other-grub", "1", NULL, NULL, "grub-efi-ia32 (<< 2)", 0 },
            { "other-grub", "1", NULL, "grub-efi-ia32-bin", NULL, 0 },
            { "grub-efi-ia32", "2.12-9+u5", "grub-efi", "elilo, grub-efi-amd64, grub-efi, grub-pc", NULL, 0 },    /* its own update */
            { "app", "1", NULL, NULL, NULL, 0 } };
        for (size_t i = 0; i < sizeof file_ / sizeof *file_; i++)
            CHECK(plan_file_hits_ia32_boot(&st, fw[e], file_[i].name, file_[i].ver, file_[i].prov, file_[i].conf, file_[i].brk) == (kept && file_[i].hits),
                  "a .deb file, %d: %s %s", (int)i, file_[i].name, kept ? "32-bit EFI" : "other");
        status_free(&st);
        idx_close(&x);
    }

    /* a newer grub-common and no newer grub-efi-ia32 (a pin, another source, Debian leaving it out): that update waits,
     * the others go in. n 0: only grub-common is newer; 1: the 32-bit files too */
    static const char *const partial[2] = {
        GREPO_COMMON("u6") GREPO_BIN("u4") GREPO_IA32("u4")
        "Package: needsnew\nVersion: 1\nArchitecture: amd64\nDepends: grub-common (= 2.12-9+u6)\nFilename: p/nn.deb\n" GZ
        "Package: other\nVersion: 2\nArchitecture: amd64\nFilename: p/o.deb\n" GZ,
        GREPO_COMMON("u6") GREPO_BIN("u6") GREPO_IA32("u4")
        "Package: needsnew\nVersion: 1\nArchitecture: amd64\nDepends: grub-common (= 2.12-9+u6)\nFilename: p/nn.deb\n" GZ
        "Package: other\nVersion: 2\nArchitecture: amd64\nFilename: p/o.deb\n" GZ };
    for (int n = 0; n < 2; n++) for (int e = 0; e < 2; e++) {
        Idx x;
        Status st;
        if (ia32_open(dir, partial[n], ia32_status[0], &x, &st)) return;
        const int kept = !e && is32;
        for (int rm = 0; rm < 2; rm++) {
            PlanOpts o = { .allow_remove = rm, .cascade = rm, .fw_root = fw[e] };
            Plan p;
            const char *nn[] = { "needsnew" };
            plan_make(&x, &st, nn, 1, NULL, 0, &o, &p);
            CHECK(p.ok == (!kept && rm) && has(&p, PA_REMOVE, "grub-efi-ia32") == !kept, "what would leave it without grub-common, confirmed %d: %s", rm, p.err);
            plan_free(&p);
            o.upgrade_all = 1;
            plan_make(&x, &st, NULL, 0, NULL, 0, &o, &p);
            if (kept) {
                CHECK(p.ok && has(&p, PA_UPGRADE, "other") && p.n == 1, "32-bit EFI: the rest of the updates go in (%d changes): %s", p.n, p.err);
                CHECK(p.nheld == 1 + n && is_held(&p, "grub-common") && is_held(&p, "grub-efi-ia32-bin") == n && p.held_why[0][0], "32-bit EFI: only GRUB's wait (%d): %s", p.nheld, p.held_why[0]);
            } else CHECK(p.ok == rm && has(&p, PA_UPGRADE, "other") && has(&p, PA_REMOVE, "grub-efi-ia32"), "other firmware: as always, confirmed %d: %s", rm, p.err);
            plan_free(&p);
        }
        status_free(&st);
        idx_close(&x);
    }
}

static void test_resolver(const char *dir) {
    IdxBuilder *b = idxb_new();
    int s = idxb_source(b, "http://x", "test", "main", "test", "T", "T", 0, 0, 500);
    idxb_packages(b, s, REPO, strlen(REPO), "amd64");
    char err[200];
    CHECK(!idxb_write(b, dir, "amd64", err, sizeof err), "write index: %s", err);
    idxb_free(b);
    char sp[600];
    snprintf(sp, sizeof sp, "%s/status", dir);
    FILE *f = fopen(sp, "w");
    fputs(STATUS, f);
    fclose(f);
    Idx x;
    Status st = { 0 };
    CHECK(!idx_open(&x, dir) && x.h->npkg == 7, "index opened (the arm64 one is left out): %u", x.map ? x.h->npkg : 0);
    CHECK(!status_load(&st, sp, "amd64") && st.n == 11, "status: %d instalados", st.n);
    Plan p;
    PlanOpts o = { 0 };
    const char *app[] = { "app" };
    plan_make(&x, &st, app, 1, NULL, 0, &o, &p);
    /* libfoo goes up to 1.6, which breaks oldtool (<< 3): oldtool is upgraded to 3.0; the virtual
     * browser is provided by one of the two (the first by priority and name) */
    CHECK(p.ok, "plan app: %s", p.err);
    CHECK(has(&p, PA_INSTALL, "app") && has(&p, PA_UPGRADE, "libfoo") && has(&p, PA_UPGRADE, "oldtool"), "app + libfoo + oldtool");
    CHECK(has(&p, PA_INSTALL, "lynx") ^ has(&p, PA_INSTALL, "firefox-esr"), "one browser");
    CHECK(!has(&p, PA_INSTALL, "extra"), "no recommends");
    plan_free(&p);
    o.recommends = 1;
    plan_make(&x, &st, app, 1, NULL, 0, &o, &p);
    CHECK(p.ok && has(&p, PA_INSTALL, "extra"), "with recommends");
    plan_free(&p);
    /* removing libfoo: oldtool and user must go too (cascade) */
    o = (PlanOpts){ 0 };
    const char *rm[] = { "libfoo" };
    plan_make(&x, &st, NULL, 0, rm, 1, &o, &p);
    CHECK(!p.ok && lerr_has(p.err, "pkg.removeAlso") && has(&p, PA_REMOVE, "oldtool") && has(&p, PA_REMOVE, "user"), "cascade asks for confirmation: %s", p.err);
    plan_free(&p);
    o.cascade = 1;
    plan_make(&x, &st, NULL, 0, rm, 1, &o, &p);
    CHECK(p.ok && p.n == 3, "cascada confirmada: %d", p.n);
    plan_free(&p);
    const char *ess[] = { "dpkg" };
    plan_make(&x, &st, NULL, 0, ess, 1, &o, &p);
    CHECK(!p.ok && lerr_has(p.err, "pkg.removeEssential"), "dpkg is not removed: %s", p.err);
    plan_free(&p);
    /* two MTAs: installing mta-a removes mta-b (with confirmation) */
    o = (PlanOpts){ 0 };
    const char *mta[] = { "mta-a" };
    plan_make(&x, &st, mta, 1, NULL, 0, &o, &p);
    CHECK(!p.ok && has(&p, PA_REMOVE, "mta-b"), "conflict with mta-b asks for confirmation: %s", p.err);
    plan_free(&p);
    o.allow_remove = 1;
    plan_make(&x, &st, mta, 1, NULL, 0, &o, &p);
    CHECK(p.ok && has(&p, PA_REMOVE, "mta-b") && has(&p, PA_INSTALL, "mta-a"), "mta-a replaces mta-b: %s", p.err);
    plan_free(&p);
    /* virtual with several providers */
    const char *wb[] = { "web-browser" };
    plan_make(&x, &st, wb, 1, NULL, 0, &o, &p);
    CHECK(!p.ok && lerr_has(p.err, "pkg.virtual"), "virtual: %s", p.err);
    plan_free(&p);
    /* orphans: libdep, libdeep and librec are automatic dependencies of user2; libold is used by
     * nobody; libmanual is not automatic */
    static const char *const autos[] = { "libdep", "libdeep", "librec", "libold" };
    o = (PlanOpts){ .orphans = 1, .autos = autos, .nautos = 4 };
    plan_make(&x, &st, NULL, 0, NULL, 0, &o, &p);
    CHECK(p.ok && p.n == 1 && has(&p, PA_REMOVE, "libold") && !strcmp(p.items[0].reason, "pkg.why.auto") && p.items[0].orphan, "autoremove: only libold (%d)", p.n);
    plan_free(&p);
    const char *u2[] = { "user2" };
    plan_make(&x, &st, NULL, 0, u2, 1, &o, &p);
    CHECK(p.ok && p.n == 5 && has(&p, PA_REMOVE, "libdep") && has(&p, PA_REMOVE, "libdeep") && has(&p, PA_REMOVE, "librec") &&
          has(&p, PA_REMOVE, "libold") && !has(&p, PA_REMOVE, "libmanual"), "removing user2 takes its dependencies, without --cascade: %d %s", p.n, p.err);
    plan_free(&p);
    o.orphans = 0;
    plan_make(&x, &st, NULL, 0, u2, 1, &o, &p);
    CHECK(p.ok && p.n == 1, "--keep-orphans: %d", p.n);
    plan_free(&p);
    /* upgrade everything */
    o = (PlanOpts){ .upgrade_all = 1 };
    plan_make(&x, &st, NULL, 0, NULL, 0, &o, &p);
    CHECK(p.ok && has(&p, PA_UPGRADE, "libfoo") && has(&p, PA_UPGRADE, "oldtool"), "upgrade: %s", p.err);
    int ord[16], grp[16];
    int n = plan_order(&x, &p, ord, grp);
    /* one dpkg run; libfoo 1.6 breaks the installed oldtool 2.0, so oldtool is unpacked first (dpkg checks a
     * Breaks when it unpacks; oldtool's Depends on libfoo waits for the configure step) */
    CHECK(n == 2 && grp[0] == grp[1] && !strcmp(p.items[ord[0]].name, "oldtool"), "order: oldtool (broken by libfoo) before libfoo");
    plan_free(&p);
    status_free(&st);
    idx_close(&x);
}

/* apt's preferences: the Raspberry Pi image's pins (tools/rpi/rootfs/etc/apt/preferences.d/raspberrypi
 * and build-img.sh's lordos-kernel), checked against what apt chooses. */
static const char *PI_DEBIAN =
    "Package: chromium\nVersion: 140.0-1~deb13u1\nArchitecture: arm64\nFilename: pool/c/chromium.deb\nSize: 9\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: c\n\n"
    "Package: bluez\nVersion: 5.82-1\nArchitecture: arm64\nFilename: pool/b/bluez.deb\nSize: 9\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: b\n\n"
    "Package: mesa\nVersion: 25.0-1\nArchitecture: arm64\nFilename: pool/m/mesa.deb\nSize: 9\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: m\n\n";
static const char *PI_RPI =
    "Package: chromium\nVersion: 1:141.0-1+rpt1\nArchitecture: arm64\nFilename: pool/c/chromium-rpt.deb\nSize: 9\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: c\n\n"
    "Package: bluez\nVersion: 5.82-1+rpt2\nArchitecture: arm64\nFilename: pool/b/bluez-rpt.deb\nSize: 9\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: b\n\n"
    "Package: rpi-eeprom\nVersion: 28.4-1\nArchitecture: all\nFilename: pool/r/rpi-eeprom.deb\nSize: 9\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: r\n\n"
    "Package: raspi-config\nVersion: 2025\nArchitecture: all\nFilename: pool/r/raspi-config.deb\nSize: 9\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: r\n\n"
    "Package: linux-image-rpi-2712\nVersion: 1:6.12.47-1+rpt1\nArchitecture: arm64\nFilename: pool/l/k.deb\nSize: 9\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: k\n\n";
static const char *PI_LORDOS =
    "Package: rpi-eeprom\nVersion: 28.3-1\nArchitecture: all\nFilename: pool/rpi/r/rpi-eeprom.deb\nSize: 9\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: r\n\n";
static const char *PI_PREFS =
    "# LordOS on Raspberry Pi\n"
    "Package: *\nPin: origin archive.raspberrypi.com\nPin-Priority: 100\n\n"
    "Package: raspi-firmware linux-image-rpi-* linux-image-*-rpi-* rpi-eeprom raspi-utils* raspberrypi-archive-keyring\n"
    "Pin: origin archive.raspberrypi.com\nPin-Priority: 990\n";
static const char *PI_KERNEL =
    "Explanation: LordOS's own kernel\nPackage: linux-image-rpi-2712 linux-image-*+rpt-rpi-2712\nPin: version *\nPin-Priority: -1\n";

static void write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    if (f) { fputs(text, f); fclose(f); }
}

static const char *cand_ver(const Idx *x, const char *name, const StPkg *inst) {
    long c = pkg_candidate(x, name, strlen(name), inst);
    return c < 0 ? "-" : idx_s(x, x->pkg[c].version);
}

/* (0.8.7) lordos-hwdata, the signed tested-hardware snapshot (tools/iso/mkdeb-hwdata.sh): an Architecture: all
 * package that lordos depends on, whose versions are dates. Updating lordos from a release without it brings it
 * in, and a newer snapshot alone is an ordinary upgrade (docs/BENCHMARK.md, "Newer snapshots between releases"). */
static const char *HW_REPO =
    "Package: lordos\nVersion: 0.8.7\nArchitecture: amd64\nDepends: libc6 (>= 2.38), lordos-hwdata (>= 2026.10.27)\nFilename: pool/main/l/lordos/lordos_0.8.7_amd64.deb\nSize: 9000\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: l\n\n"
    "Package: lordos-hwdata\nVersion: 2026.10.29\nArchitecture: all\nMulti-Arch: foreign\nFilename: pool/main/l/lordos-hwdata/lordos-hwdata_2026.10.29_all.deb\nSize: 3\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: h\n\n"
    "Package: lordos-hwdata\nVersion: 2026.11.05.1\nArchitecture: all\nMulti-Arch: foreign\nFilename: pool/main/l/lordos-hwdata/lordos-hwdata_2026.11.05.1_all.deb\nSize: 3\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: h\n\n"
    "Package: lordos-hwdata\nVersion: 2026.11.05\nArchitecture: all\nMulti-Arch: foreign\nFilename: pool/main/l/lordos-hwdata/lordos-hwdata_2026.11.05_all.deb\nSize: 3\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: h\n\n";
static const char *HW_OLD =        /* a 0.8.5 system: no lordos-hwdata */
    "Package: libc6\nStatus: install ok installed\nVersion: 2.41\nArchitecture: amd64\nDescription: c\n\n"
    "Package: lordos\nStatus: install ok installed\nVersion: 0.8.5\nArchitecture: amd64\nDepends: libc6 (>= 2.38)\nDescription: l\n\n";
static const char *HW_NEW =        /* 0.8.7 with an older snapshot */
    "Package: libc6\nStatus: install ok installed\nVersion: 2.41\nArchitecture: amd64\nDescription: c\n\n"
    "Package: lordos\nStatus: install ok installed\nVersion: 0.8.7\nArchitecture: amd64\nDepends: libc6 (>= 2.38), lordos-hwdata (>= 2026.10.27)\nDescription: l\n\n"
    "Package: lordos-hwdata\nStatus: install ok installed\nVersion: 2026.10.29\nArchitecture: all\nDescription: h\n\n";

/* An upgrade brings the Recommends the new version adds (0.8.8.7: whiptail and zstd), never one the installed version
 * already had (screen: the user removed it), and one missing from the index doesn't stop it (nowhere; firmware-mediatek,
 * #227, on a system whose sources leave out non-free-firmware). */
static const char *REC_REPO =
    "Package: lordos\nVersion: 0.8.8.7\nArchitecture: amd64\nDepends: libc6\nRecommends: screen, vim, whiptail, zstd | gzip, nowhere, firmware-mediatek\nFilename: pool/l.deb\nSize: 9\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: l\n\n"
    "Package: screen\nVersion: 1\nArchitecture: amd64\nFilename: pool/s.deb\nSize: 1\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: s\n\n"
    "Package: whiptail\nVersion: 1\nArchitecture: amd64\nFilename: pool/w.deb\nSize: 1\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: w\n\n"
    "Package: zstd\nVersion: 1\nArchitecture: amd64\nFilename: pool/z.deb\nSize: 1\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: z\n\n";
static const char *REC_STATUS =
    "Package: libc6\nStatus: install ok installed\nVersion: 2.41\nArchitecture: amd64\nDescription: c\n\n"
    "Package: vim\nStatus: install ok installed\nVersion: 9\nArchitecture: amd64\nDescription: v\n\n"
    "Package: lordos\nStatus: install ok installed\nVersion: 0.8.8.6\nArchitecture: amd64\nDepends: libc6\nRecommends: screen, vim\nDescription: l\n\n";

static void test_new_recommends(const char *dir) {
    IdxBuilder *b = idxb_new();
    int s = idxb_source(b, "http://x", "test", "main", "test", "T", "T", 0, 0, 500);
    idxb_packages(b, s, REC_REPO, strlen(REC_REPO), "amd64");
    char err[200], sp[600];
    snprintf(sp, sizeof sp, "%s/rec", dir);
    mkdir(sp, 0700);
    CHECK(!idxb_write(b, sp, "amd64", err, sizeof err), "rec index: %s", err);
    idxb_free(b);
    Idx x;
    CHECK(!idx_open(&x, sp) && x.h->npkg == 4, "rec index opened");
    snprintf(sp, sizeof sp, "%s/rec/status", dir);
    FILE *f = fopen(sp, "w");
    fputs(REC_STATUS, f);
    fclose(f);
    Status st = { 0 };
    CHECK(!status_load(&st, sp, "amd64") && st.n == 3, "rec status");
    Plan p;
    PlanOpts o = { .upgrade_all = 1 };
    plan_make(&x, &st, NULL, 0, NULL, 0, &o, &p);
    CHECK(p.ok && has(&p, PA_UPGRADE, "lordos"), "rec: lordos upgraded: %s", p.err);
    CHECK(has(&p, PA_INSTALL, "whiptail") && has(&p, PA_INSTALL, "zstd"), "rec: the new Recommends come with the upgrade");
    CHECK(!has(&p, PA_INSTALL, "screen"), "rec: one the old version recommended (and the user removed) stays out");
    CHECK(p.n == 3, "rec: nothing else (the missing one doesn't stop it): %d", p.n);
    plan_free(&p);
    const char *lo[] = { "lordos" };
    o = (PlanOpts){ 0 };
    plan_make(&x, &st, lo, 1, NULL, 0, &o, &p);
    CHECK(p.ok && has(&p, PA_INSTALL, "whiptail") && has(&p, PA_INSTALL, "zstd") && !has(&p, PA_INSTALL, "screen"), "rec: updating lordos alone does the same");
    plan_free(&p);
    status_free(&st);
    idx_close(&x);
}

static const char *item_ver(const Plan *p, const char *name) {
    for (int i = 0; i < p->n; i++) if (!strcmp(p->items[i].name, name)) return p->items[i].version;
    return "-";
}

static void test_hwdata(const char *dir) {
    char idir[700], sp[700], err[200];
    snprintf(idir, sizeof idir, "%s/hwidx", dir);
    mkdir(idir, 0755);
    CHECK(ver_cmp("2026.11.05.1", "2026.11.05") > 0 && ver_cmp("2026.11.05", "2026.10.29.9") > 0 && ver_cmp("2026.10.29", "2026.10.27") > 0,
          "snapshot versions: the date, then .N for a second one that day");
    IdxBuilder *b = idxb_new();
    int s = idxb_source(b, "https://lordos.org/apt", "stable", "main", "stable", "LordOS", "LordOS", 0, 0, 500);
    idxb_packages(b, s, HW_REPO, strlen(HW_REPO), "amd64");
    CHECK(!idxb_write(b, idir, "amd64", err, sizeof err), "write hwdata index: %s", err);
    idxb_free(b);
    Idx x;
    CHECK(!idx_open(&x, idir) && x.h->npkg == 4, "hwdata index: the all packages are in the amd64 one (%u)", x.map ? x.h->npkg : 0);
    Status st = { 0 };
    Plan p;
    PlanOpts o = { 0 };
    /* Store → Updates' LordOS card: pkg-install lordos brings the new dependency, its newest version */
    snprintf(sp, sizeof sp, "%s/hwstatus-old", dir);
    write_text(sp, HW_OLD);
    CHECK(!status_load(&st, sp, "amd64") && st.n == 2, "old status");
    const char *lo[] = { "lordos" };
    plan_make(&x, &st, lo, 1, NULL, 0, &o, &p);
    CHECK(p.ok && p.n == 2 && has(&p, PA_UPGRADE, "lordos") && has(&p, PA_INSTALL, "lordos-hwdata") && !strcmp(item_ver(&p, "lordos-hwdata"), "2026.11.05.1"),
          "updating lordos installs lordos-hwdata 2026.11.05.1: %d %s %s", p.n, item_ver(&p, "lordos-hwdata"), p.err);
    plan_free(&p);
    /* Update all (pkg-upgrade) does the same */
    o = (PlanOpts){ .upgrade_all = 1 };
    plan_make(&x, &st, NULL, 0, NULL, 0, &o, &p);
    CHECK(p.ok && has(&p, PA_UPGRADE, "lordos") && has(&p, PA_INSTALL, "lordos-hwdata"), "update all brings lordos-hwdata too: %s", p.err);
    plan_free(&p);
    status_free(&st);
    /* between releases: only the snapshot is newer, an upgrade of one package */
    snprintf(sp, sizeof sp, "%s/hwstatus-new", dir);
    write_text(sp, HW_NEW);
    memset(&st, 0, sizeof st);
    CHECK(!status_load(&st, sp, "amd64") && st.n == 3, "new status");
    plan_make(&x, &st, NULL, 0, NULL, 0, &o, &p);
    CHECK(p.ok && p.n == 1 && has(&p, PA_UPGRADE, "lordos-hwdata") && !strcmp(item_ver(&p, "lordos-hwdata"), "2026.11.05.1"),
          "a newer snapshot alone: one upgrade, %d %s", p.n, p.err);
    plan_free(&p);
    status_free(&st);
    idx_close(&x);
}

/* (0.8.10.3) the Android image as a package of its own (docs/ANDROID-IMAGE-PACKAGE.md): lordos-bridge-android depends
 * on the lordos-android-image versions its lord-droid runs, as a range ("(>= 17.0~b25b), (<< 18~)"). Turning Android on
 * installs both; a newer image of the series arrives as an upgrade of the image alone; an image outside the range is
 * never installed. */
#define AI_SHA "SHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: x\n\n"
#define AI_BRIDGE(v, dep) "Package: lordos-bridge-android\nVersion: " v "\nArchitecture: amd64\nDepends: libc6" dep "\nFilename: pool/b" v ".deb\nSize: 9\n" AI_SHA
#define AI_RANGE ", lordos-android-image (>= 17.0~b25b), lordos-android-image (<< 18~)"
#define AI_IMAGE(v) "Package: lordos-android-image\nVersion: " v "\nArchitecture: amd64\nFilename: pool/i" v ".deb\nSize: 2500000000\n" AI_SHA
#define AI_LIBC "Package: libc6\nVersion: 2.41\nArchitecture: amd64\nFilename: pool/c.deb\nSize: 9\n" AI_SHA
static Idx ai_index(const char *dir, const char *sub, const char *repo, unsigned n) {
    char idir[700], err[200];
    snprintf(idir, sizeof idir, "%s/%s", dir, sub);
    mkdir(idir, 0755);
    IdxBuilder *b = idxb_new();
    int s = idxb_source(b, "https://lordos.org/apt", "stable", "main", "stable", "LordOS", "LordOS", 0, 0, 500);
    idxb_packages(b, s, repo, strlen(repo), "amd64");
    CHECK(!idxb_write(b, idir, "amd64", err, sizeof err), "android image: write index %s: %s", sub, err);
    idxb_free(b);
    Idx x;
    CHECK(!idx_open(&x, idir) && x.h->npkg == n, "android image: index %s opened (%u)", sub, x.map ? x.h->npkg : 0);
    return x;
}
static void ai_status(const char *dir, Status *st, const char *name, const char *text, int n) {
    char sp[700];
    snprintf(sp, sizeof sp, "%s/%s", dir, name);
    write_text(sp, text);
    memset(st, 0, sizeof *st);
    CHECK(!status_load(st, sp, "amd64") && st->n == n, "android image: status %s", name);
}
static void test_android_image(const char *dir) {
    CHECK(ver_cmp("17.0~b25b", "17.0~b25") > 0 && ver_cmp("17.0~b26", "17.0~b25b") > 0 && ver_cmp("17.0", "17.0~b26") > 0 &&
          ver_cmp("17.0+b27", "17.0") > 0 && ver_cmp("18~", "17.9+b99") > 0 && ver_cmp("18.0~b1", "18~") > 0,
          "android image versions: ~bN before the plain series, 18~ before any 18");
    const char *bridge[] = { "lordos-bridge-android" }, *both[] = { "lordos-bridge-android", "lordos-android-image" };
    Plan p;
    PlanOpts o = { 0 };
    Status st;
    ai_status(dir, &st, "aist-none", "Package: libc6\nStatus: install ok installed\nVersion: 2.41\nArchitecture: amd64\nDescription: c\n\n", 1);
    /* turning on: the bridge brings the image in range */
    Idx x = ai_index(dir, "aiidx1", AI_LIBC AI_BRIDGE("0.0.3", AI_RANGE) AI_IMAGE("17.0~b26"), 3);
    plan_make(&x, &st, bridge, 1, NULL, 0, &o, &p);
    CHECK(p.ok && p.n == 2 && has(&p, PA_INSTALL, "lordos-android-image") && !strcmp(item_ver(&p, "lordos-android-image"), "17.0~b26"),
          "android image: the bridge brings 17.0~b26: %d %s", p.n, p.err);
    plan_free(&p);
    plan_make(&x, &st, both, 2, NULL, 0, &o, &p);
    CHECK(p.ok && p.n == 2 && p.download == 2500000009ULL, "android image: both named, one plan, the image's size counted (%llu) %s",
          (unsigned long long)p.download, p.err);
    plan_free(&p);
    idx_close(&x);
    /* the next series (18) only: never installed for this bridge */
    x = ai_index(dir, "aiidx2", AI_LIBC AI_BRIDGE("0.0.3", AI_RANGE) AI_IMAGE("18.0~b1"), 3);
    plan_make(&x, &st, both, 2, NULL, 0, &o, &p);
    CHECK(!p.ok, "android image: 18.0~b1 is outside the range: no plan (%s)", p.err);
    plan_free(&p);
    idx_close(&x);
    /* an image older than the range: refused too */
    x = ai_index(dir, "aiidx3", AI_LIBC AI_BRIDGE("0.0.3", AI_RANGE) AI_IMAGE("17.0~b25"), 3);
    plan_make(&x, &st, bridge, 1, NULL, 0, &o, &p);
    CHECK(!p.ok, "android image: 17.0~b25 is below the range: no plan (%s)", p.err);
    plan_free(&p);
    idx_close(&x);
    status_free(&st);
    /* an older bridge without the Depends (a test machine): Update all brings the image with the new bridge */
    ai_status(dir, &st, "aist-old",
              "Package: libc6\nStatus: install ok installed\nVersion: 2.41\nArchitecture: amd64\nDescription: c\n\n"
              "Package: lordos-bridge-android\nStatus: install ok installed\nVersion: 0.0.2\nArchitecture: amd64\nDepends: libc6\nDescription: b\n\n", 2);
    x = ai_index(dir, "aiidx4", AI_LIBC AI_BRIDGE("0.0.3", AI_RANGE) AI_IMAGE("17.0~b25b"), 3);
    o = (PlanOpts){ .upgrade_all = 1 };
    plan_make(&x, &st, NULL, 0, NULL, 0, &o, &p);
    CHECK(p.ok && has(&p, PA_UPGRADE, "lordos-bridge-android") && has(&p, PA_INSTALL, "lordos-android-image"),
          "android image: update all brings the image with the new bridge: %d %s", p.n, p.err);
    plan_free(&p);
    idx_close(&x);
    status_free(&st);
    /* both installed: a newer image of the series is an upgrade of the image alone */
    ai_status(dir, &st, "aist-on",
              "Package: libc6\nStatus: install ok installed\nVersion: 2.41\nArchitecture: amd64\nDescription: c\n\n"
              "Package: lordos-bridge-android\nStatus: install ok installed\nVersion: 0.0.3\nArchitecture: amd64\nDepends: libc6" AI_RANGE "\nDescription: b\n\n"
              "Package: lordos-android-image\nStatus: install ok installed\nVersion: 17.0~b25b\nArchitecture: amd64\nDescription: i\n\n", 3);
    x = ai_index(dir, "aiidx5", AI_LIBC AI_BRIDGE("0.0.3", AI_RANGE) AI_IMAGE("17.0~b26"), 3);
    plan_make(&x, &st, NULL, 0, NULL, 0, &o, &p);
    CHECK(p.ok && p.n == 1 && has(&p, PA_UPGRADE, "lordos-android-image") && !strcmp(item_ver(&p, "lordos-android-image"), "17.0~b26"),
          "android image: a newer image alone: %d %s", p.n, p.err);
    plan_free(&p);
    idx_close(&x);
    /* the next series published before its bridge: Update all never installs it (held back or not offered) */
    x = ai_index(dir, "aiidx6", AI_LIBC AI_BRIDGE("0.0.3", AI_RANGE) AI_IMAGE("18.0~b1"), 3);
    plan_make(&x, &st, NULL, 0, NULL, 0, &o, &p);
    CHECK(!(p.ok && has(&p, PA_UPGRADE, "lordos-android-image")), "android image: 18.0~b1 never replaces the 17 image: %d held %d %s",
          p.n, p.nheld, p.err);
    plan_free(&p);
    /* removing completely: both packages in one plan */
    o = (PlanOpts){ 0 };
    plan_make(&x, &st, NULL, 0, both, 2, &o, &p);
    CHECK(p.ok && has(&p, PA_REMOVE, "lordos-bridge-android") && has(&p, PA_REMOVE, "lordos-android-image"),
          "android image: pkg-remove of both: %d %s", p.n, p.err);
    plan_free(&p);
    idx_close(&x);
    status_free(&st);
}
/* #674: lordos-themes is Architecture: all, so the versions built for a LordOS published only for PCs were listed for ARM
 * computers too, each needing exactly the lordos that index doesn't have. Update all held it back for ever while the
 * Store counted it: the list says it is held, and why. Then a computer both can update, and one with everything new. */
#define HZ "0000000000000000000000000000000000000000000000000000000000000000"
#define TH(v) "Package: lordos-themes\nVersion: " v "\nArchitecture: all\nDepends: lordos (= " v ")\nBreaks: lordos (<< " v ")\nFilename: t" v "\nSize: 9\nSHA256: " HZ "\n\n"
#define LO(v) "Package: lordos\nVersion: " v "\nArchitecture: amd64\nBreaks: lordos-themes (<< " v ")\nFilename: l" v "\nSize: 9\nSHA256: " HZ "\n\n"
#define INST(name, v, rest) "Package: " name "\nStatus: install ok installed\nVersion: " v "\nArchitecture: all\n" rest "\n"
static void test_held(const char *dir) {
    static const char *const ORPHANS = LO("0.8.10") LO("0.8.10.1") TH("0.8.10") TH("0.8.10.1") TH("0.8.10.2") TH("0.8.10.4")
                                       "Package: other\nVersion: 2\nArchitecture: all\nFilename: o\nSize: 9\nSHA256: " HZ "\n\n";
    static const char *const WHOLE = LO("0.8.10.1") LO("0.8.10.4") TH("0.8.10.1") TH("0.8.10.4");
    static const struct { const char *repo; unsigned npkg; const char *have; int nst, n, nheld; const char *what; } T[] = {
        { ORPHANS, 7, INST("lordos", "0.8.10.1", "") INST("lordos-themes", "0.8.10.1", "Depends: lordos (= 0.8.10.1)\n") INST("other", "1", ""), 3, 2, 1, "the reporter's: one held, the other offered" },
        { WHOLE, 4, INST("lordos", "0.8.10.1", "") INST("lordos-themes", "0.8.10.1", "Depends: lordos (= 0.8.10.1)\n"), 2, 2, 0, "both published: both offered" },
        { WHOLE, 4, INST("lordos", "0.8.10.4", "") INST("lordos-themes", "0.8.10.4", "Depends: lordos (= 0.8.10.4)\n"), 2, 0, 0, "up to date: nothing" },
    };
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) {
        char sub[24], stf[24];
        snprintf(sub, sizeof sub, "held%zu", i);
        snprintf(stf, sizeof stf, "heldst%zu", i);
        Idx x = ai_index(dir, sub, T[i].repo, T[i].npkg);
        Status st;
        ai_status(dir, &st, stf, T[i].have, T[i].nst);
        Upgrade *u;
        int n, held = 0;
        CHECK(!upgrades_list(&x, &st, &u, &n) && n == T[i].n, "held: %s: %d listed", T[i].what, n);
        for (int k = 0; k < n; k++) {
            held += u[k].held;
            if (u[k].held) CHECK(!strcmp(u[k].p->name, "lordos-themes") && strstr(u[k].why, "pkg.dependencyUninstallable") && strstr(u[k].why, "0.8.10.4"),
                                 "held: %s: %s because %s", T[i].what, u[k].p->name, u[k].why);
        }
        CHECK(held == T[i].nheld, "held: %s: %d held", T[i].what, held);
        free(u);
        status_free(&st);
        idx_close(&x);
    }
}


/* The search calls itself as deep as an index's alternatives (solve) and "Breaks, so upgraded too" chains
 * (apply_install, fix_clash) go. On a thread with a small stack, a chain longer than it holds is "too many
 * combinations", never a crash; with a stack for it, the same chain is planned; and an update held for it leaves the
 * others. Under build/pkg-asan-test too, whose frames are bigger. */
#define CHAIN 3000
extern size_t plan_stack_most;
typedef struct { const Idx *x; const Status *st; const char *install; PlanOpts o; Plan p; Upgrade *u; int n, list; } Deep;
static void *deep_run(void *a) {
    Deep *d = a;
    if (d->list) upgrades_list(d->x, d->st, &d->u, &d->n);
    else plan_make(d->x, d->st, &d->install, d->install ? 1 : 0, NULL, 0, &d->o, &d->p);
    return NULL;
}
static size_t deep_on(Deep *d, size_t stack) {
    pthread_attr_t at;
    pthread_t t;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, stack);
    plan_stack_most = 0;
    CHECK(!pthread_create(&t, &at, deep_run, d), "deep: a thread of %zu KB", stack / 1024);
    pthread_join(t, NULL);
    pthread_attr_destroy(&at);
    return plan_stack_most;
}
static void test_deep(const char *dir) {
    char *repo = malloc(CHAIN * 700), *have = malloc(CHAIN * 200), *w = repo, *h = have;
    if (!repo || !have) { CHECK(0, "deep: memory"); return; }
    /* a0 needs a1 or b1, a1 needs a2 or b2… (every bN a leaf); c0 2 breaks the older c1, whose update breaks the older c2… */
    for (int i = 0; i < CHAIN; i++) {
        w += sprintf(w, "Package: a%d\nVersion: 1\nArchitecture: all\n", i);
        if (i + 1 < CHAIN) w += sprintf(w, "Depends: a%d | b%d\n", i + 1, i + 1);
        w += sprintf(w, "Filename: a\nSize: 9\nSHA256: " HZ "\n\nPackage: b%d\nVersion: 1\nArchitecture: all\nFilename: b\nSize: 9\nSHA256: " HZ "\n\n", i);
        w += sprintf(w, "Package: c%d\nVersion: 2\nArchitecture: all\nBreaks: c%d (<< 2)\nFilename: c\nSize: 9\nSHA256: " HZ "\n\n", i, i + 1);
        h += sprintf(h, "Package: c%d\nStatus: install ok installed\nVersion: 1\nArchitecture: all\nDescription: c\n\n", i);
    }
    w += sprintf(w, "Package: other\nVersion: 2\nArchitecture: all\nFilename: o\nSize: 9\nSHA256: " HZ "\n\n");
    h += sprintf(h, "Package: other\nStatus: install ok installed\nVersion: 1\nArchitecture: all\nDescription: o\n\n");
    Idx x = ai_index(dir, "deep", repo, 3 * CHAIN + 1);
    Status st;
    ai_status(dir, &st, "deepst", have, CHAIN + 1);
    static const char *const TOP[] = { "a0", "c0" };
    for (int i = 0; i < 2; i++) {
        Deep d = { .x = &x, .st = &st, .install = TOP[i] };
        size_t used = deep_on(&d, 256 * 1024);
        CHECK(!d.p.ok && strstr(d.p.err, "pkg.tooManyCombinations"), "deep: %s with 256 KB: %s", TOP[i], d.p.err);
        CHECK(used < 256 * 1024, "deep: %s used %zu KB", TOP[i], used / 1024);
        plan_free(&d.p);
        d = (Deep){ .x = &x, .st = &st, .install = TOP[i] };
        used = deep_on(&d, 256u * 1024 * 1024);
        CHECK(used <= 8u * 1024 * 1024, "deep: %s with 256 MB takes 8 MB at most: %zu KB", TOP[i], used / 1024);
        CHECK(d.p.ok ? d.p.n == CHAIN : !!strstr(d.p.err, "pkg.tooManyCombinations"), "deep: %s with 256 MB: %d changes, %s", TOP[i], d.p.n, d.p.err);
        printf("deep %s: %d levels, %zu KB, %s\n", TOP[i], CHAIN, used / 1024, d.p.ok ? "planned" : "too many combinations");
        plan_free(&d.p);
    }
    Deep d = { .x = &x, .st = &st, .list = 1 };
    deep_on(&d, 256 * 1024);
    int other = 0;
    for (int i = 0; i < d.n; i++) if (!strcmp(d.u[i].p->name, "other")) other = !d.u[i].held;
    CHECK(d.n == CHAIN + 1 && other, "deep: the updates are listed, and the one outside the chain is offered (%d)", d.n);
    free(d.u);
    status_free(&st);
    idx_close(&x);
    free(repo);
    free(have);
}

/* (0.8.8.9) lordos and lordos-web (tools/iso/mkdeb.sh, mkdeb-web.sh): lordos "Breaks: lordos-web (<< its version)" and
 * lordos-web "Depends: lordos (= its version)". Updating lordos alone, or Update all, brings lordos-web with it,
 * and in the one dpkg run lordos-web comes first: dpkg checks a Breaks when it unpacks, against what's installed
 * then, so lordos first refused the old lordos-web ("deconfiguration is not permitted"). With no newer
 * lordos-web published, updating lordos asks to remove it instead of half-configuring it. */
static const char *WEB_REPO =
    "Package: lordos\nVersion: 0.8.8.9~test2\nArchitecture: amd64\nDepends: libc6\nBreaks: lordos-web (<< 0.8.8.9~test2)\nFilename: pool/l.deb\nSize: 9\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: l\n\n"
    "Package: lordos-web\nVersion: 0.8.8.9~test2\nArchitecture: amd64\nDepends: lordos (= 0.8.8.9~test2), libc6\nFilename: pool/w.deb\nSize: 9\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: w\n\n";
static const char *WEB_REPO_NOWEB =
    "Package: lordos\nVersion: 0.8.8.9~test2\nArchitecture: amd64\nDepends: libc6\nBreaks: lordos-web (<< 0.8.8.9~test2)\nFilename: pool/l.deb\nSize: 9\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: l\n\n"
    "Package: lordos-web\nVersion: 0.8.8.9~test1\nArchitecture: amd64\nDepends: lordos (= 0.8.8.9~test1), libc6\nFilename: pool/w1.deb\nSize: 9\nSHA256: 0000000000000000000000000000000000000000000000000000000000000000\nDescription: w\n\n";
static const char *WEB_STATUS =
    "Package: libc6\nStatus: install ok installed\nVersion: 2.41\nArchitecture: amd64\nDescription: c\n\n"
    "Package: lordos\nStatus: install ok installed\nVersion: 0.8.8.9~test1\nArchitecture: amd64\nDepends: libc6\nBreaks: lordos-web (<< 0.8.8.9~test1)\nDescription: l\n\n"
    "Package: lordos-web\nStatus: install ok installed\nVersion: 0.8.8.9~test1\nArchitecture: amd64\nDepends: lordos (= 0.8.8.9~test1), libc6\nDescription: w\n\n";

static Idx web_index(const char *dir, const char *sub, const char *repo) {
    char idir[700], err[200];
    snprintf(idir, sizeof idir, "%s/%s", dir, sub);
    mkdir(idir, 0755);
    IdxBuilder *b = idxb_new();
    int s = idxb_source(b, "https://lordos.org/apt", "stable", "main", "stable", "LordOS", "LordOS", 0, 0, 500);
    idxb_packages(b, s, repo, strlen(repo), "amd64");
    CHECK(!idxb_write(b, idir, "amd64", err, sizeof err), "web: write index %s: %s", sub, err);
    idxb_free(b);
    Idx x;
    CHECK(!idx_open(&x, idir) && x.h->npkg == 2, "web: index %s opened", sub);
    return x;
}

static void web_check_order(const Idx *x, const Plan *p, const char *what) {
    int ord[16], grp[16], pl = -1, pw = -1;
    int n = plan_order(x, p, ord, grp);
    for (int k = 0; k < n; k++) {
        if (!strcmp(p->items[ord[k]].name, "lordos")) pl = k;
        if (!strcmp(p->items[ord[k]].name, "lordos-web")) pw = k;
    }
    CHECK(n == 2 && pl >= 0 && pw >= 0 && grp[pl] == grp[pw], "web: %s: one dpkg run (%d)", what, n);
    CHECK(pw >= 0 && pw < pl, "web: %s: lordos-web is unpacked before lordos (%d %d)", what, pw, pl);
}

static void test_lordos_web(const char *dir) {
    char sp[700];
    snprintf(sp, sizeof sp, "%s/webstatus", dir);
    write_text(sp, WEB_STATUS);
    Status st = { 0 };
    CHECK(!status_load(&st, sp, "amd64") && st.n == 3, "web: status");
    Idx x = web_index(dir, "webidx", WEB_REPO);
    Plan p;
    PlanOpts o = { 0 };
    const char *lo[] = { "lordos" };
    plan_make(&x, &st, lo, 1, NULL, 0, &o, &p);
    CHECK(p.ok && p.n == 2 && has(&p, PA_UPGRADE, "lordos") && has(&p, PA_UPGRADE, "lordos-web") &&
          !strcmp(item_ver(&p, "lordos-web"), "0.8.8.9~test2"), "web: updating lordos alone brings lordos-web: %d %s", p.n, p.err);
    web_check_order(&x, &p, "lordos alone");
    plan_free(&p);
    o = (PlanOpts){ .upgrade_all = 1 };
    plan_make(&x, &st, NULL, 0, NULL, 0, &o, &p);
    CHECK(p.ok && p.n == 2 && has(&p, PA_UPGRADE, "lordos") && has(&p, PA_UPGRADE, "lordos-web"), "web: update all: %d %s", p.n, p.err);
    web_check_order(&x, &p, "update all");
    plan_free(&p);
    const char *wo[] = { "lordos-web" };
    o = (PlanOpts){ 0 };
    plan_make(&x, &st, wo, 1, NULL, 0, &o, &p);
    CHECK(p.ok && p.n == 2 && has(&p, PA_UPGRADE, "lordos"), "web: updating lordos-web alone brings lordos: %d %s", p.n, p.err);
    web_check_order(&x, &p, "lordos-web alone");
    plan_free(&p);
    idx_close(&x);
    /* no newer lordos-web published: the plan stops and asks (never a half-configured lordos-web) */
    x = web_index(dir, "webidx2", WEB_REPO_NOWEB);
    plan_make(&x, &st, lo, 1, NULL, 0, &o, &p);
    CHECK(!p.ok && has(&p, PA_REMOVE, "lordos-web"), "web: no newer lordos-web: asks to remove it: %s", p.err);
    plan_free(&p);
    o = (PlanOpts){ .upgrade_all = 1 };
    plan_make(&x, &st, NULL, 0, NULL, 0, &o, &p);
    CHECK(p.ok && !has(&p, PA_UPGRADE, "lordos-web") && !has(&p, PA_REMOVE, "lordos-web") &&
          (!has(&p, PA_UPGRADE, "lordos") || p.nheld), "web: update all holds lordos back: %d held %d %s", p.n, p.nheld, p.err);
    plan_free(&p);
    idx_close(&x);
    status_free(&st);
}

/* scheme: the pins name a server, not how it is reached, so moving the sources to https:// changes nothing (#637) */
static void test_pins(const char *dir, const char *scheme) {
    char root[600], path[700], du[64], ru[64];
    snprintf(root, sizeof root, "%s/pins-%s", dir, scheme);
    snprintf(du, sizeof du, "%s://deb.debian.org/debian", scheme);
    snprintf(ru, sizeof ru, "%s://archive.raspberrypi.com/debian", scheme);
    snprintf(path, sizeof path, "%s/etc", root); mkdir(root, 0755); mkdir(path, 0755);
    snprintf(path, sizeof path, "%s/etc/apt", root); mkdir(path, 0755);
    snprintf(path, sizeof path, "%s/etc/apt/preferences.d", root); mkdir(path, 0755);
    pin_root = root;
    IdxBuilder *b = idxb_new();
    int deb = idxb_source(b, du, "stable", "main", "trixie", "Debian", "Debian", 0, 0, 500);
    int rpi = idxb_source(b, ru, "trixie", "main", "trixie", "Raspberry Pi Foundation", "Raspberry Pi Foundation", 0, 0, 500);
    int lord = idxb_source(b, "https://lordos.org/apt", "stable", "rpi", "lordos", "LordOS", "LordOS", 0, 0, 500);
    idxb_packages(b, deb, PI_DEBIAN, strlen(PI_DEBIAN), "arm64");
    idxb_packages(b, rpi, PI_RPI, strlen(PI_RPI), "arm64");
    idxb_packages(b, lord, PI_LORDOS, strlen(PI_LORDOS), "arm64");
    char idir[700], err[200];
    snprintf(idir, sizeof idir, "%s/pinidx-%s", dir, scheme);
    mkdir(idir, 0755);
    CHECK(!idxb_write(b, idir, "arm64", err, sizeof err), "write pinned index: %s", err);
    idxb_free(b);
    Idx x;
    CHECK(!idx_open(&x, idir) && !x.prio, "no preferences: source priorities only");
    CHECK(!strcmp(cand_ver(&x, "chromium", NULL), "1:141.0-1+rpt1"), "without pins the newest wins (the old bug): %s", cand_ver(&x, "chromium", NULL));
    idx_close(&x);

    snprintf(path, sizeof path, "%s/etc/apt/preferences.d/raspberrypi", root); write_text(path, PI_PREFS);
    snprintf(path, sizeof path, "%s/etc/apt/preferences.d/lordos-kernel", root); write_text(path, PI_KERNEL);
    snprintf(path, sizeof path, "%s/etc/apt/preferences.d/ignored.list", root); write_text(path, "Package: *\nPin: version *\nPin-Priority: -1\n");
    CHECK(!idx_open(&x, idir) && x.prio, "preferences read");
    CHECK(!strcmp(cand_ver(&x, "chromium", NULL), "140.0-1~deb13u1"), "chromium from Debian: %s", cand_ver(&x, "chromium", NULL));
    CHECK(!strcmp(cand_ver(&x, "bluez", NULL), "5.82-1"), "bluez from Debian: %s", cand_ver(&x, "bluez", NULL));
    CHECK(!strcmp(cand_ver(&x, "rpi-eeprom", NULL), "28.4-1"), "rpi-eeprom pinned 990 to Raspberry Pi: %s", cand_ver(&x, "rpi-eeprom", NULL));
    CHECK(!strcmp(cand_ver(&x, "raspi-config", NULL), "2025"), "only in Raspberry Pi's archive (100): still installable");
    CHECK(!strcmp(cand_ver(&x, "linux-image-rpi-2712", NULL), "-"), "Raspberry Pi's kernel never (-1)");
    CHECK(!strcmp(cand_ver(&x, "mesa", NULL), "25.0-1"), "untouched package");
    /* installed versions */
    StPkg deb_chr = { .name = "chromium", .version = "140.0-1~deb13u1" };
    StPkg rpt_chr = { .name = "chromium", .version = "1:141.0-1+rpt1" };
    StPkg old_chr = { .name = "chromium", .version = "139.0-1" };
    CHECK(!strcmp(cand_ver(&x, "chromium", &deb_chr), "140.0-1~deb13u1"), "Debian's chromium installed: stays (no switch to +rpt)");
    CHECK(!strcmp(cand_ver(&x, "chromium", &rpt_chr), "1:141.0-1+rpt1"), "an installed +rpt build is not downgraded below 1000");
    CHECK(!strcmp(cand_ver(&x, "chromium", &old_chr), "140.0-1~deb13u1"), "an older chromium upgrades to Debian's");
    StPkg rpt_cfg = { .name = "raspi-config", .version = "2024" };
    CHECK(!strcmp(cand_ver(&x, "raspi-config", &rpt_cfg), "2025"), "same priority (100): the newer one upgrades");
    /* a change in preferences.d is noticed without a new index */
    snprintf(path, sizeof path, "%s/etc/apt/preferences.d/zz-rpt.pref", root);
    write_text(path, "Package: chromium\nPin: release o=Raspberry Pi Foundation\nPin-Priority: 1001\n\nbroken stanza\n\nPackage: bluez\nPin: release v=1\nPin-Priority: 2000\n");
    struct timespec ts = { 0, 20000000 };
    nanosleep(&ts, NULL);
    CHECK(idx_refresh(&x, idir) == 1, "preferences changed: priorities recomputed");
    CHECK(!strcmp(cand_ver(&x, "chromium", &deb_chr), "1:141.0-1+rpt1"), "chromium pinned 1001 to Raspberry Pi: %s", cand_ver(&x, "chromium", &deb_chr));
    StPkg new_chr = { .name = "chromium", .version = "1:150" };
    CHECK(!strcmp(cand_ver(&x, "chromium", &new_chr), "1:141.0-1+rpt1"), "priority 1000 or more downgrades, as in apt");
    CHECK(!strcmp(cand_ver(&x, "bluez", NULL), "5.82-1"), "release v= is not checked: never matches");
    idx_close(&x);
    /* the first specific pin naming a package decides; later ones for it are ignored */
    snprintf(path, sizeof path, "%s/etc/apt/preferences.d/0-first", root);
    write_text(path, "Package: /^chrom/\nPin: origin deb.debian.org\nPin-Priority: 600\n");
    CHECK(!idx_open(&x, idir), "reopened");
    CHECK(!strcmp(cand_ver(&x, "chromium", &deb_chr), "140.0-1~deb13u1"), "a /regex/ pin read first wins over zz-rpt.pref: %s", cand_ver(&x, "chromium", &deb_chr));
    CHECK(!strcmp(cand_ver(&x, "chromium", &new_chr), "-"), "nothing newer than the installed one: no candidate");
    idx_close(&x);
    pin_root = dir;                     /* the other tests: no preferences */
}

/* When no source can be verified, is the clock why? (src/pkg/clock.h, #637) */
static void test_clock(void) {
    const char *tls = "pkg.http.tlsFailed host=deb.debian.org";
    int64_t built = 1798000000;
    CHECK(clock_doubt(tls, built - 86400, built, 0), "clock before this LordOS was built: the clock");
    CHECK(clock_doubt(tls, built - 86400, built, 1), "even if it says it was set from the network");
    CHECK(clock_doubt(tls, built + 86400, built, 0), "a certificate refused with a clock nobody checked: maybe the clock");
    CHECK(!clock_doubt(tls, built + 86400, built, 1), "a certificate refused with the clock set from the network: not the clock (a sign-in page, an interception)");
    CHECK(clock_doubt("pkg.release.future", built + 1, built, 1), "a signed list from the future: the clock, over plain HTTP too");
    CHECK(clock_doubt("pkg.pgp.futureSignature key=AA", built + 1, built, 1), "a signature from the future: the clock");
    CHECK(!clock_doubt("pkg.http.connectFailed host=deb.debian.org", built - 86400, built, 0), "no network: never the clock");
    CHECK(!clock_doubt("pkg.release.expired", built + 1, built, 0), "an expired list can be an attack: never called the clock");
    CHECK(!clock_doubt("", built - 1, built, 0), "no reason: no");
    (void)clock_synced();
}

static int cmd_plan(int argc, char **argv) {
    Idx x;
    Status st = { 0 };
    if (idx_open(&x, argv[2]) || status_load(&st, argv[3], "amd64")) { fprintf(stderr, "could not open\n"); return 1; }
    const char *ins[64], *rem[64];
    int ni = 0, nr = 0;
    PlanOpts o = { 0 };
    for (int i = 4; i < argc && ni < 64 && nr < 64; i++) {
        if (!strncmp(argv[i], "-r", 2)) rem[nr++] = argv[i] + 2;
        else if (!strcmp(argv[i], "--up")) o.upgrade_all = 1;
        else if (!strcmp(argv[i], "--rec")) o.recommends = 1;
        else if (!strcmp(argv[i], "--yes")) o.allow_remove = o.cascade = 1;
        else ins[ni++] = argv[i];
    }
    Plan p;
    plan_make(&x, &st, ins, ni, rem, nr, &o, &p);
    printf("ok=%d %s · download %llu bytes · %lld KB\n", p.ok, p.err, (unsigned long long)p.download, (long long)p.isize_delta);
    for (int i = 0; i < p.n; i++)
        printf("  %-7s %s %s%s%s (%s)\n", p.items[i].action == PA_INSTALL ? "install" : p.items[i].action == PA_UPGRADE ? "upgrade" : "remove",
               p.items[i].name, p.items[i].old_version ? p.items[i].old_version : "", p.items[i].old_version ? " -> " : "", p.items[i].version, p.items[i].reason);
    plan_free(&p);
    return 0;
}

/* The search (pkg/match.c, #37): words in any order, case and accents ignored, joined or apart,
 * every word first, then some of them */
/* order WORKDIR PACKAGES STATUS [--up | name...]: the plan's dpkg runs, one line per run with the Filename of each
 * package in the order apply_plan passes them (tests/pkg_breaks_dpkg_test.sh feeds them to a throwaway dpkg). */
static int cmd_order(int argc, char **argv) {
    static char repo[1 << 16];
    char err[200];
    FILE *f = fopen(argv[3], "r");
    size_t len = f ? fread(repo, 1, sizeof repo - 1, f) : 0;
    if (f) fclose(f);
    if (!len) { fprintf(stderr, "no Packages\n"); return 1; }
    IdxBuilder *b = idxb_new();
    int s = idxb_source(b, "file:///", "test", "main", "test", "T", "T", 0, 0, 500);
    idxb_packages(b, s, repo, len, "amd64");
    if (idxb_write(b, argv[2], "amd64", err, sizeof err)) { fprintf(stderr, "index: %s\n", err); return 1; }
    idxb_free(b);
    Idx x;
    Status st = { 0 };
    if (idx_open(&x, argv[2]) || status_load(&st, argv[4], "amd64")) { fprintf(stderr, "could not open\n"); return 1; }
    const char *ins[64];
    int ni = 0;
    PlanOpts o = { 0 };
    for (int i = 5; i < argc && ni < 64; i++) {
        if (!strcmp(argv[i], "--up")) o.upgrade_all = 1;
        else ins[ni++] = argv[i];
    }
    Plan p;
    plan_make(&x, &st, ins, ni, NULL, 0, &o, &p);
    if (!p.ok) { printf("plan: %s\n", p.err); plan_free(&p); return 1; }
    int ord[64], grp[64], n = p.n <= 64 ? plan_order(&x, &p, ord, grp) : -1;
    for (int k = 0; k < n; k++)
        printf("%s%s", k && grp[k] != grp[k - 1] ? "\n" : k ? " " : "", idx_s(&x, x.pkg[p.items[ord[k]].rec].filename));
    printf("\n");
    plan_free(&p);
    status_free(&st);
    idx_close(&x);
    return n < 0;
}

static int score_of(const char *query, const char *name, const char *app, const char *app_sum, const char *sum, int *full) {
    PkgQuery q;
    pkg_query_parse(&q, query);
    return pkg_match_score(&q, name, app, app_sum, sum, full);
}
static void test_search(void) {
    char b[64];
    pkg_fold("Ação Ñandú ÉCOLE Łódź", b, sizeof b);
    CHECK(!strcmp(b, "acao nandu ecole lodz"), "fold: [%s]", b);
    pkg_fold("Cafe\xcc\x81", b, sizeof b);
    CHECK(!strcmp(b, "cafe"), "fold drops a combining mark: [%s]", b);
    pkg_fold("日本 x", b, sizeof b);
    CHECK(!strcmp(b, "日本 x"), "fold keeps other scripts: [%s]", b);
    pkg_fold("abcdef", b, 4);
    CHECK(!strcmp(b, "abc"), "fold stops at the buffer: [%s]", b);
    pkg_compact("VS Code (OSS)", b, sizeof b);
    CHECK(!strcmp(b, "vscodeoss"), "compact: [%s]", b);
    PkgQuery q;
    pkg_query_parse(&q, "  VS   Code ");
    CHECK(q.n == 2 && !strcmp(q.w[0], "vs") && !strcmp(q.w[1], "code") && !strcmp(q.joined, "vscode"), "query words: %d [%s]", q.n, q.joined);
    pkg_query_parse(&q, "brave-browser");
    CHECK(q.n == 2 && !strcmp(q.joined, "bravebrowser"), "punctuation separates words");
    pkg_query_parse(&q, "   ");
    CHECK(q.n == 0, "an empty query has no words");
    CHECK(pkg_match_level("code", NULL, "code", 4) == 4 && pkg_match_level("codium", NULL, "cod", 3) == 3 &&
          pkg_match_level("node-vscode", NULL, "vscode", 6) == 2 && pkg_match_level("libvscode", NULL, "vscode", 6) == 1 &&
          pkg_match_level("libvs", NULL, "vs", 2) == 0 && pkg_match_level("vs code", "vscode", "vscode", 6) == 1,
          "match levels");

    int full = 0, s;
    s = score_of("", "code", NULL, NULL, "x", &full);
    CHECK(s == 0, "an empty query matches nothing");
    /* the words joined: "vs code" finds the vscode packages, ahead of a package with both words apart */
    int a = score_of("vs code", "node-vscode-jsonrpc", NULL, NULL, "Node.js module", &full);
    CHECK(a > 0 && full, "vs code finds node-vscode-jsonrpc (%d)", a);
    int r = score_of("vs code", "librust-vsock-dev", NULL, NULL, "Virtio socket support for Rust - Rust source code", &full);
    CHECK(r > 0 && full && r < a, "vsock with \"code\" in its summary ranks below (%d < %d)", r, a);
    /* the words apart in the name: "vscode" finds "VS Code" */
    s = score_of("vscode", "code-oss", "VS Code OSS", NULL, NULL, &full);
    CHECK(s > 0 && full, "vscode finds the app VS Code OSS (%d)", s);
    /* the app's whole name, words in any order, case and accents */
    int e = score_of("Visual Studio Code", "code", "Visual Studio Code", "Editor", "Code editing.", &full);
    CHECK(e > 0 && full, "the whole app name (%d)", e);
    s = score_of("code studio", "code", "Visual Studio Code", NULL, NULL, &full);
    CHECK(s > 0 && full && s < e, "words in another order, below the exact name (%d)", s);
    s = score_of("camara", "cheese", "Cámara", NULL, NULL, &full);
    CHECK(s > 0 && full, "accents ignored (%d)", s);
    s = score_of("CODIUM", "codium", NULL, NULL, "Free/Libre Open Source Software Binaries of VS Code", &full);
    int s2 = score_of("codium", "codium-insiders", NULL, NULL, "x", &full), s3 = score_of("codium", "vscodium-tools", NULL, NULL, "x", &full);
    CHECK(s > s2 && s2 > s3 && s3 > 0, "the exact package name, then its start, then inside (%d > %d > %d)", s, s2, s3);
    s = score_of("vs code", "cursor", "Cursor", "Code editor, based on VS Code", NULL, &full);
    CHECK(s > r && full, "the words together in a summary rank above them apart (%d > %d)", s, r);
    /* some words: only when one starts a word of the name, and below every full match */
    int p = score_of("vs code", "code-aster", NULL, NULL, "finite element", &full);
    CHECK(p > 0 && !full && p < r, "code-aster is a partial match, below the full ones (%d)", p);
    s = score_of("vs code", "librust-foo", NULL, NULL, "Rust source code", &full);
    CHECK(s == 0, "a word only in the summary is not enough for a partial match (%d)", s);
    s = score_of("code", "librust-foo", NULL, NULL, "Rust source code", &full);
    CHECK(s > 0 && full, "one word in the summary is a match (%d)", s);
    s = score_of("x code", "codeblocks", NULL, NULL, "IDE", &full);
    CHECK(s > 0 && !full, "partial with the other word missing (%d)", s);
    s = score_of("zz yy", "codeblocks", NULL, NULL, "IDE", &full);
    CHECK(s == 0, "no word at all");
    s = score_of("a code", "a-tool", NULL, NULL, "IDE", &full);
    CHECK(s == 0, "a one-letter word alone doesn't make a partial match (%d)", s);
}

/* ReleaseNotes (docs/UPDATES.md): the stanza of that package and version, " ." as an empty line */
static void test_notes(void) {
    const char *t = "Package: lordos\nVersion: 0.8.1\nNotes:\n ### Added\n .\n - Updates from the Store\n\n"
                    "Package: lordos\nVersion: 0.8.2~beta1\nNotes: one line\n\nPackage: other\nVersion: 0.8.1\nNotes:\n x\n";
    size_t n = 0;
    char *s = deb_notes_find(t, strlen(t), "lordos", "0.8.1", &n);
    CHECK(s && !strcmp(s, "### Added\n\n- Updates from the Store") && n == strlen(s), "notes 0.8.1: [%s]", s ? s : "(null)");
    free(s);
    s = deb_notes_find(t, strlen(t), "lordos", "0.8.2~beta1", &n);
    CHECK(s && !strcmp(s, "one line"), "notes on the field line: [%s]", s ? s : "(null)");
    free(s);
    CHECK(!deb_notes_find(t, strlen(t), "lordos", "0.8.3", &n), "no notes for another version");
    CHECK(!deb_notes_find(t, strlen(t), "lordo", "0.8.1", &n), "the package name must match whole");
    CHECK(ver_cmp("0.8.1~staging1", "0.8.0") > 0 && ver_cmp("0.8.1~staging1", "0.8.1") < 0 && ver_cmp("0.8.1~beta2", "0.8.1~beta10") < 0,
          "pre-release versions sort between releases");
}

/* Who owns a launcher's .desktop file (status.c dpkg_owner, Store → Installed's "Remove"): dpkg's
 * file lists in a fake info folder, exact path matches only, the two applications folders only,
 * cached until the folder changes. */
static void write_list(const char *info, const char *name, const char *text) {
    char p[600];
    snprintf(p, sizeof p, "%s/%s", info, name);
    FILE *f = fopen(p, "w");
    if (f) { fputs(text, f); fclose(f); }
}
static void touch_dir(const char *dir, long sec) {
    struct timespec ts[2] = { { sec, 0 }, { sec, 0 } };
    utimensat(AT_FDCWD, dir, ts, 0);
}
static void *warm_thread(void *info) { dpkg_owner_warm(info); return NULL; }
static void test_dpkg_owner(const char *dir) {
    char info[512], out[128];
    snprintf(info, sizeof info, "%s/dpkg-info", dir);
    mkdir(info, 0755);
    write_list(info, "zapzap.list", "/.\n/usr\n/usr/share\n/usr/share/applications\n/usr/share/applications/com.rtosta.zapzap.desktop\n"
                                    "/usr/share/icons/hicolor/scalable/apps/com.rtosta.zapzap.svg\n");
    write_list(info, "vlc-bin:amd64.list", "/usr/bin/vlc\n");
    write_list(info, "vlc.list", "/usr/share/applications/vlc.desktop\n/usr/share/applications/vlc-extra/x.desktop\n");
    write_list(info, "local-tool.list", "/usr/local/share/applications/local-tool.desktop");    /* no final newline */
    write_list(info, "libfoo1:amd64.list", "/usr/share/applications/foo-viewer.desktop\n");
    write_list(info, "Bad_Name.list", "/usr/share/applications/bad.desktop\n");
    write_list(info, "zapzap.md5sums", "0123 usr/share/applications/other.desktop\n");
    write_list(info, "home.list", "/home/u/.local/share/applications/mine.desktop\n");
    /* a line far longer than the reader's buffer, then a real entry on the next line */
    char *longl = malloc(20000);
    if (longl) {
        memcpy(longl, "/usr/share/applications/", 24);
        memset(longl + 24, 'x', 20000 - 24 - 64);
        snprintf(longl + 20000 - 64, 64, ".desktop\n/usr/share/applications/l.desktop\n");
        write_list(info, "longline.list", longl);
        free(longl);
    }
    write_list(info, "chromey.list", "/opt\n/opt/chromey/start\n/opt/chromey/chromey\n/bin/oldey\n/usr/share/applications/chromey.desktop");
    touch_dir(info, 1000);
    CHECK(!dpkg_owner(info, "/usr/share/applications/com.rtosta.zapzap.desktop", out, sizeof out) && !strcmp(out, "zapzap"),
          "a .deb installed from a file owns its launcher: [%s]", out);
    CHECK(!dpkg_owner(info, "/usr/share/applications/vlc.desktop", out, sizeof out) && !strcmp(out, "vlc"), "vlc: [%s]", out);
    CHECK(!dpkg_owner(info, "/usr/local/share/applications/local-tool.desktop", out, sizeof out) && !strcmp(out, "local-tool"),
          "/usr/local and a last line without a newline: [%s]", out);
    CHECK(!dpkg_owner(info, "/usr/share/applications/foo-viewer.desktop", out, sizeof out) && !strcmp(out, "libfoo1"),
          "the architecture is not part of the name: [%s]", out);
    CHECK(!dpkg_owner(info, "/usr/share/applications/l.desktop", out, sizeof out) && !strcmp(out, "longline"),
          "the line after a too-long line is read: [%s]", out);
    /* what a package brought, any file */
    CHECK(dpkg_brought(info, "chromey", "/opt/chromey/chromey") && dpkg_brought(info, "chromey", "/usr/share/applications/chromey.desktop"), "a file of the package's");
    CHECK(dpkg_brought(info, "vlc-bin", "/usr/bin/vlc"), "a list with the architecture in its name");
    CHECK(dpkg_brought(info, "chromey", "/usr/bin/oldey"), "a list from before /bin was a link");
    CHECK(!dpkg_brought(info, "vlc", "/usr/bin/vlc") && !dpkg_brought(info, "vlc-bi", "/usr/bin/vlc"), "another package's, also with a name that starts alike");
    CHECK(!dpkg_brought(info, "chromey", "/opt/chromey/chrome") && !dpkg_brought(info, "chromey", "/opt/chromey/chromey2") && !dpkg_brought(info, "chromey", ""), "an exact match only");
    CHECK(!dpkg_brought(info, "../dpkg-info/chromey", "/opt/chromey/chromey") && !dpkg_brought(info, "none", "/bin/oldey") && !dpkg_brought(NULL, "chromey", "/opt") && !dpkg_brought(info, NULL, "/opt"), "no other name, no nothing");
    CHECK(dpkg_owner(info, "/usr/share/applications/vlc", out, sizeof out), "an exact match only (no prefix)");
    CHECK(dpkg_owner(info, "/usr/share/applications/zapzap.desktop", out, sizeof out), "a path no list holds");
    CHECK(dpkg_owner(info, "/usr/share/applications/bad.desktop", out, sizeof out), "a list with an invalid package name is skipped");
    CHECK(dpkg_owner(info, "/usr/share/applications/other.desktop", out, sizeof out), "only .list files count");
    CHECK(dpkg_owner(info, "/usr/share/applications/vlc-extra/x.desktop", out, sizeof out), "only files directly in the folder");
    CHECK(dpkg_owner(info, "/home/u/.local/share/applications/mine.desktop", out, sizeof out), "never a home folder");
    CHECK(dpkg_owner(info, "/usr/share/applications/../applications/vlc.desktop", out, sizeof out), "no ..");
    CHECK(dpkg_owner(info, "/usr/bin/vlc", out, sizeof out), "only launchers are answered");
    CHECK(dpkg_owner(info, "/usr/share/applications/com.rtosta.zapzap.desktop", out, 4), "a buffer too small");
    CHECK(dpkg_owner(info, NULL, out, sizeof out) && dpkg_owner(NULL, "/usr/share/applications/vlc.desktop", out, sizeof out), "NULLs");
    char nodir[600];
    snprintf(nodir, sizeof nodir, "%s/missing", dir);
    CHECK(dpkg_owner(nodir, "/usr/share/applications/vlc.desktop", out, sizeof out), "no info folder");
    /* cached until the folder changes: a list replaced without touching the folder keeps the old answer */
    CHECK(!dpkg_owner(info, "/usr/share/applications/vlc.desktop", out, sizeof out), "again (cached)");
    write_list(info, "vlc.list", "/usr/bin/cvlc\n");
    write_list(info, "vlc-qt.list", "/usr/share/applications/vlc.desktop\n");
    touch_dir(info, 1000);
    CHECK(!dpkg_owner(info, "/usr/share/applications/vlc.desktop", out, sizeof out) && !strcmp(out, "vlc"), "cached: [%s]", out);
    touch_dir(info, 2000);
    CHECK(!dpkg_owner(info, "/usr/share/applications/vlc.desktop", out, sizeof out) && !strcmp(out, "vlc-qt"),
          "read again after the folder changed: [%s]", out);
    snprintf(nodir, sizeof nodir, "%s/vlc-qt.list", info);
    unlink(nodir);
    touch_dir(info, 3000);
    CHECK(dpkg_owner(info, "/usr/share/applications/vlc.desktop", out, sizeof out), "removed package: no owner");
    /* (0.8.10.3) read by a worker: the next question uses its table, even while dpkg goes on writing the folder */
    write_list(info, "vlc.list", "/usr/share/applications/vlc.desktop\n");
    touch_dir(info, 4000);
    pthread_t th;
    CHECK(!dpkg_owner_ready(info) && !dpkg_owner_ready(NULL) && !dpkg_owner_ready("/nonexistent-dir"), "the folder changed: an answer would have to read it");
    CHECK(!pthread_create(&th, NULL, warm_thread, info) && !pthread_join(th, NULL), "the worker");
    touch_dir(info, 5000);
    CHECK(dpkg_owner_ready(info), "the worker's table answers at once, though dpkg goes on");
    write_list(info, "vlc.list", "/usr/bin/cvlc\n");
    CHECK(!dpkg_owner(info, "/usr/share/applications/vlc.desktop", out, sizeof out) && !strcmp(out, "vlc"), "the worker's table: [%s]", out);
    CHECK(dpkg_owner_warm(NULL) == -1 && dpkg_owner_warm("/nonexistent-dir") == -1, "nothing to read: said");
    CHECK(dpkg_owner_ready(info), "and the table there was stays");
}

/* (0.8.10.3) an update that was cut short: dpkg's journal, or packages it left between two states */
/* the kernels aren't orphans like any other: the one in use, and the two newest (the way back when the newest one, or a
 * driver on it, doesn't work), stay; older ones go */
static void test_kernel_orphans(const char *dir) {
    static const char *const v[] = { "6.12.99", "6.12.100", "6.12.121", "6.12.122" };
    char st_text[8192] = "", names[13][80], sp[600];
    const char *autos[13];
    int na = 0;
    size_t k = 0;
    for (int i = 0; i < 4; i++) {
        k += (size_t)snprintf(st_text + k, sizeof st_text - k,
            "Package: linux-image-%s+deb13-amd64\nStatus: install ok installed\nVersion: %s-1\nArchitecture: amd64\nSource: linux-signed-amd64 (%s+1)\nDescription: k\n\n"
            "Package: linux-headers-%s+deb13-amd64\nStatus: install ok installed\nVersion: %s-1\nArchitecture: amd64\nDepends: linux-kbuild-%s+deb13\nDescription: k\n\n"
            "Package: linux-kbuild-%s+deb13\nStatus: install ok installed\nVersion: %s-1\nArchitecture: amd64\nDescription: k\n\n", v[i], v[i], v[i], v[i], v[i], v[i], v[i], v[i]);
        snprintf(names[na], 80, "linux-image-%s+deb13-amd64", v[i]); na++;
        snprintf(names[na], 80, "linux-headers-%s+deb13-amd64", v[i]); na++;
        snprintf(names[na], 80, "linux-kbuild-%s+deb13", v[i]); na++;
    }
    snprintf(names[na++], 80, "linux-image-extra-tool");       /* not a kernel */
    snprintf(st_text + k, sizeof st_text - k, "Package: linux-image-extra-tool\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nDescription: t\n\n"
             "Package: linux-headers-amd64\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nDepends: linux-headers-6.12.122+deb13-amd64\nDescription: t\n\n");
    for (int i = 0; i < na; i++) autos[i] = names[i];
    char err[200];
    IdxBuilder *b = idxb_new();
    idxb_source(b, "http://x", "test", "main", "test", "T", "T", 0, 0, 500);
    CHECK(!idxb_write(b, dir, "amd64", err, sizeof err), "kernels: index: %s", err);
    idxb_free(b);
    snprintf(sp, sizeof sp, "%s/status", dir);
    write_text(sp, st_text);
    Idx x;
    Status st = { 0 };
    CHECK(!idx_open(&x, dir) && !status_load(&st, sp, "amd64") && st.n == na + 1, "kernels: %d installed", st.n);
    PlanOpts o = { .orphans = 1, .autos = autos, .nautos = na, .running = "6.12.100+deb13-amd64", .boot_mb = 5000 };
    Plan p;
    plan_make(&x, &st, NULL, 0, NULL, 0, &o, &p);
    CHECK(p.ok && p.n == 4 && has(&p, PA_REMOVE, "linux-image-6.12.99+deb13-amd64") && has(&p, PA_REMOVE, "linux-headers-6.12.99+deb13-amd64") &&
          has(&p, PA_REMOVE, "linux-kbuild-6.12.99+deb13") && has(&p, PA_REMOVE, "linux-image-extra-tool"),
          "orphans: the oldest kernel only; not the one in use nor the two newest (%d %s)", p.n, p.err);
    plan_free(&p);
    const char *rm[] = { "linux-image-6.12.121+deb13-amd64" };       /* asked for by name: it goes */
    plan_make(&x, &st, NULL, 0, rm, 1, &o, &p);
    CHECK(p.ok && has(&p, PA_REMOVE, "linux-image-6.12.121+deb13-amd64") && !has(&p, PA_REMOVE, "linux-image-6.12.100+deb13-amd64"), "a kernel removed by hand: %s", p.err);
    plan_free(&p);
    const char *hm[] = { "linux-headers-amd64" };           /* the headers aren't wanted any more: they go, and the kernels stay */
    plan_make(&x, &st, NULL, 0, hm, 1, &o, &p);
    int hdrs = 0, kbuild = 0, images = 0;
    for (int i = 0; i < p.n; i++) {
        hdrs += !strncmp(p.items[i].name, "linux-headers-6", 15);
        kbuild += !strncmp(p.items[i].name, "linux-kbuild-6", 14);
        images += !strncmp(p.items[i].name, "linux-image-6", 13);
    }
    CHECK(p.ok && hdrs == 4 && kbuild == 4 && images == 1, "without linux-headers-amd64 the kernels' headers go, with what only they need: %d %d %d", hdrs, kbuild, images);
    plan_free(&p);
    status_free(&st);
    idx_close(&x);
}

/* versions are what counts, with every flavour of theirs: a second flavour, or the debugging symbols, don't take the place of
 * the previous version */
static void test_kernel_flavours(const char *dir) {
    static const char *const v[] = { "6.12.100+deb13-amd64", "6.12.121+deb13-amd64", "6.12.121+deb13-rt-amd64", "6.12.122+deb13-amd64", "6.12.122+deb13-cloud-amd64",
                                     "6.12.122+deb13-rt-amd64-unsigned", "6.12.122+deb13-amd64-dbg", "6.1.0-28-amd64" };
    enum { NV = sizeof v / sizeof *v };
    char text[8192] = "", names[NV][80], sp[600], err[200];
    const char *autos[NV];
    size_t k = 0;
    for (int i = 0; i < NV; i++) {
        snprintf(names[i], sizeof names[i], "linux-image-%s", v[i]);
        autos[i] = names[i];
        k += (size_t)snprintf(text + k, sizeof text - k, "Package: %s\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nDescription: k\n\n", names[i]);
    }
    IdxBuilder *b = idxb_new();
    idxb_source(b, "http://x", "test", "main", "test", "T", "T", 0, 0, 500);
    CHECK(!idxb_write(b, dir, "amd64", err, sizeof err), "flavours: index: %s", err);
    idxb_free(b);
    snprintf(sp, sizeof sp, "%s/status", dir);
    write_text(sp, text);
    Idx x;
    Status st = { 0 };
    CHECK(!idx_open(&x, dir) && !status_load(&st, sp, "amd64") && st.n == NV, "flavours: %d installed", st.n);
    static const struct { const char *running; long mb; const char *gone; } c[] = {
        { "6.12.122+deb13-amd64", 5000, "10000011" },
        { "6.12.100+deb13-amd64", 5000, "00000011" },
        { "6.1.0-28-amd64", 5000, "10000010" },
        { "6.12.122+deb13-amd64", 390, "10000011" },            /* three more fit in /boot */
        { "6.12.122+deb13-amd64", 389, "11100011" },            /* they don't: the previous version goes */
        { "6.12.121+deb13-rt-amd64", 100, "11000011" },         /* never the one in use */
    };
    for (size_t t = 0; t < sizeof c / sizeof *c; t++) {
        PlanOpts o = { .orphans = 1, .autos = autos, .nautos = NV, .running = c[t].running, .boot_mb = c[t].mb, .root = dir };
        Plan p;
        char gone[NV + 1] = "";
        plan_make(&x, &st, NULL, 0, NULL, 0, &o, &p);
        for (int i = 0; i < NV; i++) strcat(gone, has(&p, PA_REMOVE, names[i]) ? "1" : "0");
        CHECK(p.ok && !strcmp(gone, c[t].gone), "flavours, running %s, %ld MB: %s, not %s", c[t].running, c[t].mb, gone, c[t].gone);
        plan_free(&p);
    }
    status_free(&st);
    idx_close(&x);
}

/* a kernel that has a driver the one in use doesn't have is where the desktop sends the person: it stays. And /boot's room
 * counts what the same cleanup is about to free */
static void put_size(const char *p, long mb) {
    char d[2000];
    snprintf(d, sizeof d, "mkdir -p \"$(dirname '%s')\" && truncate -s %ldM '%s'", p, mb, p);
    if (system(d)) {}
}
static void test_kernel_drivers(const char *dir) {
    static const char *const v[] = { "6.12.100+deb13-amd64", "6.12.110+deb13-amd64", "6.12.121+deb13-amd64", "6.12.122+deb13-amd64" };
    char text[4096] = "", names[5][80], sp[600], err[200], root[600], f[800];
    const char *autos[5];
    size_t k = 0;
    for (int i = 0; i < 5; i++) {
        snprintf(names[i], sizeof names[i], i < 4 ? "linux-image-%s" : "linux-image-%s-unsigned", i < 4 ? v[i] : "6.12.90+deb13-amd64");
        autos[i] = names[i];
        k += (size_t)snprintf(text + k, sizeof text - k, "Package: %s\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nDescription: k\n\n", names[i]);
    }
    IdxBuilder *b = idxb_new();
    idxb_source(b, "http://x", "test", "main", "test", "T", "T", 0, 0, 500);
    CHECK(!idxb_write(b, dir, "amd64", err, sizeof err), "drivers: index: %s", err);
    idxb_free(b);
    snprintf(sp, sizeof sp, "%s/status", dir);
    write_text(sp, text);
    Idx x;
    Status st = { 0 };
    CHECK(!idx_open(&x, dir) && !status_load(&st, sp, "amd64") && st.n == 5, "drivers: %d installed", st.n);
    static const struct { const char *running, *mods[3]; long mb; const char *gone, *what; } c[] = {
        { "6.12.122+deb13-amd64", { "6.12.110+deb13-amd64/updates/dkms/wl.ko.xz" }, 5000, "10001", "the only one with the Wi-Fi driver" },
        { "6.12.122+deb13-amd64", { "6.12.100+deb13-amd64/updates/dkms/wl.ko", "6.12.110+deb13-amd64/updates/dkms/wl.ko.zst" }, 5000, "10001", "the newest of those with it" },
        { "6.12.122+deb13-amd64", { "6.12.110+deb13-amd64/updates/dkms/wl.ko.xz", "6.12.122+deb13-amd64/updates/dkms/wl.ko.xz" }, 5000, "11001", "the one in use has it too" },
        { "6.12.100+deb13-amd64", { "6.12.100+deb13-amd64/updates/dkms/wl.ko.xz", "6.12.110+deb13-amd64/updates/dkms/wl.ko.xz" }, 5000, "01001", "the one in use has it: a newer one with it isn't needed" },
        { "6.12.122+deb13-amd64", { "6.12.100+deb13-amd64/updates/dkms/v4l2loopback.ko.xz", "6.12.110+deb13-amd64/updates/dkms/apfs.ko.xz" }, 5000, "00001", "each driver has its own" },
        { "6.12.122+deb13-amd64", { "6.12.110+deb13-amd64/updates/dkms/other.ko.xz" }, 5000, "11001", "another driver isn't LordOS's to follow" },
        { "6.12.122+deb13-amd64", { "6.12.110+deb13-amd64/updates/dkms/wl.ko.xz" }, 10, "10001", "also when /boot is short" },
        { "6.12.90+deb13-amd64", { NULL }, 5000, "11000", "the one in use, not signed" },
        /* in /boot, 115 MB each: the next version needs 130 */
        { "6.12.122+deb13-amd64", { NULL }, 120, "11001", "removing the oldest ones makes room: the previous one stays" },
        { "6.12.110+deb13-amd64", { NULL }, 20, "10001", "with 230 MB from two" },
        { "6.12.100+deb13-amd64", { "6.12.110+deb13-amd64/updates/dkms/wl.ko.xz", "6.12.90+deb13-amd64/updates/dkms/v4l2loopback.ko.xz" }, 120, "00100", "nothing else goes, so there is no room for it" },
    };
    for (size_t t = 0; t < sizeof c / sizeof *c; t++) {
        snprintf(root, sizeof root, "%s/root%zu", dir, t);
        for (int i = 0; i < 5; i++) { snprintf(f, sizeof f, "%s/boot/vmlinuz-%s", root, i < 4 ? v[i] : "6.12.90+deb13-amd64"); put_size(f, 15); snprintf(f, sizeof f, "%s/boot/initrd.img-%s", root, i < 4 ? v[i] : "6.12.90+deb13-amd64"); put_size(f, 100); }
        for (int i = 0; i < 3 && c[t].mods[i]; i++) { snprintf(f, sizeof f, "%s/lib/modules/%s", root, c[t].mods[i]); put_size(f, 1); }
        PlanOpts o = { .orphans = 1, .autos = autos, .nautos = 5, .running = c[t].running, .boot_mb = c[t].mb, .root = root };
        Plan p;
        char gone[6] = "";
        plan_make(&x, &st, NULL, 0, NULL, 0, &o, &p);
        for (int i = 0; i < 5; i++) strcat(gone, has(&p, PA_REMOVE, names[i]) ? "1" : "0");
        CHECK(p.ok && !strcmp(gone, c[t].gone), "%s: %s, not %s", c[t].what, gone, c[t].gone);
        plan_free(&p);
    }
    status_free(&st);
    idx_close(&x);
}

static void test_unfinished(const char *dir) {
    char a[512], p[700], half[4][129];
    int nh = -1;
    snprintf(a, sizeof a, "%s/dpkgadm", dir);
    mkdir(a, 0755);
    CHECK(!dpkg_unfinished(a, half, 4, &nh) && nh == 0, "nothing there");
    write_list(a, "status", "Package: a\nStatus: install ok installed\nVersion: 1\n\nPackage: b\nStatus: deinstall ok config-files\n\n");
    CHECK(!dpkg_unfinished(a, half, 4, &nh) && nh == 0, "installed and config-files are whole");
    snprintf(p, sizeof p, "%s/updates", a);
    mkdir(p, 0755);
    CHECK(!dpkg_unfinished(a, NULL, 0, NULL), "an empty journal");
    write_list(p, "0001", "Package: a\n");
    CHECK(dpkg_unfinished(a, NULL, 0, NULL), "a journal: cut short");
    snprintf(p, sizeof p, "%s/updates/0001", a);
    unlink(p);
    static const char *const st[] = { "unpacked", "half-configured", "triggers-awaited", "triggers-pending" };
    for (int i = 0; i < 4; i++) {
        snprintf(p, sizeof p, "Package: a\nStatus: install ok %s\nVersion: 1\n\n", st[i]);
        write_list(a, "status", p);
        CHECK(dpkg_unfinished(a, half, 4, &nh) == (i < 2 ? 2 : 1) && nh == 0, "%s", st[i]);
    }
    write_list(a, "status", "Package: aa\nStatus: install reinstreq half-installed\n\nPackage: bb\nStatus: deinstall ok half-installed\n\n"
                            "Package: ../x\nStatus: install ok half-installed\n\nPackage: cc\nStatus: install reinstreq half-configured\n");
    CHECK(dpkg_unfinished(a, half, 4, &nh) && nh == 2 && !strcmp(half[0], "aa") && !strcmp(half[1], "cc"), "half installed: %d", nh);
    CHECK(dpkg_unfinished(a, half, 1, &nh) && nh == 1, "no more than asked");
    CHECK(!dpkg_running(a), "no lock file");
    snprintf(p, sizeof p, "%s/lock-frontend", a);
    int fd = open(p, O_RDWR | O_CREAT, 0600);
    CHECK(fd >= 0 && !dpkg_running(a), "nobody holds it");
    struct flock fl = { .l_type = F_WRLCK, .l_whence = SEEK_SET };
    CHECK(!fcntl(fd, F_SETLK, &fl) && dpkg_running(a), "held");
    close(fd);
    CHECK(!dpkg_running(a), "let go");
}

/* (0.8.10.3) which progress lines the helper sends (progline.h) */
static void test_progline(void) {
    ProgLine p = { 0 };
    int sent = 0;
    for (int i = 0; i < 1000; i++) sent += progline_due(&p, "index", (uint64_t)i, 1000, 5000 + i);
    CHECK(sent == 5, "1000 steps in a second: %d lines", sent);
    CHECK(progline_due(&p, "index", 1000, 1000, 6000), "the end always goes");
    CHECK(progline_due(&p, "unpack", 1, 9, 6001) && !progline_due(&p, "unpack", 2, 9, 6002), "a new phase at once, its next step not");
    CHECK(progline_due(&p, "unpack", 3, 9, 100), "a clock that went back never silences it");
}

/* (0.8.8.9) i386 multiarch (docs/PACKAGES.md, "Multiarch"): the i386 lists as their own "name:i386"
 * packages, dpkg's status by (name, architecture), the Multi-Arch rules of the resolver, the
 * "Multi-Arch: same" pairs kept at one version, and the order dpkg gets them in. Valve's
 * steam-libs-i386 (an i386 package, "Multi-Arch: foreign") stands in for the real case. */
#define Z64 "SHA256: 0000000000000000000000000000000000000000000000000000000000000000\n"
static const char *MA_AMD64 =
    "Package: libc6\nVersion: 2.41-12\nArchitecture: amd64\nMulti-Arch: same\nPriority: optional\nFilename: pool/l/libc6_a1.deb\nSize: 10\n" Z64 "Description: c\n\n"
    "Package: libc6\nVersion: 2.41-12+deb13u1\nArchitecture: amd64\nMulti-Arch: same\nPriority: optional\nFilename: pool/l/libc6_a2.deb\nSize: 11\n" Z64 "Description: c\n\n"
    "Package: libgcc-s1\nVersion: 14\nArchitecture: amd64\nMulti-Arch: same\nDepends: libc6 (>= 2.35)\nFilename: pool/l/gcc_a.deb\nSize: 1\n" Z64 "Description: g\n\n"
    "Package: dbus-user-session\nVersion: 1\nArchitecture: amd64\nMulti-Arch: foreign\nProvides: default-dbus-session-bus, dbus-session-bus\nFilename: pool/d/dus.deb\nSize: 1\n" Z64 "Description: d\n\n"
    "Package: steam-launcher\nVersion: 1:1.0.0.87\nArchitecture: amd64\nMulti-Arch: foreign\nDepends: libc6 (>= 2.15)\nRecommends: steam-libs-i386\nFilename: pool/s/sl.deb\nSize: 5\n" Z64 "Description: s\n\n"
    "Package: python3\nVersion: 3.13\nArchitecture: amd64\nMulti-Arch: allowed\nDepends: libc6\nFilename: pool/p/py_a.deb\nSize: 1\n" Z64 "Description: p\n\n"
    "Package: tool-any\nVersion: 1\nArchitecture: amd64\nDepends: python3:any (>= 3)\nFilename: pool/t/ta.deb\nSize: 1\n" Z64 "Description: t\n\n"
    "Package: tool-plain\nVersion: 1\nArchitecture: amd64\nDepends: python3\nFilename: pool/t/tp.deb\nSize: 1\n" Z64 "Description: t\n\n"
    "Package: libplain\nVersion: 1\nArchitecture: amd64\nFilename: pool/l/lp_a.deb\nSize: 1\n" Z64 "Description: l\n\n"
    "Package: conf-a\nVersion: 1\nArchitecture: amd64\nConflicts: libplain\nFilename: pool/c/ca.deb\nSize: 1\n" Z64 "Description: c\n\n"
    "Package: libsplit\nVersion: 1\nArchitecture: amd64\nMulti-Arch: same\nFilename: pool/l/ls1_a.deb\nSize: 1\n" Z64 "Description: l\n\n"
    "Package: libsplit\nVersion: 2\nArchitecture: amd64\nMulti-Arch: same\nFilename: pool/l/ls2_a.deb\nSize: 1\n" Z64 "Description: l\n\n";
static const char *MA_I386 =
    "Package: libc6\nVersion: 2.41-12\nArchitecture: i386\nMulti-Arch: same\nPriority: optional\nFilename: pool/l/libc6_i1.deb\nSize: 10\n" Z64 "Description: c\n\n"
    "Package: libc6\nVersion: 2.41-12+deb13u1\nArchitecture: i386\nMulti-Arch: same\nPriority: optional\nFilename: pool/l/libc6_i2.deb\nSize: 11\n" Z64 "Description: c\n\n"
    "Package: libgcc-s1\nVersion: 14\nArchitecture: i386\nMulti-Arch: same\nDepends: libc6 (>= 2.35)\nFilename: pool/l/gcc_i.deb\nSize: 1\n" Z64 "Description: g\n\n"
    "Package: steam-libs-i386\nVersion: 1:1.0.0.87\nArchitecture: i386\nMulti-Arch: foreign\nDepends: libc6 (>= 2.15), libgcc-s1, default-dbus-session-bus | dbus-session-bus, libplain\nFilename: pool/s/sli.deb\nSize: 2\n" Z64 "Description: s\n\n"
    "Package: libplain\nVersion: 1\nArchitecture: i386\nFilename: pool/l/lp_i.deb\nSize: 1\n" Z64 "Description: l\n\n"
    "Package: python3\nVersion: 3.13\nArchitecture: i386\nMulti-Arch: allowed\nDepends: libc6\nFilename: pool/p/py_i.deb\nSize: 1\n" Z64 "Description: p\n\n"
    "Package: libsplit\nVersion: 1\nArchitecture: i386\nMulti-Arch: same\nFilename: pool/l/ls1_i.deb\nSize: 1\n" Z64 "Description: l\n\n"
    "Package: fonts-x\nVersion: 1\nArchitecture: all\nFilename: pool/f/fx.deb\nSize: 1\n" Z64 "Description: f\n\n"
    "Package: dbus-user-session\nVersion: 1\nArchitecture: i386\nMulti-Arch: foreign\nProvides: default-dbus-session-bus, dbus-session-bus\nFilename: pool/d/dus_i.deb\nSize: 1\n" Z64 "Description: d\n\n";
static const char *MA_STATUS =
    "Package: libc6\nStatus: install ok installed\nVersion: 2.41-12\nArchitecture: amd64\nMulti-Arch: same\nDescription: c\n\n"
    "Package: libc6\nStatus: install ok installed\nVersion: 2.41-12\nArchitecture: i386\nMulti-Arch: same\nDescription: c\n\n"
    "Package: libsplit\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nMulti-Arch: same\nDescription: l\n\n"
    "Package: libsplit\nStatus: install ok installed\nVersion: 1\nArchitecture: i386\nMulti-Arch: same\nDescription: l\n\n"
    "Package: dbus-user-session\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nMulti-Arch: foreign\nProvides: default-dbus-session-bus, dbus-session-bus\nDescription: d\n\n"
    "Package: python3\nStatus: install ok installed\nVersion: 3.13\nArchitecture: i386\nMulti-Arch: allowed\nDepends: libc6\nDescription: p\n\n"
    "Package: dpkg\nStatus: install ok installed\nVersion: 1.22\nArchitecture: amd64\nEssential: yes\nDescription: d\n\n";

static int item_at(const Plan *p, const char *name) {
    for (int i = 0; i < p->n; i++) if (!strcmp(p->items[i].name, name)) return i;
    return -1;
}

static void ma_status(const char *path, const char *extra) {
    FILE *f = fopen(path, "w");
    if (!f) return;
    fputs(MA_STATUS, f);
    if (extra) fputs(extra, f);
    fclose(f);
}

static void test_multiarch(const char *dir) {
    /* names and relations */
    CHECK(deb_valid_pkgarg("libc6:i386", 10) && deb_valid_pkgarg("libc6", 5) && !deb_valid_pkgarg("libc6:amd64", 11) &&
          !deb_valid_pkgarg("libc6:", 6) && !deb_valid_pkgarg(":i386", 5) && !deb_valid_pkgarg("lib/c:i386", 10), "ma: request names");
    CHECK(deb_base_len("libc6:i386", 10) == 5 && deb_base_len("libc6", 5) == 5, "ma: base length");
    {
        const char *t = "python3:any (>= 3.11), libc6:native | foo:i386", *p = t, *e = t + strlen(t);
        DebRel r[4];
        int k = deb_next_group(&p, e, r, 4);
        CHECK(k == 1 && r[0].nlen == 7 && r[0].alen == 3 && !memcmp(r[0].arch, "any", 3) && r[0].op == REL_GE && r[0].vlen == 4, "ma: python3:any (>= 3.11)");
        k = deb_next_group(&p, e, r, 4);
        CHECK(k == 2 && r[0].alen == 6 && r[1].nlen == 3 && r[1].alen == 4 && !memcmp(r[1].arch, "i386", 4), "ma: libc6:native | foo:i386");
        p = "plain (= 1)"; e = p + strlen(p);
        CHECK(deb_next_group(&p, e, r, 4) == 1 && !r[0].arch && !r[0].alen, "ma: no qualifier");
    }
    /* dpkg's architecture list */
    char af[600];
    snprintf(af, sizeof af, "%s/dpkg-arch", dir);
    pkg_dpkg_arch_file = af;
    CHECK(!pkg_arch_listed("amd64", "i386") && pkg_arch_listed("amd64", "amd64"), "ma: no list file: native only");
    write_text(af, "amd64\ni386\n");
    CHECK(pkg_arch_listed("amd64", "i386") && !pkg_arch_listed("amd64", "armhf"), "ma: i386 listed");
    write_text(af, "amd64\n");
    CHECK(!pkg_arch_listed("amd64", "i386"), "ma: i386 not listed");
    pkg_dpkg_arch_file = DPKG_ARCH_FILE;

    /* the index: i386 records as "name:i386", the i386 list's "all" ones left out */
    char md[600], sp[700];
    snprintf(md, sizeof md, "%s/ma", dir);
    mkdir(md, 0755);
    IdxBuilder *b = idxb_new();
    int s = idxb_source(b, "http://deb", "trixie", "main", "trixie", "Debian", "Debian", 0, 0, 500);
    idxb_packages(b, s, MA_AMD64, strlen(MA_AMD64), "amd64");
    idxb_packages_foreign(b, s, MA_I386, strlen(MA_I386), "i386");
    char err[200];
    CHECK(!idxb_write(b, md, "amd64", err, sizeof err), "ma: index: %s", err);
    idxb_free(b);
    Idx x;
    CHECK(!idx_open(&x, md) && x.h->npkg == 12 + 8, "ma: 12 amd64 + 8 i386 records: %u", x.map ? x.h->npkg : 0);
    long li = idx_find(&x, "libc6:i386", 10), ln = idx_find(&x, "libc6", 5);
    CHECK(li >= 0 && ln >= 0 && li != ln && !strcmp(idx_s(&x, x.pkg[li].arch), "i386") && !strcmp(idx_s(&x, x.pkg[ln].arch), "amd64") &&
          (x.pkg[li].flags & IF_MA_SAME), "ma: libc6 and libc6:i386 apart");
    CHECK(idx_find(&x, "fonts-x:i386", 12) < 0 && idx_find(&x, "fonts-x", 7) < 0, "ma: an all package in the i386 list is not taken");
    long plo, phi;
    idx_providers(&x, "dbus-session-bus", 16, &plo, &phi);
    CHECK(phi - plo == 2, "ma: provides of both architectures under the plain name: %ld", phi - plo);

    /* dpkg's status by (name, architecture) */
    snprintf(sp, sizeof sp, "%s/status", md);
    ma_status(sp, NULL);
    Status st = { 0 };
    CHECK(!status_load(&st, sp, "amd64") && st.n == 7, "ma: status %d", st.n);
    const StPkg *ci = status_find(&st, "libc6:i386", 10), *cn = status_find(&st, "libc6", 5);
    CHECK(ci && cn && ci != cn && !strcmp(ci->arch, "i386") && !ci->native && cn->native && !strcmp(ci->name, "libc6") && !strcmp(ci->key, "libc6:i386"),
          "ma: status keys");
    CHECK(!status_find(&st, "python3", 7) && status_find(&st, "python3:i386", 12), "ma: python3 only as i386");

    Plan p;
    PlanOpts o = { 0 };
    /* Steam's 32-bit libraries: their i386 dependencies, the native dbus (Multi-Arch: foreign) */
    const char *sli[] = { "steam-libs-i386:i386" };
    plan_make(&x, &st, sli, 1, NULL, 0, &o, &p);
    CHECK(p.ok && has(&p, PA_INSTALL, "steam-libs-i386:i386") && has(&p, PA_INSTALL, "libgcc-s1:i386") && has(&p, PA_INSTALL, "libplain:i386"),
          "ma: steam-libs-i386 with its i386 libraries: %s", p.err);
    CHECK(!has(&p, PA_INSTALL, "dbus-user-session:i386") && !has(&p, PA_INSTALL, "libgcc-s1") && !has(&p, PA_INSTALL, "libplain") &&
          item_at(&p, "libc6") < 0 && item_at(&p, "libc6:i386") < 0 && p.n == 3,
          "ma: nothing native, the installed amd64 dbus serves it, libc6:i386 stays (%d items)", p.n);
    {
        int ord[16], grp[16];
        int n = plan_order(&x, &p, ord, grp);
        CHECK(n == 3 && !strcmp(p.items[ord[n - 1]].name, "steam-libs-i386:i386"), "ma: order: its libraries first");
    }
    plan_free(&p);
    /* a native package recommending an i386-only, Multi-Arch: foreign one */
    const char *sl[] = { "steam-launcher" };
    o.recommends = 1;
    plan_make(&x, &st, sl, 1, NULL, 0, &o, &p);
    CHECK(p.ok && has(&p, PA_INSTALL, "steam-launcher") && has(&p, PA_INSTALL, "steam-libs-i386:i386"), "ma: Recommends steam-libs-i386 (foreign) from amd64: %s", p.err);
    plan_free(&p);
    o.recommends = 0;
    /* "python3:any": the installed i386 python3 (Multi-Arch: allowed) satisfies it */
    const char *ta[] = { "tool-any" };
    plan_make(&x, &st, ta, 1, NULL, 0, &o, &p);
    CHECK(p.ok && p.n == 1 && has(&p, PA_INSTALL, "tool-any"), "ma: python3:any by python3:i386: %s (%d)", p.err, p.n);
    plan_free(&p);
    /* a plain "python3" from amd64 needs the amd64 one, which can't sit next to python3:i386 (allowed, not same) */
    const char *tp[] = { "tool-plain" };
    plan_make(&x, &st, tp, 1, NULL, 0, &o, &p);
    CHECK(!p.ok && lerr_has(p.err, "pkg.multiarchConflict") && !has(&p, PA_INSTALL, "python3"), "ma: python3 (allowed) not installed twice: %s", p.err);
    plan_free(&p);
    /* every Multi-Arch: same pair moves together; one that can't (libsplit 2 has no i386) is held, both of it */
    o = (PlanOpts){ .upgrade_all = 1 };
    plan_make(&x, &st, NULL, 0, NULL, 0, &o, &p);
    int a = item_at(&p, "libc6"), i = item_at(&p, "libc6:i386");
    CHECK(p.ok && a >= 0 && i >= 0 && p.items[a].action == PA_UPGRADE && p.items[i].action == PA_UPGRADE &&
          !strcmp(p.items[a].version, "2.41-12+deb13u1") && !strcmp(p.items[i].version, "2.41-12+deb13u1"),
          "ma: upgrade: libc6 and libc6:i386 to the same version: %s", p.err);
    CHECK(item_at(&p, "libsplit") < 0 && item_at(&p, "libsplit:i386") < 0, "ma: upgrade: libsplit not split");
    int held = 0;
    for (int k = 0; k < p.nheld; k++) if (!strcmp(p.held[k], "libsplit")) held = 1;
    CHECK(held, "ma: upgrade: libsplit held");
    {
        int ord[16], grp[16];
        int n = plan_order(&x, &p, ord, grp), pa = -1, pi = -1;
        for (int k = 0; k < n; k++) { if (ord[k] == a) pa = k; if (ord[k] == i) pi = k; }
        CHECK(pa >= 0 && pi >= 0 && (pa - pi == 1 || pi - pa == 1) && grp[pa] == grp[pi], "ma: order: the pair side by side, one dpkg run");
    }
    plan_free(&p);
    /* asking for the amd64 one alone still moves the pair */
    const char *lc[] = { "libc6" };
    o = (PlanOpts){ 0 };
    plan_make(&x, &st, lc, 1, NULL, 0, &o, &p);
    CHECK(p.ok && has(&p, PA_UPGRADE, "libc6") && has(&p, PA_UPGRADE, "libc6:i386"), "ma: libc6 alone brings libc6:i386: %s", p.err);
    plan_free(&p);
    /* a split is refused: libsplit 2 for amd64 only */
    const char *ls[] = { "libsplit" };
    plan_make(&x, &st, ls, 1, NULL, 0, &o, &p);
    CHECK(!p.ok && lerr_has(p.err, "pkg.multiarchSplit"), "ma: libsplit 2 alone is refused: %s", p.err);
    plan_free(&p);
    /* removing the i386 libc6 takes what needs it (python3:i386), never the native one */
    const char *rc[] = { "libc6:i386" };
    o = (PlanOpts){ .cascade = 1 };
    plan_make(&x, &st, NULL, 0, rc, 1, &o, &p);
    CHECK(p.ok && has(&p, PA_REMOVE, "libc6:i386") && has(&p, PA_REMOVE, "python3:i386") && item_at(&p, "libc6") < 0 && p.n == 2,
          "ma: removing libc6:i386: %s (%d)", p.err, p.n);
    plan_free(&p);
    /* unqualified Conflicts apply to every architecture: conf-a against libplain:i386 */
    const char *both[] = { "steam-libs-i386:i386", "conf-a" };
    o = (PlanOpts){ 0 };
    plan_make(&x, &st, both, 2, NULL, 0, &o, &p);
    CHECK(!p.ok && lerr_has(p.err, "pkg.conflict"), "ma: conf-a conflicts with libplain:i386: %s", p.err);
    plan_free(&p);
    status_free(&st);

    /* libplain installed for amd64 (Multi-Arch: no): its i386 one can't be added next to it */
    ma_status(sp, "Package: libplain\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nDescription: l\n\n");
    memset(&st, 0, sizeof st);
    CHECK(!status_load(&st, sp, "amd64") && st.n == 8, "ma: status with libplain");
    plan_make(&x, &st, sli, 1, NULL, 0, &o, &p);
    CHECK(!p.ok && lerr_has(p.err, "pkg.multiarchConflict") && !has(&p, PA_INSTALL, "libplain:i386"), "ma: libplain:i386 can't join libplain (Multi-Arch: no): %s", p.err);
    plan_free(&p);
    status_free(&st);

    /* a pair already split on the system (amd64 newer): installing the i386 package's dependents picks the
     * i386 version that matches, never moves amd64 down */
    ma_status(sp, NULL);
    {
        FILE *f = fopen(sp, "w");
        fputs("Package: libc6\nStatus: install ok installed\nVersion: 2.41-12+deb13u1\nArchitecture: amd64\nMulti-Arch: same\nDescription: c\n\n"
              "Package: dbus-user-session\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nMulti-Arch: foreign\nProvides: dbus-session-bus\nDescription: d\n\n", f);
        fclose(f);
    }
    memset(&st, 0, sizeof st);
    status_load(&st, sp, "amd64");
    plan_make(&x, &st, sli, 1, NULL, 0, &o, &p);
    int c6 = item_at(&p, "libc6:i386");
    CHECK(p.ok && c6 >= 0 && !strcmp(p.items[c6].version, "2.41-12+deb13u1") && item_at(&p, "libc6") < 0,
          "ma: a new libc6:i386 at the amd64 version: %s", p.err);
    plan_free(&p);
    status_free(&st);
    idx_close(&x);

    /* i386 packages installed but no i386 lists (i386 left out of the sources): libc6 is held, never split */
    char nd2[700];
    snprintf(nd2, sizeof nd2, "%s/ma-native", dir);
    mkdir(nd2, 0755);
    b = idxb_new();
    s = idxb_source(b, "http://deb", "trixie", "main", "trixie", "Debian", "Debian", 0, 0, 500);
    idxb_packages(b, s, MA_AMD64, strlen(MA_AMD64), "amd64");
    CHECK(!idxb_write(b, nd2, "amd64", err, sizeof err), "ma: native index: %s", err);
    idxb_free(b);
    ma_status(sp, NULL);
    memset(&st, 0, sizeof st);
    CHECK(!idx_open(&x, nd2) && !status_load(&st, sp, "amd64"), "ma: native-only index");
    o = (PlanOpts){ .upgrade_all = 1 };
    plan_make(&x, &st, NULL, 0, NULL, 0, &o, &p);
    held = 0;
    for (int k = 0; k < p.nheld; k++) if (!strcmp(p.held[k], "libc6")) held = 1;
    CHECK(p.ok && item_at(&p, "libc6") < 0 && item_at(&p, "libc6:i386") < 0 && held, "ma: no i386 lists: libc6 held with its i386 pair: %s", p.err);
    plan_free(&p);
    status_free(&st);
    idx_close(&x);
}

/* (0.8.8.9) Steam's 32-bit Vulkan drivers. Valve's steam-libs-i386 only recommends mesa-vulkan-drivers and
 * libasound2-plugins, and an install takes no Recommends (docs/PACKAGES.md, "Confirmations"), so the first Store
 * builds left 32-bit games on Lavapipe. The catalog's "with" now names them (mesa-vulkan-drivers:i386 and
 * libasound2-plugins:i386 from Debian's i386 list, mesa-vulkan-drivers for amd64): they resolve in i386, and the
 * Multi-Arch: same pairs stay at one version, also when the Store adds them to a Steam installed before. */
static const char *SV_AMD64 =
    "Package: libc6\nVersion: 2.41-12\nArchitecture: amd64\nMulti-Arch: same\nFilename: pool/l/c_a.deb\nSize: 1\n" Z64 "Description: c\n\n"
    "Package: libvulkan1\nVersion: 1.4\nArchitecture: amd64\nMulti-Arch: same\nDepends: libc6\nFilename: pool/l/v_a.deb\nSize: 1\n" Z64 "Description: v\n\n"
    "Package: mesa-vulkan-drivers\nVersion: 25.0.7-2\nArchitecture: amd64\nMulti-Arch: same\nDepends: libvulkan1, libc6\nFilename: pool/m/m1_a.deb\nSize: 1\n" Z64 "Description: m\n\n"
    "Package: mesa-vulkan-drivers\nVersion: 25.0.7-2+deb13u1\nArchitecture: amd64\nMulti-Arch: same\nDepends: libvulkan1, libc6\nFilename: pool/m/m2_a.deb\nSize: 1\n" Z64 "Description: m\n\n"
    "Package: libpulse0\nVersion: 17\nArchitecture: amd64\nMulti-Arch: same\nDepends: libc6\nFilename: pool/l/p_a.deb\nSize: 1\n" Z64 "Description: p\n\n"
    "Package: libasound2-plugins\nVersion: 1.2.12-2\nArchitecture: amd64\nMulti-Arch: same\nDepends: libpulse0, libc6\nFilename: pool/l/a_a.deb\nSize: 1\n" Z64 "Description: a\n\n"
    "Package: dbus-user-session\nVersion: 1\nArchitecture: amd64\nMulti-Arch: foreign\nProvides: default-dbus-session-bus, dbus-session-bus\nFilename: pool/d/d.deb\nSize: 1\n" Z64 "Description: d\n\n";
static const char *SV_I386 =
    "Package: libc6\nVersion: 2.41-12\nArchitecture: i386\nMulti-Arch: same\nFilename: pool/l/c_i.deb\nSize: 1\n" Z64 "Description: c\n\n"
    "Package: libvulkan1\nVersion: 1.4\nArchitecture: i386\nMulti-Arch: same\nDepends: libc6\nFilename: pool/l/v_i.deb\nSize: 1\n" Z64 "Description: v\n\n"
    "Package: mesa-vulkan-drivers\nVersion: 25.0.7-2\nArchitecture: i386\nMulti-Arch: same\nDepends: libvulkan1, libc6\nFilename: pool/m/m1_i.deb\nSize: 1\n" Z64 "Description: m\n\n"
    "Package: mesa-vulkan-drivers\nVersion: 25.0.7-2+deb13u1\nArchitecture: i386\nMulti-Arch: same\nDepends: libvulkan1, libc6\nFilename: pool/m/m2_i.deb\nSize: 1\n" Z64 "Description: m\n\n"
    "Package: libpulse0\nVersion: 17\nArchitecture: i386\nMulti-Arch: same\nDepends: libc6\nFilename: pool/l/p_i.deb\nSize: 1\n" Z64 "Description: p\n\n"
    "Package: libasound2-plugins\nVersion: 1.2.12-2\nArchitecture: i386\nMulti-Arch: same\nDepends: libpulse0, libc6\nFilename: pool/l/a_i.deb\nSize: 1\n" Z64 "Description: a\n\n";
/* Valve's repository: steam-libs-i386 in its i386 list, the rest in its amd64 one */
static const char *SV_VALVE_AMD64 =
    "Package: steam-launcher\nVersion: 1:1.0.0.87\nArchitecture: amd64\nMulti-Arch: foreign\nDepends: libc6\nRecommends: steam-libs-amd64, steam-libs-i386\nFilename: pool/s/sl.deb\nSize: 1\n" Z64 "Description: s\n\n"
    "Package: steam-libs-amd64\nVersion: 1:1.0.0.87\nArchitecture: amd64\nMulti-Arch: foreign\nDepends: libc6, libvulkan1\nRecommends: libasound2-plugins, mesa-vulkan-drivers\nFilename: pool/s/sla.deb\nSize: 1\n" Z64 "Description: s\n\n";
static const char *SV_VALVE_I386 =
    "Package: steam-libs-i386\nVersion: 1:1.0.0.87\nArchitecture: i386\nMulti-Arch: foreign\nDepends: libc6, libvulkan1, default-dbus-session-bus | dbus-session-bus\nRecommends: libasound2-plugins, mesa-vulkan-drivers\nFilename: pool/s/sli.deb\nSize: 1\n" Z64 "Description: s\n\n";
/* i386 on, libc6 pair, the amd64 driver from the ISO at the older version */
static const char *SV_STATUS =
    "Package: libc6\nStatus: install ok installed\nVersion: 2.41-12\nArchitecture: amd64\nMulti-Arch: same\nDescription: c\n\n"
    "Package: libc6\nStatus: install ok installed\nVersion: 2.41-12\nArchitecture: i386\nMulti-Arch: same\nDescription: c\n\n"
    "Package: libvulkan1\nStatus: install ok installed\nVersion: 1.4\nArchitecture: amd64\nMulti-Arch: same\nDepends: libc6\nDescription: v\n\n"
    "Package: mesa-vulkan-drivers\nStatus: install ok installed\nVersion: 25.0.7-2\nArchitecture: amd64\nMulti-Arch: same\nDepends: libvulkan1, libc6\nDescription: m\n\n"
    "Package: dbus-user-session\nStatus: install ok installed\nVersion: 1\nArchitecture: amd64\nMulti-Arch: foreign\nProvides: default-dbus-session-bus, dbus-session-bus\nDescription: d\n\n";
/* what a 0.8.8.9 test build left: Steam and its two library packages, no i386 Vulkan driver */
static const char *SV_STEAM_STATUS =
    "Package: steam-launcher\nStatus: install ok installed\nVersion: 1:1.0.0.87\nArchitecture: amd64\nMulti-Arch: foreign\nDepends: libc6\nRecommends: steam-libs-amd64, steam-libs-i386\nDescription: s\n\n"
    "Package: steam-libs-amd64\nStatus: install ok installed\nVersion: 1:1.0.0.87\nArchitecture: amd64\nMulti-Arch: foreign\nDepends: libc6, libvulkan1\nRecommends: libasound2-plugins, mesa-vulkan-drivers\nDescription: s\n\n"
    "Package: steam-libs-i386\nStatus: install ok installed\nVersion: 1:1.0.0.87\nArchitecture: i386\nMulti-Arch: foreign\nDepends: libc6, libvulkan1, default-dbus-session-bus | dbus-session-bus\nRecommends: libasound2-plugins, mesa-vulkan-drivers\nDescription: s\n\n"
    "Package: libvulkan1\nStatus: install ok installed\nVersion: 1.4\nArchitecture: i386\nMulti-Arch: same\nDepends: libc6\nDescription: v\n\n";

/* the version of a package after the plan: the plan's, else the installed one, else "" */
static const char *ver_after(const Plan *p, const Status *st, const char *key) {
    int i = item_at(p, key);
    if (i >= 0) return p->items[i].version;
    const StPkg *s = status_find(st, key, strlen(key));
    return s ? s->version : "";
}

static void test_steam_vulkan(const char *dir) {
    char md[600], sp[700], err[200];
    snprintf(md, sizeof md, "%s/sv", dir);
    mkdir(md, 0755);
    IdxBuilder *b = idxb_new();
    int deb = idxb_source(b, "http://deb", "trixie", "main", "trixie", "Debian", "Debian", 0, 0, 500);
    idxb_packages(b, deb, SV_AMD64, strlen(SV_AMD64), "amd64");
    idxb_packages_foreign(b, deb, SV_I386, strlen(SV_I386), "i386");
    int valve = idxb_source(b, "https://repo.steampowered.com/steam", "stable", "steam", "stable", "Valve", "Valve", 0, 0, 500);
    idxb_packages(b, valve, SV_VALVE_AMD64, strlen(SV_VALVE_AMD64), "amd64");
    idxb_packages_foreign(b, valve, SV_VALVE_I386, strlen(SV_VALVE_I386), "i386");
    CHECK(!idxb_write(b, md, "amd64", err, sizeof err), "sv: index: %s", err);
    idxb_free(b);
    Idx x;
    CHECK(!idx_open(&x, md), "sv: open");
    snprintf(sp, sizeof sp, "%s/status", md);
    write_text(sp, SV_STATUS);
    Status st = { 0 };
    CHECK(!status_load(&st, sp, "amd64") && st.n == 5, "sv: status %d", st.n);

    Plan p;
    PlanOpts o = { 0 };
    /* the first Store builds: the three packages alone; Valve's Recommends are not taken, so no i386 driver */
    const char *old[] = { "steam-launcher", "steam-libs-amd64", "steam-libs-i386:i386" };
    plan_make(&x, &st, old, 3, NULL, 0, &o, &p);
    CHECK(p.ok && has(&p, PA_INSTALL, "steam-libs-i386:i386") && has(&p, PA_INSTALL, "libvulkan1:i386") &&
          item_at(&p, "mesa-vulkan-drivers:i386") < 0 && item_at(&p, "libasound2-plugins:i386") < 0,
          "sv: an install without Recommends leaves out the i386 Vulkan driver (the bug): %s", p.err);
    plan_free(&p);
    /* with --recommends, steam-libs-i386's Recommends resolve in its own architecture */
    const char *sli[] = { "steam-libs-i386:i386" };
    o.recommends = 1;
    plan_make(&x, &st, sli, 1, NULL, 0, &o, &p);
    CHECK(p.ok && has(&p, PA_INSTALL, "mesa-vulkan-drivers:i386") && has(&p, PA_INSTALL, "libasound2-plugins:i386") &&
          has(&p, PA_INSTALL, "libpulse0:i386") && item_at(&p, "libasound2-plugins") < 0 && item_at(&p, "libpulse0") < 0,
          "sv: Recommends of an i386 package are i386 ones: %s", p.err);
    CHECK(!strcmp(ver_after(&p, &st, "mesa-vulkan-drivers:i386"), ver_after(&p, &st, "mesa-vulkan-drivers")),
          "sv: --recommends: the mesa pair at one version (%s, %s)", ver_after(&p, &st, "mesa-vulkan-drivers:i386"), ver_after(&p, &st, "mesa-vulkan-drivers"));
    plan_free(&p);
    o.recommends = 0;
    /* the catalog's "with" now (apt/catalog.json): the drivers come without --recommends */
    const char *with[] = { "steam-launcher", "steam-libs-amd64", "steam-libs-i386:i386", "mesa-vulkan-drivers",
                           "mesa-vulkan-drivers:i386", "libasound2-plugins:i386" };
    plan_make(&x, &st, with, 6, NULL, 0, &o, &p);
    CHECK(p.ok && has(&p, PA_INSTALL, "mesa-vulkan-drivers:i386") && has(&p, PA_INSTALL, "libasound2-plugins:i386") &&
          has(&p, PA_INSTALL, "libpulse0:i386") && has(&p, PA_INSTALL, "libvulkan1:i386") && item_at(&p, "libasound2-plugins") < 0,
          "sv: Steam with its 32-bit Vulkan driver and ALSA plugins: %s", p.err);
    {
        const char *a = ver_after(&p, &st, "mesa-vulkan-drivers"), *i = ver_after(&p, &st, "mesa-vulkan-drivers:i386");
        CHECK(*a && !strcmp(a, i), "sv: mesa-vulkan-drivers and :i386 at one version (%s, %s)", a, i);
        a = ver_after(&p, &st, "libvulkan1"); i = ver_after(&p, &st, "libvulkan1:i386");
        CHECK(*a && !strcmp(a, i), "sv: libvulkan1 pair at one version (%s, %s)", a, i);
        CHECK(item_at(&p, "libc6") < 0 && item_at(&p, "libc6:i386") < 0, "sv: libc6 pair untouched");
    }
    plan_free(&p);
    status_free(&st);

    /* a Steam installed by a 0.8.8.9 test build */
    {
        FILE *f = fopen(sp, "w");
        if (f) { fputs(SV_STATUS, f); fputs(SV_STEAM_STATUS, f); fclose(f); }
    }
    memset(&st, 0, sizeof st);
    CHECK(!status_load(&st, sp, "amd64") && st.n == 9, "sv: status with Steam %d", st.n);
    /* Update All never brings them: the installed steam-libs-i386 already recommended them (as apt's full upgrade) */
    o = (PlanOpts){ .upgrade_all = 1 };
    plan_make(&x, &st, NULL, 0, NULL, 0, &o, &p);
    CHECK(p.ok && item_at(&p, "mesa-vulkan-drivers:i386") < 0 && item_at(&p, "libasound2-plugins:i386") < 0,
          "sv: Update All leaves the old Steam without the driver: %s", p.err);
    plan_free(&p);
    /* the Store's Update on the Steam page asks for the missing "with" packages: the i386 driver joins the amd64
     * one, and the pair ends at one version (the amd64 one moves up with it, never down) */
    const char *missing[] = { "mesa-vulkan-drivers:i386", "libasound2-plugins:i386" };
    o = (PlanOpts){ 0 };
    plan_make(&x, &st, missing, 2, NULL, 0, &o, &p);
    {
        const char *a = ver_after(&p, &st, "mesa-vulkan-drivers"), *i = ver_after(&p, &st, "mesa-vulkan-drivers:i386");
        CHECK(p.ok && has(&p, PA_INSTALL, "mesa-vulkan-drivers:i386") && has(&p, PA_INSTALL, "libasound2-plugins:i386") &&
              has(&p, PA_INSTALL, "libpulse0:i386") && item_at(&p, "libvulkan1:i386") < 0 && *a && !strcmp(a, i) &&
              ver_cmp(a, "25.0.7-2") >= 0, "sv: the missing parts added to an installed Steam, pair at %s/%s: %s", a, i, p.err);
    }
    plan_free(&p);
    status_free(&st);
    idx_close(&x);
}

/* #462: the Store's Disk Formats item said "lordos-disk-formats depends on exfatprogs, which cannot be installed"
 * on a fresh 0.8.10.1. exfatprogs is in Debian's main; the engine's index had been built without main after one
 * failed download, and the next update called it up to date. Entries modeled on trixie's and lordos.org's lists;
 * the status is the ISO's (ntfs-3g, dosfstools and lordos already there, exfatprogs not). */
#define DFZ "0000000000000000000000000000000000000000000000000000000000000000"
static const char *DF_LORDOS =
    "Package: lordos-disk-formats\nVersion: 0.8.10.1\nArchitecture: amd64\nMaintainer: LordOS <lord.basex@gmail.com>\n"
    "Depends: lordos, ntfs-3g, exfatprogs, dosfstools\nSuggests: apfs-dkms, linux-headers-amd64\nPriority: optional\nSection: admin\n"
    "Filename: pool/main/l/lordos-disk-formats/lordos-disk-formats_0.8.10.1_amd64.deb\nSize: 1148\nSHA256: " DFZ "\n"
    "Description: disk formats for LordOS Files and Disks\n\n"
    "Package: lordos\nVersion: 0.8.10.1\nArchitecture: amd64\nDepends: libc6 (>= 2.34)\nPriority: optional\nSection: x11\n"
    "Filename: pool/main/l/lordos/lordos_0.8.10.1_amd64.deb\nSize: 9\nSHA256: " DFZ "\nDescription: LordOS desktop\n\n";
static const char *DF_TRIXIE_MAIN =
    "Package: exfatprogs\nVersion: 1.2.9-1+deb13u1\nInstalled-Size: 348\nMaintainer: Sven Hoexter <hoexter@debian.org>\n"
    "Architecture: amd64\nDepends: libc6 (>= 2.34)\nDescription: exFAT file system utilities\nHomepage: https://github.com/exfatprogs/exfatprogs\n"
    "Section: otherosfs\nPriority: optional\nFilename: pool/main/e/exfatprogs/exfatprogs_1.2.9-1+deb13u1_amd64.deb\nSize: 71200\nSHA256: " DFZ "\n\n"
    "Package: exfat-fuse\nVersion: 1.4.0-2\nArchitecture: amd64\nDepends: libc6 (>= 2.34), libfuse3-4 (>= 3.2.3)\nProvides: fuse-exfat\n"
    "Section: otherosfs\nPriority: optional\nFilename: pool/main/f/fuse-exfat/exfat-fuse_1.4.0-2_amd64.deb\nSize: 29000\nSHA256: " DFZ "\nDescription: read and write exFAT driver for FUSE\n\n"
    "Package: ntfs-3g\nVersion: 1:2022.10.3-5+deb13u3\nArchitecture: amd64\nDepends: libc6 (>= 2.34), libgcrypt20 (>= 1.10.0), libntfs-3g89t64 (= 1:2022.10.3-5+deb13u3)\n"
    "Section: otherosfs\nPriority: optional\nFilename: pool/main/n/ntfs-3g/ntfs-3g_2022.10.3-5+deb13u3_amd64.deb\nSize: 400000\nSHA256: " DFZ "\nDescription: read/write NTFS driver for FUSE\n\n"
    "Package: dosfstools\nVersion: 4.2-1.2\nArchitecture: amd64\nDepends: libc6 (>= 2.34)\nSection: otherosfs\nPriority: optional\n"
    "Filename: pool/main/d/dosfstools/dosfstools_4.2-1.2_amd64.deb\nSize: 144000\nSHA256: " DFZ "\nDescription: utilities for making and checking MS-DOS FAT filesystems\n\n";
static const char *DF_STATUS =
    "Package: libc6\nStatus: install ok installed\nVersion: 2.41-12\nArchitecture: amd64\nDescription: c\n\n"
    "Package: lordos\nStatus: install ok installed\nVersion: 0.8.10.1\nArchitecture: amd64\nDepends: libc6 (>= 2.34)\nDescription: l\n\n"
    "Package: ntfs-3g\nStatus: install ok installed\nVersion: 1:2022.10.3-5+deb13u3\nArchitecture: amd64\nDescription: n\n\n"
    "Package: dosfstools\nStatus: install ok installed\nVersion: 4.2-1.2\nArchitecture: amd64\nDescription: d\n\n";

/* Packages whose Provides name virtual packages nothing else names: interning them in idxb_write grows the
 * string table, which used to free the Provides text being parsed (a use-after-free in the root helper that
 * crashed pkg-update on an index without main). */
static char *df_provides_repo(int n, size_t *len) {
    size_t cap = (size_t)n * 400 + 1;
    char *r = malloc(cap);
    size_t o = 0;
    for (int i = 0; r && i < n; i++)
        o += (size_t)snprintf(r + o, cap - o, "Package: prov%d\nVersion: 1\nArchitecture: amd64\n"
                              "Provides: virtual-name-only-provided-here-%06d-a, virtual-name-only-provided-here-%06d-b (= 1)\n"
                              "Filename: pool/p/prov%d.deb\nSize: 1\nSHA256: " DFZ "\nDescription: p\n\n", i, i, i, i);
    if (len) *len = o;
    return r;
}

static int df_index(const char *dir, const char *sub, int with_main, int nprov) {
    char d[600], err[200];
    snprintf(d, sizeof d, "%s/%s", dir, sub);
    mkdir(d, 0700);
    IdxBuilder *b = idxb_new();
    int lo = idxb_source(b, "https://lordos.org/apt", "stable", "main", "stable", "LordOS", "LordOS", 0, 0, 500);
    idxb_packages(b, lo, DF_LORDOS, strlen(DF_LORDOS), "amd64");
    size_t pl = 0;
    char *pr = nprov ? df_provides_repo(nprov, &pl) : NULL;
    if (pr) idxb_packages(b, lo, pr, pl, "amd64");
    free(pr);
    if (with_main) {
        int dm = idxb_source(b, "http://deb.debian.org/debian", "trixie", "main", "trixie", "Debian", "Debian", 0, 0, 500);
        idxb_packages(b, dm, DF_TRIXIE_MAIN, strlen(DF_TRIXIE_MAIN), "amd64");
    }
    int rc = idxb_write(b, d, "amd64", err, sizeof err);
    CHECK(!rc, "#462 %s index: %s", sub, err);
    idxb_free(b);
    return rc;
}

static void test_disk_formats(const char *dir) {
    char sp[600], d[600];
    snprintf(sp, sizeof sp, "%s/df-status", dir);
    write_text(sp, DF_STATUS);
    Status st = { 0 };
    CHECK(!status_load(&st, sp, "amd64") && st.n == 4, "#462 status: %d", st.n);
    const char *want[] = { "lordos-disk-formats" };
    Plan p;
    PlanOpts o = { 0 };
    Idx x;

    /* an index without Debian's main (one failed download): exactly the issue's message, and the index itself is
     * whole (many provided names interned while their Provides text is read) */
    enum { NPROV = 4000 };
    if (!df_index(dir, "df-nomain", 0, NPROV)) {
        snprintf(d, sizeof d, "%s/df-nomain", dir);
        CHECK(!idx_open(&x, d), "#462 no-main index opened");
        int bad = 0;
        for (int i = 0; i < NPROV && !bad; i += 97) {
            char nm[80], pk[16];
            snprintf(pk, sizeof pk, "prov%d", i);
            for (int k = 0; k < 2 && !bad; k++) {
                snprintf(nm, sizeof nm, "virtual-name-only-provided-here-%06d-%c", i, k ? 'b' : 'a');
                long lo, hi;
                idx_providers(&x, nm, strlen(nm), &lo, &hi);
                if (hi - lo != 1 || strcmp(idx_s(&x, x.pkg[x.prov[lo].pkg].name), pk) ||
                    strcmp(idx_s(&x, x.prov[lo].name), nm) || (k && strcmp(idx_s(&x, x.prov[lo].version), "1"))) bad = 1;
            }
        }
        CHECK(!bad, "#462 every provided name points at its package after the string table grew");
        plan_make(&x, &st, want, 1, NULL, 0, &o, &p);
        CHECK(!p.ok && strstr(p.err, "pkg.dependencyUninstallable") && strstr(p.err, "dep=exfatprogs"),
              "#462 without main: the issue's message: %s", p.err);
        plan_free(&p);
        idx_close(&x);
    }

    /* the whole index: only exfatprogs and the item itself are new; exfat-fuse is not pulled in */
    if (!df_index(dir, "df-full", 1, 0)) {
        snprintf(d, sizeof d, "%s/df-full", dir);
        CHECK(!idx_open(&x, d), "#462 full index opened");
        plan_make(&x, &st, want, 1, NULL, 0, &o, &p);
        CHECK(p.ok, "#462 with main: plan: %s", p.err);
        CHECK(p.n == 2 && has(&p, PA_INSTALL, "exfatprogs") && has(&p, PA_INSTALL, "lordos-disk-formats"),
              "#462 installs exfatprogs and lordos-disk-formats only (%d items)", p.n);
        CHECK(!strcmp(item_ver(&p, "exfatprogs"), "1.2.9-1+deb13u1"), "#462 trixie's exfatprogs");
        plan_free(&p);
        idx_close(&x);
    }
    status_free(&st);
}
#undef DFZ

/* (0.8.8.9) A vendor package that owns its own source (Valve's steam-launcher): LordOS's bootstrap files go
 * only once the package is installed with its own list naming the repository and its own keyring holding
 * the pinned key. A fixture system tree and catalog, owned by whoever runs the test. */
static void mkpath(const char *root, const char *rel) {
    char p[800];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    for (char *c = p + strlen(root) + 1; *c; c++) if (*c == '/') { *c = 0; mkdir(p, 0755); *c = '/'; }
    mkdir(p, 0755);
}
static void put(const char *root, const char *rel, const char *text) {
    char p[800];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    write_text(p, text);
}
static int exists_in(const char *root, const char *rel) {
    char p[800];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    return !access(p, F_OK);
}

static void test_handover(const char *dir) {
    FILE *kf = fopen("../apt/keys/steam.asc", "r");
    if (!kf) { printf("skipped: handover (needs ../apt/keys/steam.asc)\n"); return; }
    static char key[64 * 1024];
    size_t kl = fread(key, 1, sizeof key - 1, kf);
    fclose(kf);
    key[kl] = 0;
    char root[600], cat[600];
    snprintf(root, sizeof root, "%s/ho-root", dir);
    snprintf(cat, sizeof cat, "%s/ho-lordos", dir);
    mkdir(root, 0755);
    mkdir(cat, 0755);
    mkpath(root, "etc/apt/sources.list.d");
    mkpath(root, "usr/share/keyrings");
    mkpath(root, "var/lib/dpkg");
    mkpath(cat, "apt/keys");
    put(cat, "apt/keys/steam.asc", key);
    put(cat, "apt/catalog.json",
        "{\"schema\":1,\"apps\":[{\"id\":\"steam\",\"package\":\"steam-launcher\",\"name\":\"Steam\",\"arches\":[\"amd64\"],"
        "\"source\":{\"type\":\"apt\",\"delivery\":\"direct\",\"url\":\"https://repo.steampowered.com/steam\",\"suite\":\"stable\","
        "\"components\":[\"steam\"],\"arches\":[\"amd64\"],\"multiarch\":[\"i386\"],\"key\":\"keys/steam.asc\","
        "\"fingerprint\":\"DB23C56BF0F377FD02970A2A84706F31879D59CB\",\"package\":\"steam-launcher\","
        "\"files\":{\"list\":\"steam-stable.list\",\"keyring\":\"steam.gpg\",\"ownedBy\":\"steam-launcher\"}}}]}");
    pkg_sources_owner = getuid();
    const char *boot = "etc/apt/sources.list.d/lordos-steam.sources", *bkey = "usr/share/keyrings/lordos-steam.asc";
    const char *vlist = "etc/apt/sources.list.d/steam-stable.list", *vkey = "usr/share/keyrings/steam.gpg";
    const char *good = "deb [arch=amd64,i386 signed-by=/usr/share/keyrings/steam.gpg] https://repo.steampowered.com/steam/ stable steam\n"
                       "deb-src [arch=amd64,i386 signed-by=/usr/share/keyrings/steam.gpg] https://repo.steampowered.com/steam/ stable steam\n";
    put(root, boot, "Types: deb\n");
    put(root, bkey, key);
    put(root, "var/lib/dpkg/status", "Package: dpkg\nStatus: install ok installed\nVersion: 1.22\nArchitecture: amd64\nDescription: d\n\n");
    CHECK(pkg_sources_handover_in(root, cat) == 0 && exists_in(root, boot), "handover: steam-launcher not installed: the bootstrap stays");
    /* the machine's own architecture: the status is read for it (pkg_native_arch), so on an arm64 builder too */
    char steam_status[256];
    snprintf(steam_status, sizeof steam_status, "Package: steam-launcher\nStatus: install ok installed\nVersion: 1:1.0.0.87\nArchitecture: %s\nDescription: s\n\n",
             pkg_native_arch());
    put(root, "var/lib/dpkg/status", steam_status);
    CHECK(pkg_sources_handover_in(root, cat) == 0 && exists_in(root, boot), "handover: installed, no list of its own yet: stays");
    put(root, vlist, "deb [signed-by=/usr/share/keyrings/steam.gpg] https://example.com/steam/ stable steam\n");
    put(root, vkey, key);
    CHECK(pkg_sources_handover_in(root, cat) == 0 && exists_in(root, boot), "handover: a list for another repository: stays");
    put(root, vlist, good);
    put(root, vkey, "-----BEGIN PGP PUBLIC KEY BLOCK-----\n\n-----END PGP PUBLIC KEY BLOCK-----\n");
    CHECK(pkg_sources_handover_in(root, cat) == 0 && exists_in(root, boot), "handover: a keyring without the pinned key: stays");
    put(root, vkey, key);
    char lp[800];
    snprintf(lp, sizeof lp, "%s/%s", root, vlist);
    chmod(lp, 0666);
    CHECK(pkg_sources_handover_in(root, cat) == 0 && exists_in(root, boot), "handover: a list others may write: stays");
    chmod(lp, 0644);
    CHECK(pkg_sources_handover_in(root, cat) == 1 && !exists_in(root, boot) && !exists_in(root, bkey) && exists_in(root, vlist) && exists_in(root, vkey),
          "handover: the vendor's own source in place: LordOS's two files removed, the vendor's kept");
    CHECK(pkg_sources_handover_in(root, cat) == 0, "handover: a second run changes nothing");
    pkg_sources_owner = 0;
}

int main(int argc, char **argv) {
    /* the files the tests make are checked like the system's (owner-only writes): a login shell's umask 002 would
     * make them group-writable and the checks refuse them (seen from a console session, startlordos) */
    umask(022);
    if (argc >= 4 && !strcmp(argv[1], "pgp")) {
        PgpKeyring kr = { 0 };
        if (pgp_keyring_add_file(&kr, argv[2])) { printf("llavero ilegible\n"); return 1; }
        FILE *f = fopen(argv[3], "rb");
        if (!f) return 1;
        static char buf[16 << 20];
        size_t n = fread(buf, 1, sizeof buf, f);
        fclose(f);
        char *body, err[256];
        size_t bl;
        int g = pgp_verify_clearsigned(&kr, buf, n, (int64_t)time(NULL), &body, &bl, err, sizeof err);
        printf("%d keys, %d valid signatures %s\n", kr.n, g, err);
        return g > 0 ? 0 : 1;
    }
    if (argc >= 4 && !strcmp(argv[1], "plan")) return cmd_plan(argc, argv);
    if (argc >= 5 && !strcmp(argv[1], "order")) return cmd_order(argc, argv);
    if (argc == 4 && !strcmp(argv[1], "local")) {
        /* pkg-install-file for real, only for tests/pkg_local_ia32_test.sh, which calls it in a namespace of its own */
        if (!getenv("LORD_PKG_NS")) { fprintf(stderr, "only for tests/pkg_local_ia32_test.sh\n"); return 2; }
        AdminReq r = { .id = 1, .user = "root", .home = argv[2], .uid = 0, .gid = 0, .admin = 1 };
        pkg_act_install_file(&r, argv[3], strlen(argv[3]));
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "run")) {
        const char *u = getenv("SUDO_USER");
        struct passwd *pw = getpwnam(u ? u : "root");
        AdminReq r = { 1, pw ? pw->pw_name : "root", pw ? pw->pw_dir : "/root", pw ? pw->pw_uid : 0, pw ? pw->pw_gid : 0, 1 };
        const char *arg = argc > 3 ? argv[3] : "";
        size_t len = strlen(arg);
        if (!strcmp(argv[2], "pkg-update")) pkg_act_update(&r, arg, len);
        else if (!strcmp(argv[2], "pkg-install")) pkg_act_install(&r, arg, len);
        else if (!strcmp(argv[2], "pkg-remove")) pkg_act_remove(&r, arg, len);
        else if (!strcmp(argv[2], "pkg-upgrade")) pkg_act_upgrade(&r, arg, len);
        else if (!strcmp(argv[2], "pkg-autoremove")) pkg_act_autoremove(&r, arg, len);
        else if (!strcmp(argv[2], "mac-wifi-driver")) pkg_act_mac_wifi(&r, arg, len);     /* only on a Mac of the list */
        else if (!strcmp(argv[2], "pkg-install-file")) pkg_act_install_file(&r, arg, len);
        else if (!strcmp(argv[2], "pkg-source-add")) pkg_act_source_add(&r, arg, len);     /* the catalog next to the binary's folder */
        else if (!strcmp(argv[2], "pkg-source-remove")) pkg_act_source_remove(&r, arg, len);
        else { printf("unknown action\n"); return 2; }
        struct rusage ru;
        getrusage(RUSAGE_SELF, &ru);
        printf("peak memory: %ld KB\n", ru.ru_maxrss);
        return 0;
    }
    char dir[] = "/tmp/pkg-test-XXXXXX";
    if (!mkdtemp(dir)) return 1;
    test_versions();
    test_deb822();
    test_notes();
    test_search();
    test_crypto();
    test_compress();
    pin_root = dir;                     /* never the machine's own /etc/apt/preferences */
    test_ia32_boot(dir);
    test_resolver(dir);
    test_new_recommends(dir);
    test_hwdata(dir);
    test_lordos_web(dir);
    test_android_image(dir);
    test_held(dir);
    test_deep(dir);
    test_pins(dir, "http");
    test_pins(dir, "https");
    test_clock();
    test_dpkg_owner(dir);
    test_progline();
    test_kernel_orphans(dir);
    test_kernel_flavours(dir);
    test_kernel_drivers(dir);
    test_unfinished(dir);
    test_multiarch(dir);
    test_steam_vulkan(dir);
    test_handover(dir);
    test_disk_formats(dir);
    char cmd[256];
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    if (system(cmd)) {}
    printf("pkg-test: %d/%d passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
