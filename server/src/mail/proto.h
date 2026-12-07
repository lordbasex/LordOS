/* proto.h — channel between lord-server and lord-maild (see docs/MAIL.md).
 *
 * The same framing as lord-doc (doc/wire.h): a SOCK_SEQPACKET socketpair on fd 3, each message a
 * DocHdr + JSON (+ up to DOC_MAX_FDS-1 descriptors via SCM_RIGHTS; large JSON goes in a sealed
 * memfd). Requests carry an id; replies use the same id; events use id 0.
 *
 * lord-maild has no way to open a socket (seccomp). To reach a server it sends MR_CONNECT
 * {"host","port"}; lord-server answers MQ_SOCK with a connected TCP socket, but only if that
 * endpoint is one of the configured accounts (or a remote-image host the user just allowed). */
#ifndef LORD_MAIL_PROTO_H
#define LORD_MAIL_PROTO_H

/* lord-server → lord-maild */
enum {
    MQ_INIT = 1,        /* {"config":{…},"zone":"Europe/Madrid","lang":"es"} + fd of the cache folder */
    MQ_REQ,             /* {"op":…} (+ fds of files to attach / photos) */
    MQ_SOCK,            /* reply to MR_CONNECT: 1 fd, or {"error":"denied"|"dns"|"connect"} */
    MQ_CONFIG,          /* the accounts file changed: {"config":{…}} */
    /* (Microsoft sign-in, docs/MAIL.md "OAuth") built by lord-server's C code only, never from a JS request: */
    MQ_OAUTH,           /* {"acct","code","verifier","redirect"}: exchange this authorization code (mail/mailoauth.c) */
    MQ_TOKEN,           /* {"acct","refresh"} the refresh token read from the keyring, or {"acct","keyring":"none"|"locked"|"missing"|"error"} */
    MQ_SIGRES,          /* reply to MR_SIGCHECK: {"status","kind","id","email","reason"} (mailsigp.h), read strictly by lord-server */
    MQ_CRYPTORES,       /* reply to MR_CRYPTO: {"ans":{…}} (mailprivp.h, read strictly by lord-server) or {"keys":[…]} / {"pub":…}
                         * / {"error":…}, + the job's output as a sealed memfd */
    MQ_IMPORTRES,       /* reply to MR_IMPORT: {"count","skipped","next","done"} or {"error"} (mailimpp.h, read strictly by
                         * lord-server) + a sealed memfd of frames */
    MQ_CACHEKEY,        /* the cache key that could not come with MQ_INIT (the keyring was locked or not answering yet):
                         * {} + the key's sealed memfd, or {"cacheKey":"none"}; from lord-server's own code only, and
                         * taken only by a lord-maild whose cache is still locked */
};

/* lord-maild → lord-server */
enum {
    MR_DONE = 1,        /* request finished: JSON result */
    MR_ERR,             /* request failed: {"error":"code","detail":"…"} */
    MR_EVT,             /* event (id 0): {"ev":"new"|"sync"|"changed"|"need-auth"|"cert"|"error"|…} */
    MR_CONNECT,         /* {"host","port"}: please connect me (id = connect id) */
    MR_IMG,             /* request finished with an image: {"w","h"} + sealed memfd of w*h ARGB32 */
    /* consumed by lord-server's C code, never forwarded to JS: */
    MR_NEED_TOKEN,      /* {"acct"}: read this OAuth account's refresh token from the keyring (answer: MQ_TOKEN) */
    MR_SECRET,          /* {"acct","refresh"}: keep this (new) refresh token in the keyring (lord-server's sealed item "mail-oauth:<id>", mailoauth.c) */
    MR_SIGCHECK,        /* {"kind":"pgp"|"smime","mode":"detached"|"clear"|"opaque"} + sealed memfds: data, signature, keyring
                         * (id = check id): lord-server runs lord-mailsig (mailsigc.c) and answers MQ_SIGRES */
    MR_CRYPTO,          /* {"job","acct",…} + sealed memfds (input, public keys, arguments): a job of lord-mailpriv with the
                         * account's key from the vault (mailkeys.c, docs/MAIL-SIGN-ENCRYPT.md). A job that uses a private key runs
                         * only on a grant the person's own action in Mail gave (Send, Decrypt, Create Key); answer MQ_CRYPTORES */
    MR_IMPORT,          /* {"fmt":1|2|3,"cursor","max"} + the file the person chose to import (id = import id): lord-server
                         * runs lord-mailimport for one chunk (mailimpc.c) and answers MQ_IMPORTRES */
};

#define MAIL_MAX_ACCOUNTS 32
#define MAIL_CONFIG_MAX   (512 * 1024)

#endif
