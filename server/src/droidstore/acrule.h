/* acrule.h — the Store's "Comerciales" origin: the latest-version rule's closed regex dialect (approved by the maintainer on
 * 2026-12-08, exceptions C3/C4; LordOS-bridge docs/proto/store-commercial-design.md §2.1, its reference checker
 * commercial-tools/rulecheck.py). Pure, no I/O, no library: shared by lord-fetch (which applies a rule to a vendor's page
 * and gives back only the capture) and lord-server (which checks every rule of the signed list again before asking).
 *
 * The dialect: printable ASCII literals; `\` + one of . ( ) [ ] { } ? ^ $ / - ; `\1` (the capture, after it closed);
 * `[…]` classes of literals and ranges (no negation, not empty); `{n}` or `{m,n}` with n ≤ 64 and `?` after a literal,
 * a class or a `(?:…)` group (never twice in a row, never on the capture, an anchor, `\1` or the placeholder); exactly
 * one capture `(…)`; `(?:…)`; `^` and `$` (the start and the end of the text); and, in a second step only, the
 * placeholder `{{1}}`, which matches the first step's capture literally (compiled as a node of its own, so no capture
 * text is ever parsed as a pattern). No unescaped `.`, `*`, `+`, `|`, no lookaround, no other escape. At most AC_RE_MAX
 * bytes, AC_RE_NODES nodes, AC_RE_DEPTH nested groups.
 *
 * Stricter than rulecheck.py on purpose (each refused there or meaningless): a quantifier on the capture group, a
 * quantifier after a quantifier (Python's lazy `{m,n}?`), `[^…]`, `[]`, `\1` before the capture closed, a byte outside
 * printable ASCII. None of the draft's 28 rules uses one.
 *
 * Matching: leftmost-first with greedy quantifiers and backtracking, as Python's re.search (the first match wins), on a
 * text of a given length (it may hold NUL bytes). Bounded: a step budget (AC_RE_STEPS) and a recursion depth
 * (AC_RE_RECURSION); running out of either is "no match" (fail closed), never a guess. */
#ifndef LORD_DROIDSTORE_ACRULE_H
#define LORD_DROIDSTORE_ACRULE_H

#include <stddef.h>
#include <stdint.h>

#define AC_RE_MAX 400
#define AC_RE_NODES 400
#define AC_RE_DEPTH 4
#define AC_RE_CLASSES 32
#define AC_RE_REP_MAX 64
#define AC_RE_STEPS 20000000L
#define AC_RE_RECURSION 4000
#define AC_CAPTURE_MAX 80

typedef struct {
    uint8_t kind, lo, hi, cap;     /* kind: see acrule.c; lo..hi the repeat; cap 1 for the capture group */
    uint16_t a, len;               /* a literal byte, a class index, or (a group) how many nodes follow inside it */
} AcNode;

typedef struct {
    AcNode n[AC_RE_NODES];
    int nn;
    uint8_t cls[AC_RE_CLASSES][32];
    int ncls;
    int has_ph;                    /* uses {{1}} */
} AcRe;

/* Compiles pattern (NUL-terminated) into re. allow_ph: {{1}} is allowed (a second step). 0 ok, else -1 with why. */
int ac_re_compile(const char *pattern, int allow_ph, AcRe *re, char *why, size_t why_n);

/* The first match of re in text[0..n): 1 with the capture's offset and length (*cap_off, *cap_len), 0 no match (or a
 * budget ran out). cap1: the first step's capture for {{1}} (NULL when re has none; a pattern with {{1}} and no cap1
 * never matches). */
int ac_re_match(const AcRe *re, const char *text, size_t n, const char *cap1, size_t *cap_off, size_t *cap_len);

/* A capture LordOS takes: 1..AC_CAPTURE_MAX bytes of [A-Za-z0-9._()+-], never "." and never containing "..", so it can't
 * name another folder once it is put into a path. 1 ok. */
int ac_capture_ok(const char *s, size_t n);

/* a path FQ_ACOMM may ask for: "/" then printable ASCII without space, '#' or '\\', ≤ AC_PATH_MAX (1024), no "." or ".."
 * segment and no "%2e"/"%2f"/"%5c" (any case) */
int ac_path_ok(const char *p);
/* a host name the list may name: lowercase DNS labels of [a-z0-9-] (no leading or trailing '-'), at least two, the last
 * of letters only (2..63, as the list tool's HOST_RE), ≤ 253; no port, no user, no address (not even "0x7f.1") */
int ac_host_ok(const char *h);
#define AC_PATH_MAX 1024
#define AC_HOST_MAX 253

#endif
