/* mailxjobs.h — lord-server's jobs for Mail stage 7's two closed verbs (approved by the maintainer on 2026-11-30;
 * sec/brokermail.c for the isolated Mail, ui/js_mail.c for Mail in the session; the pure core is mailx.h):
 *
 *   cloud link   one file Mail holds → a folder of a cloud account the person chose (copied with mx_copy_into into that
 *                account's own mount, cloud_mail_target), then its public link (cloud_link). The answer carries only
 *                {url, expires}.
 *   local search meeting prep: lf_search over the home folder, every path vetted by fsops_allowed/fsops_protected; the
 *                hits are shown to the person by the session itself, and Mail gets {hits: [{name, excerpt}]} of the
 *                ticked ones only.
 *
 * Each job runs on its own thread and is taken by the owner that started it (a broker connection, or the session).
 * At most MX_JOBS at a time, two cloud links and one search per owner. */
#ifndef LORD_MAILXJOBS_H
#define LORD_MAILXJOBS_H

#include <stddef.h>

#define MX_JOBS 8
#define MX_OWNER_SESSION 100000    /* Mail running in the session (js_mail.c); broker connections are conn + 1 */

/* src: a read-only regular file (taken: closed by the job). acct/folder/name/expire as the person chose them. A job id,
 * or -1 with code (a short code: cloud.*, badFolder, badFile, tooLarge, busy) */
int   mailx_cloud_start(int owner, int src, const char *acct, const char *folder, const char *name, const char *expire, char *code, size_t cn);
#define MX_SEARCH_GAP 3            /* seconds between two searches of one owner */
/* the search's hits never go to its owner: lord-server shows them in the session's own sheet (the "mailpick" shell event,
 * sdk/mailpick.jsx; announced by the owner's first mailx_take, on the main thread) and answers only what the person
 * ticked there: {"hits":[{name, excerpt}]}; {"hits":[],"cancelled":true} when the sheet is cancelled, nothing is ticked,
 * nobody answers in ten minutes or the owner goes away. One search and sheet per owner at a time */
int   mailx_search_start(int owner, const char *q, char *code, size_t cn);
void  mailx_pick_resolve(int id, const int *idx, int n, int cancelled);   /* the session's sheet only (js_mail.c) */
/* NULL while the job runs; then its JSON once ({"url","expires"} | {"hits":[…]} | {"error"}); {"error":"unknown"} for
 * an id this owner doesn't have */
char *mailx_take(int owner, int id);
void  mailx_drop_owner(int owner); /* the connection closed: its jobs' answers are dropped */
char *mailx_cloud_accounts(void);  /* [{name, links}] */
void  mailx_init(void);            /* once: claims cloud_link's replies */

#endif
