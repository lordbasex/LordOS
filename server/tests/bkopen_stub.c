/* bkopen_stub.c — bkopen.h for the tests of backup.c that have no key set and no lord-vault: there is none, and none can be asked for. The ones with the real
 * thing are tests/bkopen_test.c and tests/backup_keys_test.c. */
#include "../src/backup/bkopen.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

void    bko_start(const char *home, const char *computer, void (*news)(void)) { (void)home; (void)computer; (void)news; }
void    bko_lock(void) { }
char   *bko_sets_json(void) { return strdup("[]"); }
int     bko_is(const char *hex) { (void)hex; return 0; }
int     bko_is_open(const char *hex) { (void)hex; return 0; }
int     bko_unread(const char *hex) { (void)hex; return 0; }
BkoUse *bko_use(const char *hex, const char *job, const char *state, int open) { (void)hex; (void)job; (void)state; (void)open; errno = ENOENT; return NULL; }
void    bko_done(BkoUse *u) { (void)u; }
int     bko_put(const char *hex, int dir, int *others) { (void)hex; (void)dir; (void)others; errno = ENOENT; return -1; }
int     bko_outside(const char *hex) { (void)hex; return 0; }
int     bko_pick(const char *hex, const BkfSet *v, int n, int *replaced) { (void)hex; (void)v; (void)n; *replaced = 0; return 0; }
int     bko_look(const char *hex, const BkfSet *v, int n, int *later, int *doubt) { (void)hex; (void)v; (void)n; *later = *doubt = -1; return 0; }
int     bko_sha(const char *hex, uint8_t sha[32]) { (void)hex; (void)sha; return -1; }
int     bko_ask(const BkoAsk *a) { (void)a; errno = EIO; return -1; }
int     bko_noted(int id) { (void)id; return -1; }
void    bko_cancel(int id) { (void)id; }
char   *bko_op_json(void) { return strdup("null"); }
int      bko_accept(int id) { (void)id; return -1; }
unsigned bko_from_terminal(void) { return 0; }
void     bko_told(unsigned n) { (void)n; }
void    bko_places(int (*fn)(char (*out)[4096], int max)) { (void)fn; }
int     bko_where(const char *folder) { (void)folder; return 0; }
