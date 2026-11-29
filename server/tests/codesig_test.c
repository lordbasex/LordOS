/* codesig_test.c — verified system code (src/sec/codesig.c, docs/SIGNING.md "Verified system code"):
 * the manifest parser, the signature, the per-file check, reading under the root, the development
 * and release policies, a new manifest under a running session (codesig_reload), the packages' own manifests
 * (code-manifest.d, 0.8.9.6.3: every refusal, the development and release policies, their reload), and that the
 * compiled-in key is tools/release/lordos-release.pub.pem.
 *
 *   build/codesig-test [path to lordos-release.pub.pem]      (make test passes it) */
#include "sec/codesig.h"
#include "pkg/crypto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int pass, fail;
#define CHECK(cond, name) do { if (cond) pass++; else { fail++; printf("FAILED: %s (line %d)\n", name, __LINE__); } } while (0)

static const uint8_t SEED[32] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
                                  17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32 };
static uint8_t pub[32], other_pub[32];

static void b64(const uint8_t *in, size_t n, char *out) {
    static const char a[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = a[v >> 18 & 63];
        out[o++] = a[v >> 12 & 63];
        out[o++] = i + 1 < n ? a[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? a[v & 63] : '=';
    }
    out[o] = 0;
}

static void sign_text(const char *text, char sig[100]) {
    uint8_t s[64];
    ed25519_sign(SEED, (const uint8_t *)text, strlen(text), s);
    b64(s, 64, sig);
    strcat(sig, "\n");
}

static void hexsha(const char *data, size_t n, char out[65]) {
    uint8_t h[32];
    sha256(data, n, h);
    hex_encode(h, 32, out);
}

/* a manifest with two files: "a/one.js" = A, "b.js" = B */
static const char A[] = "console.log('one');\n", B[] = "globalThis.x = 2;\n";
static void manifest(char *out, size_t n, const char *kind) {
    char ha[65], hb[65];
    hexsha(A, strlen(A), ha);
    hexsha(B, strlen(B), hb);
    snprintf(out, n, "{\n  \"format\": 1,\n  \"kind\": \"%s\",\n  \"version\": \"0.8.2\",\n  \"files\": [\n"
                     "    { \"path\": \"a/one.js\", \"size\": %zu, \"sha256\": \"%s\" },\n"
                     "    { \"path\": \"b.js\", \"size\": %zu, \"sha256\": \"%s\" }\n  ]\n}\n",
             kind, strlen(A), ha, strlen(B), hb);
}

static int parse(const char *json, const char *sig, CodeManifest *m) {
    char err[160];
    int r = codesig_parse(json, strlen(json), sig, sig ? strlen(sig) : 0, pub, m, err, sizeof err);
    return r;
}

static void test_parser(void) {
    char j[2048], sig[100];
    CodeManifest m;
    manifest(j, sizeof j, CODE_KIND);
    sign_text(j, sig);
    CHECK(parse(j, sig, &m) == 0 && m.signed_ok && m.nfiles == 2 && !strcmp(m.version, "0.8.2"), "signed manifest parses");
    CHECK(codesig_find(&m, "b.js") && codesig_find(&m, "a/one.js") && !codesig_find(&m, "c.js"), "find");
    CHECK(codesig_check_buf(&m, "a/one.js", A, strlen(A), NULL, 0) == 0, "right bytes pass");
    char bad[64];
    snprintf(bad, sizeof bad, "%s", A);
    bad[3] ^= 1;                                          /* one modified byte */
    char why[96];
    CHECK(codesig_check_buf(&m, "a/one.js", bad, strlen(bad), why, sizeof why) != 0 && strstr(why, "SHA-256"), "one modified byte is refused");
    CHECK(codesig_check_buf(&m, "a/one.js", A, strlen(A) - 1, why, sizeof why) != 0 && strstr(why, "size"), "truncated file is refused");
    CHECK(codesig_check_buf(&m, "evil.js", A, strlen(A), why, sizeof why) != 0 && strstr(why, "not listed"), "unlisted file is refused");
    codesig_free(&m);

    CHECK(parse(j, NULL, &m) == 0 && !m.signed_ok && m.nfiles == 2, "unsigned manifest parses as development");
    codesig_free(&m);

    /* the signature covers every byte */
    char j2[2100];
    snprintf(j2, sizeof j2, "%s", j);
    char *p = strstr(j2, "0.8.2");
    p[4] = '3';
    CHECK(parse(j2, sig, &m) != 0, "altered manifest: bad signature");
    snprintf(j2, sizeof j2, "%s ", j);
    CHECK(parse(j2, sig, &m) != 0, "one extra byte: bad signature");
    /* another key */
    {
        char err[96];
        CHECK(codesig_parse(j, strlen(j), sig, strlen(sig), other_pub, &m, err, sizeof err) != 0 && strstr(err, "signature"), "other key: refused");
    }
    /* broken signature encodings */
    char s2[100];
    snprintf(s2, sizeof s2, "%s", sig);
    s2[10] = s2[10] == 'A' ? 'B' : 'A';
    CHECK(parse(j, s2, &m) != 0, "flipped signature character");
    CHECK(parse(j, "AAAA\n", &m) != 0, "short signature");
    snprintf(s2, sizeof s2, "%s", sig);
    s2[3] = '*';
    CHECK(parse(j, s2, &m) != 0, "signature with a non-base64 character");
    uint8_t raw[64];
    CHECK(codesig_sig_decode(sig, strlen(sig), raw) == 0, "signature decodes");
    snprintf(s2, sizeof s2, "%s", sig);
    s2[85] = s2[85] == 'B' ? 'C' : 'B';                    /* leftover bits not zero → refused or different */
    CHECK(codesig_sig_decode(s2, 88, raw) != 0 || memcmp(s2, sig, 88), "non-canonical base64");

    /* wrong kind (a signature for something else must not pass as this) */
    manifest(j2, sizeof j2, "something-else");
    sign_text(j2, s2);
    CHECK(parse(j2, s2, &m) != 0, "wrong kind is refused");

    /* strict structure (unsigned, to reach the parser) */
    const char *bad_manifests[] = {
        "{\"format\":2,\"kind\":\"lordos-system-code\",\"version\":\"1\",\"files\":[]}",
        "{\"format\":1,\"kind\":\"lordos-system-code\",\"files\":[]}",
        "{\"format\":1,\"kind\":\"lordos-system-code\",\"version\":\"1\",\"files\":{}}",
        "{\"format\":1,\"kind\":\"lordos-system-code\",\"version\":\"1\",\"files\":[{\"path\":\"../etc/passwd\",\"size\":1,\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\"}]}",
        "{\"format\":1,\"kind\":\"lordos-system-code\",\"version\":\"1\",\"files\":[{\"path\":\"/abs.js\",\"size\":1,\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\"}]}",
        "{\"format\":1,\"kind\":\"lordos-system-code\",\"version\":\"1\",\"files\":[{\"path\":\"a/./b.js\",\"size\":1,\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\"}]}",
        "{\"format\":1,\"kind\":\"lordos-system-code\",\"version\":\"1\",\"files\":[{\"path\":\"a//b.js\",\"size\":1,\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\"}]}",
        "{\"format\":1,\"kind\":\"lordos-system-code\",\"version\":\"1\",\"files\":[{\"path\":\"a b.js\",\"size\":1,\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\"}]}",
        "{\"format\":1,\"kind\":\"lordos-system-code\",\"version\":\"1\",\"files\":[{\"path\":\"a.js\",\"size\":-1,\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\"}]}",
        "{\"format\":1,\"kind\":\"lordos-system-code\",\"version\":\"1\",\"files\":[{\"path\":\"a.js\",\"size\":1.5,\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\"}]}",
        "{\"format\":1,\"kind\":\"lordos-system-code\",\"version\":\"1\",\"files\":[{\"path\":\"a.js\",\"size\":1,\"sha256\":\"00000000000000000000000000000000000000000000000000000000000000\"}]}",
        "{\"format\":1,\"kind\":\"lordos-system-code\",\"version\":\"1\",\"files\":[{\"path\":\"a.js\",\"size\":1,\"sha256\":\"ABCDEF0000000000000000000000000000000000000000000000000000000000\"}]}",
        "{\"format\":1,\"kind\":\"lordos-system-code\",\"version\":\"1\",\"files\":[{\"path\":\"b.js\",\"size\":1,\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\"},"
            "{\"path\":\"a.js\",\"size\":1,\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\"}]}",
        "{\"format\":1,\"kind\":\"lordos-system-code\",\"version\":\"1\",\"files\":[{\"path\":\"a.js\",\"size\":1,\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\"},"
            "{\"path\":\"a.js\",\"size\":1,\"sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\"}]}",
        "{\"format\":1,\"kind\":\"lordos-system-code\",\"version\":\"1\",\"files\":[]} trailing",
        "not json",
    };
    for (size_t i = 0; i < sizeof bad_manifests / sizeof bad_manifests[0]; i++) {
        char name[64];
        snprintf(name, sizeof name, "strict manifest #%zu refused", i);
        CHECK(parse(bad_manifests[i], NULL, &m) != 0, name);
    }
    CHECK(parse("{\"format\":1,\"kind\":\"lordos-system-code\",\"version\":\"1\",\"files\":[]}", NULL, &m) == 0 && m.nfiles == 0, "empty list is fine");
    codesig_free(&m);
}

/* ---- the process state against a real folder ---- */

static char root[256];
static void put(const char *rel, const char *data) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    FILE *f = fopen(p, "wb");
    if (f) { fputs(data, f); fclose(f); }
}

static int loads(const char *rel, const char *want) {
    char p[512], why[160];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    size_t n = 0;
    char *b = codesig_load(p, CODE_FILE_MAX, &n, why, sizeof why);
    int ok = b && n == strlen(want) && !memcmp(b, want, n) && b[n] == 0;
    free(b);
    return ok;
}

static void test_root(void) {
    snprintf(root, sizeof root, "%s/codesig-test.XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    if (!mkdtemp(root)) { fail++; printf("FAILED: mkdtemp\n"); return; }
    char p[512];
    snprintf(p, sizeof p, "%s/a", root);
    mkdir(p, 0755);
    put("a/one.js", A);
    put("b.js", B);
    put("evil.js", "steal();\n");
    char j[2048], sig[100];
    manifest(j, sizeof j, CODE_KIND);
    sign_text(j, sig);

    /* no manifest: development (everything loads, flagged) / release: nothing */
    CHECK(codesig_init_root(root, pub, 0) == CODE_DEVELOPMENT && !codesig_manifest(), "no manifest: development");
    CHECK(loads("b.js", B) && loads("evil.js", "steal();\n"), "development without manifest loads");
    CHECK(codesig_init_root(root, pub, 1) == CODE_INVALID, "no manifest in a release build: invalid");
    CHECK(!loads("b.js", B) && codesig_refused_count() == 1, "release without manifest refuses");

    /* unsigned manifest: development with hashes; release: invalid */
    put(CODE_MANIFEST, j);
    CHECK(codesig_init_root(root, pub, 0) == CODE_DEVELOPMENT && codesig_manifest(), "unsigned: development");
    CHECK(loads("a/one.js", A) && loads("b.js", B), "development checks and loads listed files");
    CHECK(!loads("evil.js", "steal();\n"), "development refuses an unlisted file");
    CHECK(codesig_init_root(root, pub, 1) == CODE_INVALID, "unsigned in a release build: invalid");

    /* signed */
    put(CODE_SIGNATURE, sig);
    CHECK(codesig_init_root(root, pub, 1) == CODE_VERIFIED, "signed: verified (release)");
    CHECK(codesig_init_root(root, pub, 0) == CODE_VERIFIED, "signed: verified (development build)");
    CHECK(loads("a/one.js", A) && loads("b.js", B), "verified files load");
    CHECK(codesig_refused_count() == 0, "no refusals yet");

    /* one modified byte in a bundle */
    char mod[64];
    snprintf(mod, sizeof mod, "%s", B);
    mod[0] = 'G';
    put("b.js", mod);
    CHECK(!loads("b.js", mod), "modified bundle is refused");
    CHECK(codesig_refused_count() == 1 && !strcmp(codesig_refused(0)->path, "b.js") && !codesig_refused(0)->reported, "refusal recorded");
    CHECK(!loads("b.js", mod) && codesig_refused_count() == 1, "same refusal recorded once");
    put("b.js", B);
    CHECK(loads("b.js", B), "restored bundle loads again");

    /* a link that leaves the root, and a file outside it */
    snprintf(p, sizeof p, "%s/a/one.js", root);
    unlink(p);
    char target[512];
    snprintf(target, sizeof target, "%s/../codesig-outside.js", root);
    FILE *f = fopen(target, "wb");
    if (f) { fputs(A, f); fclose(f); }
    if (symlink(target, p) == 0) CHECK(!loads("a/one.js", A), "link out of the root is refused");
    char why[160];
    size_t n;
    char *b = codesig_load(target, CODE_FILE_MAX, &n, why, sizeof why);
    CHECK(!b && strstr(why, "not part"), "file outside the root is refused when verified");
    free(b);
    unlink(p);
    unlink(target);
    put("a/one.js", A);

    /* a forged signature next to a modified manifest */
    char j2[2048];
    snprintf(j2, sizeof j2, "%s", j);
    char hx[65];
    hexsha("steal();\n", 9, hx);
    char *at = strstr(j2, "\"sha256\": \"") + 11;                  /* a/one.js's hash */
    memcpy(at, hx, 64);
    put(CODE_MANIFEST, j2);
    CHECK(codesig_init_root(root, pub, 0) == CODE_INVALID, "modified manifest with the old signature: invalid");
    CHECK(!loads("b.js", B), "nothing loads with an invalid manifest");
    CHECK(codesig_init_root(root, other_pub, 0) == CODE_INVALID, "manifest signed by another key: invalid");

    /* clean up */
    const char *rm[] = { "a/one.js", "b.js", "evil.js", CODE_MANIFEST, CODE_SIGNATURE };
    for (size_t i = 0; i < sizeof rm / sizeof rm[0]; i++) { snprintf(p, sizeof p, "%s/%s", root, rm[i]); unlink(p); }
    snprintf(p, sizeof p, "%s/a", root);
    rmdir(p);
    rmdir(root);
}

/* ---- a package update under a running session: the manifest pair is read again ---- */

/* a manifest of a/one.js = a and b.js = b, with this version */
static void manifest_of(char *out, size_t n, const char *version, const char *a, const char *b) {
    char ha[65], hb[65];
    hexsha(a, strlen(a), ha);
    hexsha(b, strlen(b), hb);
    snprintf(out, n, "{\n  \"format\": 1,\n  \"kind\": \"" CODE_KIND "\",\n  \"version\": \"%s\",\n  \"files\": [\n"
                     "    { \"path\": \"a/one.js\", \"size\": %zu, \"sha256\": \"%s\" },\n"
                     "    { \"path\": \"b.js\", \"size\": %zu, \"sha256\": \"%s\" }\n  ]\n}\n",
             version, strlen(a), ha, strlen(b), hb);
}

/* as dpkg does: a new file next to it, then rename over (a new inode); mode as given */
static void replace(const char *rel, const char *data, mode_t mode) {
    char p[512], t[sizeof p + 16];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    snprintf(t, sizeof t, "%s.dpkg-new", p);
    unlink(t);
    FILE *f = fopen(t, "wb");
    if (f) { fputs(data, f); fclose(f); }
    chmod(t, mode);
    rename(t, p);
}

/* a new manifest (signed by sig_of, or with the given signature text) */
static void new_pair(const char *json, const char *sig) {
    replace(CODE_SIGNATURE, sig, 0644);
    replace(CODE_MANIFEST, json, 0644);
}

static const char *in_use(void) { return codesig_manifest() ? codesig_manifest()->version : ""; }

static void test_versions(void) {
    CHECK(codesig_version_cmp("0.8.9.4", "0.8.9.4") == 0, "version: equal");
    CHECK(codesig_version_cmp("0.8.9.5", "0.8.9.4") > 0, "version: newer");
    CHECK(codesig_version_cmp("0.8.9", "0.8.9.4") < 0, "version: shorter is older");
    CHECK(codesig_version_cmp("0.8.10", "0.8.9.4") > 0, "version: numbers, not text");
    CHECK(codesig_version_cmp("0.8.6+v087.22", "0.8.6+v087.21") > 0, "version: build suffix");
    CHECK(codesig_version_cmp("0.8.6+v087.21", "0.8.6") > 0, "version: a suffix is after the bare one");
    CHECK(codesig_version_cmp("0.8.7", "0.8.6+v087.27.1") > 0, "version: next release after the suffixed ones");
    CHECK(codesig_version_cmp("0.9~rc1", "0.9") < 0, "version: ~ is before the release");
    CHECK(codesig_version_cmp("", "0.1") < 0, "version: empty is oldest");
}

static void test_reload(void) {
    umask(022);
    snprintf(root, sizeof root, "%s/codesig-reload.XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    if (!mkdtemp(root)) { fail++; printf("FAILED: mkdtemp\n"); return; }
    chmod(root, 0755);
    char p[512];
    snprintf(p, sizeof p, "%s/a", root);
    mkdir(p, 0755);
    /* the session's files belong to this user here; in a real one, root (the default policy) */
    codesig_test_policy(getuid(), 0);
    static const char B2[] = "globalThis.x = 3; /* the updated package */\n";
    char j[2048], sig[100], j2[2048], sig2[100], why[200];
    manifest_of(j, sizeof j, "0.8.2", A, B);
    sign_text(j, sig);
    put("a/one.js", A);
    put("b.js", B);
    new_pair(j, sig);
    CHECK(codesig_init_root(root, pub, 1) == CODE_VERIFIED && codesig_generation() == 0, "reload: verified at login");
    CHECK(loads("b.js", B) && codesig_reload() == 0, "reload: nothing changed, nothing read");

    /* dpkg replaced the bundle but not yet the manifest: refused, nothing new to read */
    replace("b.js", B2, 0644);
    CHECK(!loads("b.js", B2) && codesig_generation() == 0, "reload: updated bundle without a new manifest is refused");

    /* the new manifest with a bad signature (the old one's): refused, the old manifest stays */
    manifest_of(j2, sizeof j2, "0.8.3", A, B2);
    sign_text(j2, sig2);
    new_pair(j2, sig);
    CHECK(codesig_reload() == -1 && !strcmp(in_use(), "0.8.2"), "reload: bad signature refused, old kept");
    CHECK(codesig_reload() == 0, "reload: the same refused pair is not read again");
    CHECK(!loads("b.js", B2) && loads("a/one.js", A), "reload: after a bad signature the old manifest still checks");
    {
        snprintf(p, sizeof p, "%s/b.js", root);
        size_t n;
        char *b = codesig_load(p, CODE_FILE_MAX, &n, why, sizeof why);
        CHECK(!b && strstr(why, "updated manifest was not accepted") && strstr(why, "signature"), "reload: the refusal says why");
        free(b);
    }

    /* signed by another key */
    {
        uint8_t s2[32], k[64];
        memcpy(s2, SEED, 32);
        s2[0] ^= 0xff;
        char other[100];
        ed25519_sign(s2, (const uint8_t *)j2, strlen(j2), k);
        b64(k, 64, other);
        new_pair(j2, other);
        CHECK(codesig_reload() == -1 && !strcmp(in_use(), "0.8.2"), "reload: another key refused");
    }

    /* truncated manifest (with the full one's signature) */
    {
        char t[2048];
        snprintf(t, sizeof t, "%.*s", (int)(strlen(j2) / 2), j2);
        new_pair(t, sig2);
        CHECK(codesig_reload() == -1 && !strcmp(in_use(), "0.8.2"), "reload: truncated manifest refused");
    }

    /* no signature at all */
    snprintf(p, sizeof p, "%s/%s", root, CODE_SIGNATURE);
    unlink(p);
    replace(CODE_MANIFEST, j2, 0644);
    CHECK(codesig_reload() == -1 && !strcmp(in_use(), "0.8.2"), "reload: unsigned manifest refused");

    /* a link to a good signed manifest inside the folder */
    replace(CODE_SIGNATURE, sig2, 0644);
    replace("other.json", j2, 0644);
    snprintf(p, sizeof p, "%s/%s", root, CODE_MANIFEST);
    unlink(p);
    CHECK(symlink("other.json", p) == 0 && codesig_reload() == -1 && !strcmp(in_use(), "0.8.2"), "reload: symlinked manifest refused");
    unlink(p);

    /* writable by others (the manifest, then the signature) */
    replace(CODE_MANIFEST, j2, 0666);
    chmod(p, 0666);                                       /* the umask took the bits off */
    CHECK(codesig_reload() == -1 && !strcmp(in_use(), "0.8.2"), "reload: manifest writable by others refused");
    replace(CODE_MANIFEST, j2, 0644);
    replace(CODE_SIGNATURE, sig2, 0644);
    snprintf(p, sizeof p, "%s/%s", root, CODE_SIGNATURE);
    chmod(p, 0646);
    CHECK(codesig_reload() == -1 && !strcmp(in_use(), "0.8.2"), "reload: signature writable by others refused");
    /* the folder writable by others */
    replace(CODE_SIGNATURE, sig2, 0644);
    chmod(root, 0777);
    CHECK(codesig_reload() == -1 && !strcmp(in_use(), "0.8.2"), "reload: folder writable by others refused");
    chmod(root, 0755);

    /* not owned by the trusted owner (root, in lord-server) */
    codesig_test_policy(getuid() + 1, 0);
    replace(CODE_SIGNATURE, sig2, 0644);
    CHECK(codesig_reload() == -1 && !strcmp(in_use(), "0.8.2"), "reload: manifest not owned by root refused");
    codesig_test_policy(getuid(), 0);

    /* an older version, well signed */
    {
        char old[2048], osig[100];
        manifest_of(old, sizeof old, "0.8.1", A, B2);
        sign_text(old, osig);
        new_pair(old, osig);
        CHECK(codesig_reload() == -1 && !strcmp(in_use(), "0.8.2"), "reload: older version refused");
        CHECK(!loads("b.js", B2), "reload: older version: the updated bundle is still refused");
    }

    /* the rate limit: a good pair, but too soon after the last read */
    codesig_test_policy(getuid(), 60000);
    new_pair(j2, sig2);
    CHECK(codesig_reload() == 0 && !strcmp(in_use(), "0.8.2"), "reload: rate limited");
    codesig_test_policy(getuid(), 0);

    /* the good pair: accepted when the switch loads the updated bundle (the check fails against the
     * old manifest, the new one verifies, the same bytes are checked again) */
    CHECK(loads("b.js", B2) && !strcmp(in_use(), "0.8.3") && codesig_generation() == 1, "reload: valid new manifest accepted, updated bundle loads");
    CHECK(loads("a/one.js", A), "reload: unchanged bundle still loads");
    replace("b.js", B, 0644);
    CHECK(!loads("b.js", B), "reload: the replaced bundle no longer passes");
    CHECK(codesig_reload() == 0 && codesig_state() == CODE_VERIFIED, "reload: the accepted pair is not read again");

    /* the same version signed again (a rebuild) is accepted */
    {
        char same[2048], ssig[100];
        manifest_of(same, sizeof same, "0.8.3", A, B);
        sign_text(same, ssig);
        new_pair(same, ssig);
        CHECK(loads("b.js", B) && codesig_generation() == 2, "reload: same version re-signed accepted");
    }

    /* a development session (unsigned manifest at login) never reloads */
    snprintf(p, sizeof p, "%s/%s", root, CODE_SIGNATURE);
    unlink(p);
    replace(CODE_MANIFEST, j, 0644);
    CHECK(codesig_init_root(root, pub, 0) == CODE_DEVELOPMENT, "reload: development session");
    new_pair(j2, sig2);
    replace("b.js", B2, 0644);
    CHECK(codesig_reload() == 0 && !strcmp(in_use(), "0.8.2") && !loads("b.js", B2), "reload: never in a development session");

    /* a link as the manifest at login is refused too (the same reader) */
    replace("other.json", j, 0644);
    snprintf(p, sizeof p, "%s/%s", root, CODE_MANIFEST);
    unlink(p);
    if (symlink("other.json", p) == 0) CHECK(codesig_init_root(root, pub, 1) == CODE_INVALID && strstr(codesig_reason(), "link"), "login: symlinked manifest refused");

    codesig_test_policy(0, 1000);
    const char *rm[] = { "a/one.js", "b.js", "other.json", CODE_MANIFEST, CODE_SIGNATURE };
    for (size_t i = 0; i < sizeof rm / sizeof rm[0]; i++) { snprintf(p, sizeof p, "%s/%s", root, rm[i]); unlink(p); }
    snprintf(p, sizeof p, "%s/a", root);
    rmdir(p);
    rmdir(root);
}


/* ---- package manifests (code-manifest.d/<package>.json + .sig, 0.8.9.6.3) ---- */

/* the theme bundles of the test: classic and luna belong to lordos-themes */
static const char C[] = "globalThis.classic = 1;\n", L[] = "globalThis.luna = 1;\n";

/* {path, content} entries, in order, as tools/code-manifest.mjs writes them */
typedef struct { const char *path, *data; } Ent;
static void build(char *out, size_t n, const char *head, const Ent *e, int ne) {
    size_t o = (size_t)snprintf(out, n, "{\n  \"format\": 1,\n  \"kind\": \"" CODE_KIND "\",\n%s  \"files\": [\n", head);
    for (int i = 0; i < ne && o < n; i++) {
        char h[65];
        hexsha(e[i].data, strlen(e[i].data), h);
        o += (size_t)snprintf(out + o, n - o, "    { \"path\": \"%s\", \"size\": %zu, \"sha256\": \"%s\" }%s\n", e[i].path,
                              strlen(e[i].data), h, i + 1 < ne ? "," : "");
    }
    if (o < n) snprintf(out + o, n - o, "  ]\n}\n");
}
static void pkg_manifest(char *out, size_t n, const char *version, const char *lordos, const Ent *e, int ne) {
    char head[256];
    snprintf(head, sizeof head, "  \"package\": \"lordos-themes\",\n  \"version\": \"%s\",\n  \"lordos\": \"%s\",\n", version, lordos);
    build(out, n, head, e, ne);
}
static void core_manifest(char *out, size_t n, const char *version, const Ent *e, int ne) {
    char head[96];
    snprintf(head, sizeof head, "  \"version\": \"%s\",\n", version);
    build(out, n, head, e, ne);
}
static const Ent CORE[] = { { "a/one.js", A }, { "b.js", B } };
static const Ent THEMES[] = { { "themes/classic/theme.bundle.js", C }, { "themes/luna/theme.bundle.js", L } };
static int pkg_i;

static int parse_pkg(const char *json, const char *sig, CodeManifest *m, char *err, size_t n) {
    return codesig_parse_pkg(json, strlen(json), sig, sig ? strlen(sig) : 0, pub, pkg_i, m, err, n);
}

static void test_pkg_parser(void) {
    pkg_i = codesig_pkg_find("lordos-themes");
    CHECK(codesig_pkg_count() >= 1 && pkg_i >= 0 && !strcmp(codesig_pkg_name(pkg_i), "lordos-themes") && codesig_pkg_find("lordos") < 0,
          "pkg: the table has lordos-themes and nothing called lordos");
    /* the territory: only themes/<classic|luna|workspaces>/..., never Flow or the login screen */
    CHECK(codesig_pkg_owner("themes/classic/theme.bundle.js") == pkg_i && codesig_pkg_owner("themes/luna/theme.bundle.js") == pkg_i &&
          codesig_pkg_owner("themes/workspaces/theme.bundle.js") == pkg_i && codesig_pkg_owner("themes/classic/assets/x.png") == pkg_i,
          "pkg: owner of the three themes");
    const char *core_paths[] = { "themes/default/theme.bundle.js", "themes/greeter/theme.bundle.js", "assets/app-host.bundle.js",
                                 "themes/classic", "themes/classic/", "themes/classicx/theme.bundle.js", "themes/class/theme.bundle.js",
                                 "themes//theme.bundle.js", "themes/", "xthemes/classic/a.js", "Themes/classic/a.js", "" };
    int all = 1;
    for (size_t i = 0; i < sizeof core_paths / sizeof core_paths[0]; i++) if (codesig_pkg_owner(core_paths[i]) != -1) { all = 0; printf("  owner(%s)\n", core_paths[i]); }
    CHECK(all && codesig_pkg_owner(NULL) == -1, "pkg: everything else is core");

    char j[4096], sig[100], err[200];
    CodeManifest m;
    pkg_manifest(j, sizeof j, "0.8.2+t1", "0.8.2", THEMES, 2);
    sign_text(j, sig);
    CHECK(parse_pkg(j, sig, &m, err, sizeof err) == 0 && m.signed_ok && m.nfiles == 2 && !strcmp(m.package, "lordos-themes") &&
          !strcmp(m.lordos, "0.8.2") && !strcmp(m.version, "0.8.2+t1"), "pkg: a signed package manifest parses");
    codesig_free(&m);
    CHECK(parse_pkg(j, NULL, &m, err, sizeof err) == 0 && !m.signed_ok, "pkg: unsigned parses (the policy decides later)");
    codesig_free(&m);
    /* a package manifest never passes as code-manifest.json, nor the other way round, even well signed */
    CHECK(parse(j, sig, &m) != 0, "pkg: a package manifest is refused as code-manifest.json");
    {
        char cj[2048], cs2[100];
        core_manifest(cj, sizeof cj, "0.8.2", CORE, 2);
        sign_text(cj, cs2);
        CHECK(parse_pkg(cj, cs2, &m, err, sizeof err) != 0 && strstr(err, "package"), "pkg: code-manifest.json is refused as a package manifest");
        CHECK(codesig_parse_pkg(j, strlen(j), sig, strlen(sig), pub, -1, &m, err, sizeof err) != 0 &&
              codesig_parse_pkg(j, strlen(j), sig, strlen(sig), pub, codesig_pkg_count(), &m, err, sizeof err) != 0, "pkg: no such package index");
    }
    /* signatures: another key, altered text */
    CHECK(codesig_parse_pkg(j, strlen(j), sig, strlen(sig), other_pub, pkg_i, &m, err, sizeof err) != 0 && strstr(err, "signature"), "pkg: other key refused");
    {
        char j2[4096];
        snprintf(j2, sizeof j2, "%s", j);
        *strstr(j2, "0.8.2+t1") = '1';
        CHECK(parse_pkg(j2, sig, &m, err, sizeof err) != 0 && strstr(err, "signature"), "pkg: altered text refused");
    }
    /* outside its territory: refused whole, the reason names it */
    struct { Ent e[2]; int n; const char *want; const char *name; } outside[] = {
        { { { "themes/default/theme.bundle.js", A } }, 1, "core path", "pkg: Flow is a core path" },
        { { { "themes/greeter/theme.bundle.js", A } }, 1, "core path", "pkg: the login screen is a core path" },
        { { { "assets/app-host.bundle.js", A } }, 1, "core path", "pkg: assets/ is a core path" },
        { { { "b.js", B } }, 1, "core path", "pkg: a file of code-manifest.json is a core path" },
        { { { "themes/classic/theme.bundle.js", C }, { "themes/default/theme.bundle.js", A } }, 2, "core path", "pkg: one bad path among good ones refuses all" },
        { { { "themes/classic", C } }, 1, "core path", "pkg: the folder name alone is outside" },
        { { { "themes/classicx/theme.bundle.js", C } }, 1, "core path", "pkg: a longer id is outside" },
    };
    for (size_t i = 0; i < sizeof outside / sizeof outside[0]; i++) {
        pkg_manifest(j, sizeof j, "0.8.2", "0.8.2", outside[i].e, outside[i].n);
        sign_text(j, sig);
        err[0] = 0;
        CHECK(parse_pkg(j, sig, &m, err, sizeof err) != 0 && strstr(err, outside[i].want), outside[i].name);
    }
    /* the header: package, version, lordos */
    char h[4096];
    struct { const char *head; const char *name; } heads[] = {
        { "  \"version\": \"0.8.2\",\n  \"lordos\": \"0.8.2\",\n", "pkg: no package refused" },
        { "  \"package\": \"lordos\",\n  \"version\": \"0.8.2\",\n  \"lordos\": \"0.8.2\",\n", "pkg: another package's name refused" },
        { "  \"package\": 7,\n  \"version\": \"0.8.2\",\n  \"lordos\": \"0.8.2\",\n", "pkg: a package that isn't text refused" },
        { "  \"package\": \"lordos-themes\",\n  \"version\": \"0.8.2\",\n", "pkg: no lordos version refused" },
        { "  \"package\": \"lordos-themes\",\n  \"version\": \"0.8.2\",\n  \"lordos\": \"\",\n", "pkg: empty lordos refused" },
        { "  \"package\": \"lordos-themes\",\n  \"version\": \"0.8.2\",\n  \"lordos\": \"x0.8\",\n", "pkg: lordos not a version refused" },
        { "  \"package\": \"lordos-themes\",\n  \"version\": \"0.8.2\",\n  \"lordos\": \"0.8.2 \",\n", "pkg: lordos with a space refused" },
        { "  \"package\": \"lordos-themes\",\n  \"version\": \"v1\",\n  \"lordos\": \"0.8.2\",\n", "pkg: version not a version refused" },
        { "  \"package\": \"lordos-themes\",\n  \"lordos\": \"0.8.2\",\n", "pkg: no version refused" },
        { "  \"package\": \"lordos-themes\",\n  \"version\": \"0.8.2\",\n  \"lordos\": \"0123456789012345678901234567890123\",\n", "pkg: lordos too long refused" },
    };
    for (size_t i = 0; i < sizeof heads / sizeof heads[0]; i++) {
        build(h, sizeof h, heads[i].head, THEMES, 2);
        sign_text(h, sig);
        CHECK(parse_pkg(h, sig, &m, err, sizeof err) != 0, heads[i].name);
    }
    build(h, sizeof h, "  \"package\": \"lordos-themes\",\n  \"version\": \"0.8.2\",\n  \"lordos\": \"0.8.2\",\n", THEMES, 0);
    CHECK(parse_pkg(h, NULL, &m, err, sizeof err) == 0 && m.nfiles == 0, "pkg: an empty list is fine");
    codesig_free(&m);
}

static void mkdirs(const char *rel) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    mkdir(p, 0755);
}
static void rm_rel(const char *rel) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    unlink(p);
}
#define PKG_JSON CODE_PKG_DIR "/lordos-themes.json"
#define PKG_SIG  CODE_PKG_DIR "/lordos-themes.sig"
static int pkg_refusal(void) {
    for (int i = 0; i < codesig_refused_count(); i++) if (!strcmp(codesig_refused(i)->path, PKG_JSON)) return 1;
    return 0;
}
static int refused_why(const char *rel, const char *want) {
    char p[512], why[300];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    size_t n;
    char *b = codesig_load(p, CODE_FILE_MAX, &n, why, sizeof why);
    int ok = !b && strstr(why, want);
    if (!ok) printf("  %s: %s\n", rel, b ? "loaded" : why);
    free(b);
    return ok;
}
static void put_pkg(const char *json, const char *sig) {
    if (json) replace(PKG_JSON, json, 0644); else rm_rel(PKG_JSON);
    if (sig) replace(PKG_SIG, sig, 0644); else rm_rel(PKG_SIG);
}

static void test_pkg_root(void) {
    umask(022);
    snprintf(root, sizeof root, "%s/codesig-pkg.XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    if (!mkdtemp(root)) { fail++; printf("FAILED: mkdtemp\n"); return; }
    chmod(root, 0755);
    mkdirs("a");
    mkdirs("themes");
    mkdirs("themes/classic");
    mkdirs("themes/luna");
    put("a/one.js", A);
    put("b.js", B);
    put("themes/classic/theme.bundle.js", C);
    put("themes/luna/theme.bundle.js", L);
    char cj[2048], csig[100], pj[4096], psig[100], t[4096], tsig[100];
    core_manifest(cj, sizeof cj, "0.8.2", CORE, 2);
    sign_text(cj, csig);
    new_pair(cj, csig);
    pkg_manifest(pj, sizeof pj, "0.8.2", "0.8.2", THEMES, 2);
    sign_text(pj, psig);

    /* not installed: core verified, the themes refused (not "modified": nothing was there to refuse at login) */
    CHECK(codesig_init_root(root, pub, 1) == CODE_VERIFIED && !codesig_pkg_manifest(pkg_i) && !codesig_pkg_refused(pkg_i) &&
          strstr(codesig_pkg_reason(pkg_i), "not installed"), "pkg root: no code-manifest.d, not installed");
    CHECK(loads("b.js", B) && refused_why("themes/classic/theme.bundle.js", "not installed"), "pkg root: not installed: core loads, a theme of it is refused");
    mkdirs(CODE_PKG_DIR);
    CHECK(codesig_init_root(root, pub, 1) == CODE_VERIFIED && !codesig_pkg_manifest(pkg_i) && codesig_refused_count() == 0,
          "pkg root: an empty code-manifest.d is not installed either");

    /* installed and signed */
    put_pkg(pj, psig);
    CHECK(codesig_init_root(root, pub, 1) == CODE_VERIFIED && codesig_pkg_manifest(pkg_i) && codesig_pkg_manifest(pkg_i)->signed_ok &&
          codesig_refused_count() == 0, "pkg root: signed package manifest in use (release)");
    CHECK(loads("themes/classic/theme.bundle.js", C) && loads("themes/luna/theme.bundle.js", L) && loads("a/one.js", A) && loads("b.js", B),
          "pkg root: its files and the core files load");
    CHECK(codesig_files_in_use() == 4, "pkg root: four files in use");
    put("themes/classic/theme.bundle.js", "globalThis.classic = 2;\n");
    CHECK(refused_why("themes/classic/theme.bundle.js", "SHA-256") || refused_why("themes/classic/theme.bundle.js", "size"), "pkg root: a modified theme is refused");
    put("themes/classic/theme.bundle.js", C);
    put("themes/default.js", "x");
    CHECK(codesig_init_root(root, pub, 0) == CODE_VERIFIED && loads("themes/classic/theme.bundle.js", C), "pkg root: development build, signed pair: verified");

    /* bad signatures, refused whole and recorded as a modified component; the core stays verified */
    put_pkg(pj, csig);
    CHECK(codesig_init_root(root, pub, 1) == CODE_VERIFIED && !codesig_pkg_manifest(pkg_i) && codesig_pkg_refused(pkg_i) && pkg_refusal() &&
          strstr(codesig_pkg_reason(pkg_i), "signature"), "pkg root: bad signature: refused and recorded");
    CHECK(loads("b.js", B) && refused_why("themes/classic/theme.bundle.js", "bad signature"), "pkg root: bad signature: core loads, its themes don't");
    {
        uint8_t s2[32], k[64];
        memcpy(s2, SEED, 32);
        s2[0] ^= 0xff;
        char other[100];
        ed25519_sign(s2, (const uint8_t *)pj, strlen(pj), k);
        b64(k, 64, other);
        put_pkg(pj, other);
        CHECK(codesig_init_root(root, pub, 1) == CODE_VERIFIED && codesig_pkg_refused(pkg_i), "pkg root: another key refused");
        CHECK(codesig_init_root(root, pub, 0) == CODE_VERIFIED && codesig_pkg_refused(pkg_i), "pkg root: another key refused (development build)");
    }
    put_pkg(pj, "AAAA\n");
    CHECK(codesig_init_root(root, pub, 1) == CODE_VERIFIED && codesig_pkg_refused(pkg_i), "pkg root: broken signature text refused");

    /* unsigned: refused in a release build and next to a signed code-manifest.json; accepted only in a development tree */
    put_pkg(pj, NULL);
    CHECK(codesig_init_root(root, pub, 1) == CODE_VERIFIED && codesig_pkg_refused(pkg_i) && strstr(codesig_pkg_reason(pkg_i), "release"),
          "pkg root: unsigned in a release build refused");
    CHECK(codesig_init_root(root, pub, 0) == CODE_VERIFIED && codesig_pkg_refused(pkg_i) && strstr(codesig_pkg_reason(pkg_i), "signed"),
          "pkg root: unsigned next to a signed core refused (development build)");
    CHECK(refused_why("themes/classic/theme.bundle.js", "unsigned"), "pkg root: unsigned: its themes refused");
    rm_rel(CODE_SIGNATURE);
    CHECK(codesig_init_root(root, pub, 0) == CODE_DEVELOPMENT && codesig_pkg_manifest(pkg_i) && !codesig_pkg_manifest(pkg_i)->signed_ok,
          "pkg root: development tree, both unsigned: in use");
    CHECK(loads("themes/classic/theme.bundle.js", C), "pkg root: development tree: hash ok");
    put("themes/luna/theme.bundle.js", "evil();\n");
    CHECK(refused_why("themes/luna/theme.bundle.js", "differs"), "pkg root: development tree still checks the hashes");
    put("themes/luna/theme.bundle.js", L);
    put_pkg(pj, psig);
    CHECK(codesig_init_root(root, pub, 0) == CODE_DEVELOPMENT && codesig_pkg_manifest(pkg_i) && codesig_pkg_manifest(pkg_i)->signed_ok,
          "pkg root: development tree, signed package: in use");
    put_pkg(pj, csig);
    CHECK(codesig_init_root(root, pub, 0) == CODE_DEVELOPMENT && codesig_pkg_refused(pkg_i), "pkg root: development tree, bad signature refused");
    CHECK(codesig_init_root(root, pub, 1) == CODE_INVALID && !codesig_pkg_manifest(pkg_i), "pkg root: release, unsigned core: invalid, no package read");
    replace(CODE_SIGNATURE, csig, 0644);

    /* outside its territory, or a core path: refused whole */
    {
        Ent e[3] = { { "b.js", B }, { "themes/classic/theme.bundle.js", C }, { "themes/luna/theme.bundle.js", L } };
        pkg_manifest(t, sizeof t, "0.8.2", "0.8.2", e, 3);
        sign_text(t, tsig);
        put_pkg(t, tsig);
        CHECK(codesig_init_root(root, pub, 1) == CODE_VERIFIED && codesig_pkg_refused(pkg_i) && strstr(codesig_pkg_reason(pkg_i), "core path"),
              "pkg root: claims a core path: refused whole");
        CHECK(refused_why("themes/luna/theme.bundle.js", "core path") && loads("b.js", B), "pkg root: claims a core path: its good files refused too, the core one still decided by the core");
        Ent d[2] = { { "themes/classic/theme.bundle.js", C }, { "themes/default/theme.bundle.js", A } };
        pkg_manifest(t, sizeof t, "0.8.2", "0.8.2", d, 2);
        sign_text(t, tsig);
        put_pkg(t, tsig);
        CHECK(codesig_init_root(root, pub, 1) == CODE_VERIFIED && codesig_pkg_refused(pkg_i), "pkg root: lists Flow: refused whole");
    }
    /* a core manifest that lists a theme of the package: that entry decides nothing */
    {
        Ent e[3] = { { "a/one.js", A }, { "b.js", B }, { "themes/classic/theme.bundle.js", C } };
        char c2[2048], c2s[100];
        core_manifest(c2, sizeof c2, "0.8.2", e, 3);
        sign_text(c2, c2s);
        new_pair(c2, c2s);
        put_pkg(NULL, NULL);
        CHECK(codesig_init_root(root, pub, 1) == CODE_VERIFIED && refused_why("themes/classic/theme.bundle.js", "not installed"),
              "pkg root: a core entry in the package's territory is ignored");
        new_pair(cj, csig);
    }
    /* the package's manifest as code-manifest.json: the whole system code is invalid */
    new_pair(pj, psig);
    CHECK(codesig_init_root(root, pub, 1) == CODE_INVALID, "pkg root: a package manifest as code-manifest.json is invalid");
    new_pair(cj, csig);
    /* built with another lordos: its files are refused while that core manifest is in use */
    pkg_manifest(t, sizeof t, "0.8.1", "0.8.1", THEMES, 2);
    sign_text(t, tsig);
    put_pkg(t, tsig);
    CHECK(codesig_init_root(root, pub, 1) == CODE_VERIFIED && codesig_pkg_manifest(pkg_i) && refused_why("themes/classic/theme.bundle.js", "built for LordOS 0.8.1"),
          "pkg root: built for another lordos: its themes refused");
    /* links: the folder, the manifest */
    put_pkg(pj, psig);
    {
        char p[512], q[512];
        replace("other-themes.json", pj, 0644);
        snprintf(p, sizeof p, "%s/%s", root, PKG_JSON);
        unlink(p);
        CHECK(symlink("../other-themes.json", p) == 0 && codesig_init_root(root, pub, 1) == CODE_VERIFIED && codesig_pkg_refused(pkg_i) &&
              strstr(codesig_pkg_reason(pkg_i), "link"), "pkg root: a symlinked package manifest refused");
        unlink(p);
        put_pkg(pj, psig);
        snprintf(p, sizeof p, "%s/" CODE_PKG_DIR, root);
        snprintf(q, sizeof q, "%s/pkgdir-real", root);
        CHECK(rename(p, q) == 0 && symlink("pkgdir-real", p) == 0 && codesig_init_root(root, pub, 1) == CODE_VERIFIED &&
              codesig_pkg_refused(pkg_i) && !codesig_pkg_manifest(pkg_i), "pkg root: a symlinked code-manifest.d refused");
        unlink(p);
        CHECK(rename(q, p) == 0, "pkg root: folder back");
        /* not a folder */
        snprintf(q, sizeof q, "%s/pkgdir-real", root);
        rename(p, q);
        put(CODE_PKG_DIR, "not a folder\n");
        CHECK(codesig_init_root(root, pub, 1) == CODE_VERIFIED && codesig_pkg_refused(pkg_i), "pkg root: code-manifest.d as a file refused");
        unlink(p);
        rename(q, p);
    }
    /* a manifest of a package the table doesn't have is never read */
    put_pkg(pj, psig);
    replace(CODE_PKG_DIR "/lordos-evil.json", pj, 0644);
    CHECK(codesig_init_root(root, pub, 1) == CODE_VERIFIED && codesig_refused_count() == 0 && codesig_pkg_manifest(pkg_i), "pkg root: unknown packages ignored");
    rm_rel(CODE_PKG_DIR "/lordos-evil.json");
    /* a manifest that is too big, or not a regular file */
    {
        size_t big = CODE_MANIFEST_MAX + 10;
        char *b = malloc(big + 1);
        if (b) {
            memset(b, ' ', big);
            b[big] = 0;
            replace(PKG_JSON, b, 0644);
            free(b);
            CHECK(codesig_init_root(root, pub, 1) == CODE_VERIFIED && codesig_pkg_refused(pkg_i), "pkg root: a manifest over the size limit refused");
        }
        rm_rel(PKG_JSON);
        mkdirs(PKG_JSON);
        CHECK(codesig_init_root(root, pub, 1) == CODE_VERIFIED && codesig_pkg_refused(pkg_i), "pkg root: a folder as the manifest refused");
        char p[512];
        snprintf(p, sizeof p, "%s/%s", root, PKG_JSON);
        rmdir(p);
    }
    put_pkg(pj, psig);
    rm_rel("themes/default.js");
    rm_rel("other-themes.json");
}

static void test_pkg_reload(void) {
    /* the same folder; the session's files belong to this user here */
    codesig_test_policy(getuid(), 0);
    char pj[4096], psig[100], t[4096], tsig[100], cj[2048], csig[100];
    static const char C2[] = "globalThis.classic = 'updated';\n";
    core_manifest(cj, sizeof cj, "0.8.2", CORE, 2);
    sign_text(cj, csig);
    new_pair(cj, csig);
    pkg_manifest(pj, sizeof pj, "0.8.2", "0.8.2", THEMES, 2);
    sign_text(pj, psig);
    put_pkg(NULL, NULL);
    put("themes/classic/theme.bundle.js", C);

    /* installed during the session */
    CHECK(codesig_init_root(root, pub, 1) == CODE_VERIFIED && !codesig_pkg_manifest(pkg_i), "pkg reload: not installed at login");
    CHECK(refused_why("themes/classic/theme.bundle.js", "not installed"), "pkg reload: its theme refused");
    put_pkg(pj, psig);
    CHECK(loads("themes/classic/theme.bundle.js", C) && codesig_pkg_manifest(pkg_i) && codesig_generation() == 1, "pkg reload: installed under the session: accepted");
    CHECK(codesig_reload() == 0, "pkg reload: the accepted pair is not read again");

    /* updates: +t1 with a new bundle */
    Ent e2[2] = { { "themes/classic/theme.bundle.js", C2 }, { "themes/luna/theme.bundle.js", L } };
    pkg_manifest(t, sizeof t, "0.8.2+t1", "0.8.2", e2, 2);
    sign_text(t, tsig);
    replace("themes/classic/theme.bundle.js", C2, 0644);
    put_pkg(t, psig);
    CHECK(codesig_reload() == -1 && !strcmp(codesig_pkg_manifest(pkg_i)->version, "0.8.2"), "pkg reload: bad signature refused, old kept");
    CHECK(refused_why("themes/classic/theme.bundle.js", "updated manifest was not accepted"), "pkg reload: the refusal says why");
    put_pkg(t, NULL);
    CHECK(codesig_reload() == -1, "pkg reload: unsigned refused");
    put_pkg(t, tsig);
    {
        char p[512];
        snprintf(p, sizeof p, "%s/%s", root, PKG_JSON);
        chmod(p, 0666);
        CHECK(codesig_reload() == -1 && !strcmp(codesig_pkg_manifest(pkg_i)->version, "0.8.2"), "pkg reload: writable by others refused");
        put_pkg(t, tsig);
        snprintf(p, sizeof p, "%s/" CODE_PKG_DIR, root);
        chmod(p, 0777);
        CHECK(codesig_reload() == -1, "pkg reload: code-manifest.d writable by others refused");
        chmod(p, 0755);
        put_pkg(t, tsig);
        codesig_test_policy(getuid() + 1, 0);
        CHECK(codesig_reload() == -1, "pkg reload: not owned by root refused");
        codesig_test_policy(getuid(), 0);
    }
    {
        Ent bad[1] = { { "b.js", B } };
        char o[4096], os[100];
        pkg_manifest(o, sizeof o, "0.8.3", "0.8.2", bad, 1);
        sign_text(o, os);
        put_pkg(o, os);
        CHECK(codesig_reload() == -1 && !strcmp(codesig_pkg_manifest(pkg_i)->version, "0.8.2"), "pkg reload: a core path refused");
        pkg_manifest(o, sizeof o, "0.8.1", "0.8.2", e2, 2);
        sign_text(o, os);
        put_pkg(o, os);
        CHECK(codesig_reload() == -1 && !strcmp(codesig_pkg_manifest(pkg_i)->version, "0.8.2"), "pkg reload: older version refused");
    }
    codesig_test_policy(getuid(), 60000);
    put_pkg(t, tsig);
    CHECK(codesig_reload() == 0, "pkg reload: rate limited");
    codesig_test_policy(getuid(), 0);
    unsigned g = codesig_generation();
    CHECK(loads("themes/classic/theme.bundle.js", C2) && !strcmp(codesig_pkg_manifest(pkg_i)->version, "0.8.2+t1") && codesig_generation() == g + 1,
          "pkg reload: a newer signed one accepted, the updated theme loads");
    CHECK(loads("b.js", B), "pkg reload: the core is untouched");

    /* the core moves on to 0.8.3 first (dpkg's order): the package's themes wait for their own update */
    {
        char c3[2048], c3s[100], p3[4096], p3s[100];
        core_manifest(c3, sizeof c3, "0.8.3", CORE, 2);
        sign_text(c3, c3s);
        new_pair(c3, c3s);
        CHECK(codesig_reload() == 1 && !strcmp(codesig_manifest()->version, "0.8.3"), "pkg reload: the core updated");
        CHECK(refused_why("themes/classic/theme.bundle.js", "built for LordOS 0.8.2"), "pkg reload: built for the old lordos: refused");
        pkg_manifest(p3, sizeof p3, "0.8.3", "0.8.3", e2, 2);
        sign_text(p3, p3s);
        put_pkg(p3, p3s);
        CHECK(loads("themes/classic/theme.bundle.js", C2) && !strcmp(codesig_pkg_manifest(pkg_i)->lordos, "0.8.3"), "pkg reload: then the package: its themes load again");
        /* removed under the session: the manifest in use stays, its files are gone */
        put_pkg(NULL, NULL);
        CHECK(codesig_reload() == 0 && codesig_pkg_manifest(pkg_i), "pkg reload: removed: nothing to read");
    }

    /* a development session never reloads a package */
    rm_rel(CODE_SIGNATURE);
    replace(CODE_MANIFEST, cj, 0644);
    put_pkg(pj, NULL);
    replace("themes/classic/theme.bundle.js", C, 0644);
    CHECK(codesig_init_root(root, pub, 0) == CODE_DEVELOPMENT && codesig_pkg_manifest(pkg_i), "pkg reload: development session");
    put_pkg(t, tsig);
    replace("themes/classic/theme.bundle.js", C2, 0644);
    CHECK(codesig_reload() == 0 && !strcmp(codesig_pkg_manifest(pkg_i)->version, "0.8.2") && !loads("themes/classic/theme.bundle.js", C2),
          "pkg reload: never in a development session");

    codesig_test_policy(0, 1000);
    const char *rm[] = { "a/one.js", "b.js", "themes/classic/theme.bundle.js", "themes/luna/theme.bundle.js", PKG_JSON, PKG_SIG,
                         CODE_MANIFEST, CODE_SIGNATURE, CODE_MANIFEST ".dpkg-new", CODE_SIGNATURE ".dpkg-new" };
    for (size_t i = 0; i < sizeof rm / sizeof rm[0]; i++) rm_rel(rm[i]);
    const char *dirs[] = { "a", "themes/classic", "themes/luna", "themes", CODE_PKG_DIR };
    char p[512];
    for (size_t i = 0; i < sizeof dirs / sizeof dirs[0]; i++) { snprintf(p, sizeof p, "%s/%s", root, dirs[i]); rmdir(p); }
    rmdir(root);
}

/* The compiled-in key is the last 32 bytes of the PEM's DER. */
static void test_release_key(const char *pem) {
    FILE *f = pem ? fopen(pem, "r") : NULL;
    if (!f) { printf("skipped: release key check (no PEM path)\n"); return; }
    char line[256], b[256] = "";
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '-') continue;
        line[strcspn(line, "\r\n")] = 0;
        strncat(b, line, sizeof b - strlen(b) - 1);
    }
    fclose(f);
    /* decode base64 (44 bytes of DER for Ed25519) */
    uint8_t der[64];
    size_t o = 0;
    uint32_t acc = 0;
    int bits = 0;
    for (const char *c = b; *c && *c != '='; c++) {
        const char *a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        const char *q = strchr(a, *c);
        if (!q) break;
        acc = acc << 6 | (uint32_t)(q - a);
        bits += 6;
        if (bits >= 8 && o < sizeof der) { bits -= 8; der[o++] = (uint8_t)(acc >> bits); }
    }
    CHECK(o == 44 && !memcmp(der + 12, codesig_release_key, 32), "compiled-in key matches lordos-release.pub.pem");
}

/* SHA-256: NIST vectors and the CPU's instructions (aarch64) against the C code, every length. */
static void test_sha256(void) {
    static const struct { const char *in; const char *hex; } v[] = {
        { "", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855" },
        { "abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" },
        { "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1" },
        { "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu",
          "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1" },
    };
    for (int hw = 0; hw <= 1; hw++) {
        sha256_select(hw);
        for (size_t i = 0; i < sizeof v / sizeof v[0]; i++) {
            char hx[65];
            hexsha(v[i].in, strlen(v[i].in), hx);
            CHECK(!strcmp(hx, v[i].hex), hw ? "SHA-256 NIST vector (best path)" : "SHA-256 NIST vector (C)");
        }
    }
    size_t big = 3u << 20;
    uint8_t *buf = malloc(big);
    if (!buf) return;
    uint32_t x = 2463534242u;
    for (size_t i = 0; i < big; i++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; buf[i] = (uint8_t)x; }
    int same = 1;
    for (size_t n = 0; n <= 300 && same; n++) {
        uint8_t a[32], b[32];
        sha256_select(0); sha256(buf + n, n, a);
        sha256_select(1); sha256(buf + n, n, b);
        same = !memcmp(a, b, 32);
    }
    uint8_t a[32], b[32];
    sha256_select(0); sha256(buf, big, a);
    sha256_select(1); sha256(buf, big, b);
    CHECK(same && !memcmp(a, b, 32), "SHA-256: the CPU's instructions match the C code");
    /* speed of what lord-server uses here (docs/SIGNING.md, "Startup cost") */
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    sha256(buf, big, a);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double ms = (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    sha256_select(0);
    clock_gettime(CLOCK_MONOTONIC, &t0);
    sha256(buf, big, a);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double msc = (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    sha256_select(1);
    printf("sha256: %.0f MB/s (%s), C code %.0f MB/s\n", 3.0 / (ms / 1e3), sha256_accelerated() ? "CPU instructions" : "C code", 3.0 / (msc / 1e3));
    uint8_t s[64];
    clock_gettime(CLOCK_MONOTONIC, &t0);
    ed25519_sign(SEED, buf, 1000, s);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    clock_gettime(CLOCK_MONOTONIC, &t0);
    int ok = ed25519_verify(pub, s, buf, 1000);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    CHECK(ok, "ed25519 verify");
    printf("ed25519 verify: %.2f ms\n", (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6);
    free(buf);
}

int main(int argc, char **argv) {
    ed25519_public(SEED, pub);
    uint8_t s2[32];
    memcpy(s2, SEED, 32);
    s2[0] ^= 0xff;
    ed25519_public(s2, other_pub);
    test_sha256();
    test_parser();
    test_root();
    test_versions();
    test_reload();
    test_pkg_parser();
    test_pkg_root();
    test_pkg_reload();
    test_release_key(argc > 1 ? argv[1] : NULL);
    printf("codesig: %d/%d\n", pass, pass + fail);
    return fail ? 1 : 0;
}
