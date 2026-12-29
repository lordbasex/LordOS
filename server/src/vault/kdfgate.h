/* kdfgate.h — the one gate every key derivation of lord-vault goes through (docs/PASSWORDS-KDBX.md 3.6): the turn, then the
 * memory, then the work. A file says how much memory its derivation takes, and somebody else may have made it: several at once,
 * or one on a computer with little left, would leave the desktop without memory.
 *   Around the work, and around nothing else: a derivation inside another's gate would wait for itself.
 *       const char *no = kdf_enter(kib, passes);  if (no) return …;  void *w = sm_alloc(…); …  kdf_leave();
 * With no gate set (the tests of one file) both do nothing. Weak: each file that includes this may be linked alone. */
#ifndef LORD_VAULT_KDFGATE_H
#define LORD_VAULT_KDFGATE_H
#include <stdint.h>

/* enter: NULL, go on; or why not: "kdf-memory" (more than lord-vault may ever have), "kdf-free" (more than is free now), and then
 * leave isn't called. kib 0: AES-KDF, passes are its rounds */
typedef struct { const char *(*enter)(uint64_t kib, uint64_t passes); void (*leave)(void); } KdfGate;
__attribute__((weak)) const KdfGate *kdf_gate;
static inline const char *kdf_enter(uint64_t kib, uint64_t passes) { return kdf_gate ? kdf_gate->enter(kib, passes) : 0; }
static inline void kdf_leave(void) { if (kdf_gate) kdf_gate->leave(); }

/* ---- lord-vault's (kdfgate.c) ---- */
#define KG_MAX_MB 1536                       /* what lord-vault may have in all; a ceiling, not a reserve */
#define KG_SELF_MB 96                        /* of that, for itself */
#define KG_ALWAYS_KIB (128u * 1024)          /* up to this it is always tried */
#define KG_HEAVY_KIB (256u * 1024)           /* over either, a file "asks for a lot": it is said before, and its saves use the key again (kdbxw.h) */
#define KG_HEAVY_WORK (4ull << 20)           /* KiB x passes */
#define KG_HEAVY_ROUNDS 600000000ull         /* AES-KDF */
static inline int kg_heavy(uint64_t kib, uint64_t passes) { return kib ? kib > KG_HEAVY_KIB || passes > KG_HEAVY_WORK / kib : passes > KG_HEAVY_ROUNDS; }

/* turn: the file whose lock is the turn (-1: none). mem: /proc/meminfo, open, read again each time (-1: none). tell: an event to
 * the windows; only from the thread that calls this. */
void kg_init(int turn, int mem, void (*tell)(const char *json));
/* A request begins: nothing has been refused yet. kg_why: what the gate refused since, in the main thread, or NULL */
void kg_begin(void);
const char *kg_why(void);
void kg_numbers(uint64_t *asks_mb, long *free_mb);      /* of that refusal; free_mb -1: not known */
int  kg_room(uint64_t kib);                             /* whether it would go in now (no turn taken) */
double kg_seconds(uint64_t kib, uint64_t passes);       /* about how long it takes here */
void kg_background(void);                               /* this thread's work isn't awaited: refused rather than kept waiting */
#endif
