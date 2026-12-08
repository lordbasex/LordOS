/* (LordOS copy of LordOS-bridge store/fdroid/json.h, d37c4d9; keep the two in step.) */
/* json.h — a strict JSON (RFC 8259) reader for hostile input, without a tree: json_validate checks the whole text
 * once (grammar, UTF-8, escapes, depth, size), then cursors walk it in place. Nothing is allocated. Walking functions
 * may only be used on text json_validate accepted; they still never read past the end. */
#ifndef LB_JSON_H
#define LB_JSON_H

#include <stddef.h>

#define JSON_DEPTH_MAX 64

typedef struct { const char *p, *end; } JVal;         /* p: first byte of a value; end: end of the whole text */
typedef struct { const char *p, *end; int n; } JIter;

/* 0 if s[0..n) is one JSON value (white space around it allowed), else -1 with why. */
int json_validate(const char *s, size_t n, char *why, size_t why_n);
/* the top value of validated text */
JVal json_root(const char *s, size_t n);

/* '{', '[', '"', 'n' (number), 't', 'f' or 'z' (null) */
char jtype(JVal v);

int jobj_begin(JVal v, JIter *it);                     /* 0, or -1 when v isn't an object */
int jobj_next(JIter *it, JVal *key, JVal *val);        /* 1 a member, 0 the end */
int jarr_begin(JVal v, JIter *it);
int jarr_next(JIter *it, JVal *val);

/* 1 if the string key (decoded) equals lit */
int jkey_eq(JVal key, const char *lit);
/* One pass over an object: outs[i] (p NULL when absent) for keys[i]. → 0, or -1 when v isn't an object or one of
 * the keys appears twice (an ambiguous document is refused, not guessed). */
int jobj_pick(JVal v, const char *const *keys, int nkeys, JVal *outs);
/* a string decoded to UTF-8 into out (cap bytes, 0-terminated). → its length, -1 not a string, too long, or holding
 * \u0000 or a lone surrogate. */
long jstr(JVal v, char *out, size_t cap);
/* an integer without fraction or exponent, within ±2^53. → 0 or -1 */
int jint(JVal v, long long *x);

#endif
