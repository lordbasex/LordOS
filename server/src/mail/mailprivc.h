/* mailprivc.h — lord-server starting lord-mailpriv for one job (mailprivc.c, mailprivp.h, docs/MAIL-SIGN-ENCRYPT.md). */
#ifndef LORD_MAIL_MAILPRIVC_H
#define LORD_MAIL_MAILPRIVC_H

#include "mailprivp.h"

#include <stddef.h>
#include <stdint.h>

/* the descriptors of a job (-1: none, the helper gets an empty one). They are read by the helper only, never here, and
 * are not closed here. key and pass are pipes lord-vault writes; in, keys and args memfds or a file (read-only). */
typedef struct { int key, in, pass, keys, args; } MailPrivFds;

/* <lord-server's folder>/lord-mailpriv, owned by root or by us and not writable by others; 0 ok */
int mailpriv_helper_path(char *out, size_t cap);
/* One job (blocks up to 40 s: call it off the main loop). 0 with *ans read strictly (it may be an error answer), -1 when
 * the helper could not run or said nothing well-formed (ans: error "helper"). *out1 / *out2 (optional) get sealed memfds
 * of its fd 5 / fd 9 output when the answer is not an error, else -1. */
int mailpriv_run(const char *helper, int job, int64_t now, const MailPrivFds *fds, MailPrivAnswer *ans, int *out1, int *out2);

#endif
