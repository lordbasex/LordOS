/* mailsigc.h — lord-server starting lord-mailsig for one signature check (mailsigc.c, mailsigp.h). */
#ifndef LORD_MAIL_MAILSIGC_H
#define LORD_MAIL_MAILSIGC_H

#include "mailsigp.h"

#include <stddef.h>
#include <stdint.h>

/* <lord-server's folder>/lord-mailsig, owned by root or by us and not writable by others; 0 ok */
int mailsig_helper_path(char *out, size_t cap);
/* One check (blocks up to 20 s: call it off the main loop). data_fd, sig_fd (detached) and keys_fd (pgp; -1 none) are
 * sealed memfds from lord-maild; they are read from the start and not closed here. 0 with *ans read strictly, or -1 with
 * an error answer. from: the message's From address (anything that is not a plain address is sent as "-"). *content_fd (optional) gets a sealed memfd with an opaque S/MIME message's content when the
 * signature was intact, or a clearsigned text exactly as verified when it is valid, else -1. */
int mailsig_run(const char *helper, int kind, int mode, int64_t now, const char *from, int data_fd, int sig_fd, int keys_fd,
                MailSigAnswer *ans, int *content_fd);
/* the same with another set of certificate authorities than the system's (ca_fd, PEM; the tests) */
int mailsig_run_ca(const char *helper, int kind, int mode, int64_t now, const char *from, int data_fd, int sig_fd, int keys_fd, int ca_fd,
                   MailSigAnswer *ans, int *content_fd);

#endif
