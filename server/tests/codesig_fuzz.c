/* codesig_fuzz.c — the code manifests' parser under random and mutated input (src/sec/codesig.c; docs/SIGNING.md
 * "Package manifests"), built with ASan and UBSan. For code-manifest.json and every package of the compiled-in table:
 *   - byte flips, insertions, deletions, truncations and splices of valid manifests, and token-level edits (paths,
 *     sizes, hashes, the header fields) never crash, never leak, and never accept what the rules refuse: whenever a
 *     package manifest parses, it names that package, has a version and a lordos version, and every path is inside
 *     that package's territory, sorted and unique; whenever code-manifest.json parses, it has no "package";
 *   - a parse with a signature over the mutated bytes made by another key always fails;
 *   - codesig_pkg_owner, codesig_sig_decode and codesig_version_cmp on random text never crash, and the owner of a
 *     path is the same as the reference rule written here.
 *
 *   build/codesig-fuzz [iterations]      (make test runs it with the default) */
#include "sec/codesig.h"
#include "pkg/crypto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int pass, fail;
#define CHECK(cond, name) do { if (cond) pass++; else { fail++; printf("FAILED: %s (line %d)\n", name, __LINE__); } } while (0)

static uint64_t rs = 0x9e3779b97f4a7c15ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 11); }
static uint32_t below(uint32_t n) { return n ? rnd() % n : 0; }

static const char *const PATHS[] = {
    "themes/classic/theme.bundle.js", "themes/luna/theme.bundle.js", "themes/workspaces/theme.bundle.js",
    "themes/classic/assets/a.png", "themes/default/theme.bundle.js", "themes/greeter/theme.bundle.js",
    "assets/app-host.bundle.js", "assets/sysapps/mail/app.js", "themes/classic", "themes/classicx/a.js", "themes//x",
    "../etc/passwd", "/abs", "a/./b", "a b", "themes/luna/../default/theme.bundle.js", "b.js", "",
};
#define NPATHS ((int)(sizeof PATHS / sizeof PATHS[0]))
static const char *const VERS[] = { "0.8.9.6.3", "0.8.9.6.3+t1", "0.8.9.6.2", "1", "", "x", "0.8 9", "~1", "0123456789012345678901234567890123" };
#define NVERS ((int)(sizeof VERS / sizeof VERS[0]))

/* the territory rule, written again independently: themes/<id>/<something> with id one of the package's */
static int ref_owner(const char *rel) {
    static const char *const ids[] = { "classic", "luna", "workspaces" };
    if (strncmp(rel, "themes/", 7)) return -1;
    for (size_t i = 0; i < 3; i++) {
        size_t n = strlen(ids[i]);
        if (!strncmp(rel + 7, ids[i], n) && rel[7 + n] == '/' && rel[8 + n]) return codesig_pkg_find("lordos-themes");
    }
    return -1;
}

static size_t gen(char *out, size_t cap, int pkg) {
    size_t o = 0;
    o += (size_t)snprintf(out + o, cap - o, "{\n  \"format\": %d,\n  \"kind\": \"%s\",\n", below(8) ? 1 : (int)below(3),
                          below(10) ? CODE_KIND : "other");
    if (pkg >= 0 || !below(6))
        o += (size_t)snprintf(out + o, cap - o, "  \"package\": \"%s\",\n", below(6) ? (pkg >= 0 ? codesig_pkg_name(pkg) : "lordos-themes") : "lordos");
    o += (size_t)snprintf(out + o, cap - o, "  \"version\": \"%s\",\n", VERS[below(4) ? 0 : below(NVERS)]);
    if (pkg >= 0 ? below(8) != 0 : !below(8)) o += (size_t)snprintf(out + o, cap - o, "  \"lordos\": \"%s\",\n", VERS[below(3) ? 0 : below(NVERS)]);
    o += (size_t)snprintf(out + o, cap - o, "  \"files\": [\n");
    int n = (int)below(5);
    for (int i = 0; i < n && o + 400 < cap; i++) {
        const char *p = PATHS[below(4) ? below(3) : below(NPATHS)];
        o += (size_t)snprintf(out + o, cap - o, "    { \"path\": \"%s\", \"size\": %d, \"sha256\": \"%s\" }%s\n", p, below(9) ? (int)below(5000) : -1,
                              below(9) ? "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" : "AAAA", i + 1 < n ? "," : "");
    }
    o += (size_t)snprintf(out + o, cap - o, "  ]\n}\n");
    return o;
}

static void mutate(char *b, size_t *len, size_t cap) {
    int k = (int)below(4);
    for (int i = 0; i <= k; i++) {
        size_t n = *len;
        switch (below(6)) {
        case 0: if (n) b[below((uint32_t)n)] ^= (char)(1u << below(8)); break;
        case 1: if (n) b[below((uint32_t)n)] = "{}[],:\"\\0aZ/.-+~ \n\x80\xff"[below(20)]; break;
        case 2: if (n + 1 < cap) { size_t at = below((uint32_t)n + 1); memmove(b + at + 1, b + at, n - at); b[at] = (char)below(256); *len = n + 1; } break;
        case 3: if (n) { size_t at = below((uint32_t)n); memmove(b + at, b + at + 1, n - at - 1); *len = n - 1; } break;
        case 4: *len = below((uint32_t)n + 1); break;
        default:                         /* splice: copy a run from elsewhere in the text */
            if (n > 8) {
                size_t from = below((uint32_t)n), to = below((uint32_t)n), run = 1 + below(16);
                if (from + run > n) run = n - from;
                if (to + run > n) run = n - to;
                memmove(b + to, b + from, run);
            }
        }
    }
    b[*len] = 0;
}

static int sorted_unique(const CodeManifest *m) {
    for (int i = 1; i < m->nfiles; i++) if (strcmp(m->files[i - 1].path, m->files[i].path) >= 0) return 0;
    return 1;
}

int main(int argc, char **argv) {
    long iters = argc > 1 ? atol(argv[1]) : 60000;
    static const uint8_t seed[32] = { 9, 9, 9 };
    static const uint8_t other[32] = { 1 };
    uint8_t pub[32];
    ed25519_public(seed, pub);
    static char buf[1 << 14];
    long accepted_core = 0, accepted_pkg = 0;
    int bad_pkg = 0, bad_core = 0, bad_sig = 0;
    for (long it = 0; it < iters; it++) {
        int pkg = (int)below((uint32_t)codesig_pkg_count() + 1) - 1;     /* -1: code-manifest.json */
        size_t len = gen(buf, sizeof buf - 64, pkg);
        if (below(3)) mutate(buf, &len, sizeof buf - 64);
        CodeManifest m;
        char err[200];
        int r = pkg < 0 ? codesig_parse(buf, len, NULL, 0, pub, &m, err, sizeof err)
                        : codesig_parse_pkg(buf, len, NULL, 0, pub, pkg, &m, err, sizeof err);
        if (r == 0) {
            if (pkg < 0) {
                accepted_core++;
                if (m.package[0] || m.lordos[0] || !sorted_unique(&m)) bad_core++;
            } else {
                accepted_pkg++;
                int ok = !strcmp(m.package, codesig_pkg_name(pkg)) && m.lordos[0] && m.version[0] && sorted_unique(&m);
                for (int i = 0; ok && i < m.nfiles; i++) ok = codesig_pkg_owner(m.files[i].path) == pkg;
                if (!ok) { bad_pkg++; if (bad_pkg < 4) printf("accepted a bad package manifest:\n%s\n", buf); }
            }
            /* the same bytes with another key's signature: never accepted */
            if (!(it & 15)) {
                uint8_t s[64];
                char text[100];
                static const char a[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
                ed25519_sign(other, (const uint8_t *)buf, len, s);
                size_t o = 0;
                for (size_t i = 0; i < 64; i += 3) {
                    uint32_t v = (uint32_t)s[i] << 16 | (i + 1 < 64 ? (uint32_t)s[i + 1] << 8 : 0) | (i + 2 < 64 ? s[i + 2] : 0);
                    text[o++] = a[v >> 18 & 63]; text[o++] = a[v >> 12 & 63];
                    text[o++] = i + 1 < 64 ? a[v >> 6 & 63] : '='; text[o++] = i + 2 < 64 ? a[v & 63] : '=';
                }
                text[o] = 0;
                CodeManifest m2;
                int r2 = pkg < 0 ? codesig_parse(buf, len, text, o, pub, &m2, err, sizeof err)
                                 : codesig_parse_pkg(buf, len, text, o, pub, pkg, &m2, err, sizeof err);
                if (r2 == 0) { bad_sig++; codesig_free(&m2); }
            }
            codesig_free(&m);
        }
        /* the small functions on random text */
        char p[64];
        size_t pl = below(sizeof p);
        for (size_t i = 0; i < pl; i++) p[i] = below(3) ? "themes/classicluna/workspaces.jsx/"[below(34)] : (char)(1 + below(255));
        p[pl] = 0;
        if (!below(3)) snprintf(p, sizeof p, "%s", PATHS[below(NPATHS)]);
        if (codesig_pkg_owner(p) != ref_owner(p)) { fail++; if (fail < 5) printf("FAILED: owner of \"%s\"\n", p); }
        uint8_t raw[64];
        (void)codesig_sig_decode(p, pl, raw);
        (void)codesig_version_cmp(p, VERS[below(NVERS)]);
    }
    printf("codesig-fuzz: %ld inputs, %ld core and %ld package manifests accepted\n", iters, accepted_core, accepted_pkg);
    CHECK(bad_pkg == 0, "no package manifest outside its rules accepted");
    CHECK(bad_core == 0, "no code-manifest.json with a package field accepted");
    CHECK(bad_sig == 0, "no manifest signed by another key accepted");
    CHECK(accepted_pkg > 0 && accepted_core > 0, "the generator reaches acceptance (the fuzz is not all refusals)");
    printf("codesig-fuzz: %d/%d\n", pass, pass + fail);
    return fail ? 1 : 0;
}
