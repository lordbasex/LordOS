/* scam.h — Mail's scam warnings, the fixed rules (docs/MAIL.md "Scam warnings"; Mail roadmap stage 3). Pure functions
 * (no I/O, no network, no locks), shared by lord-maild (msgview.c, which fills in the person's history from the mail
 * cache) and tests/mail_test.c. They work with Alma's model turned off; stage 4 adds the model's judgement through
 * scam_add() (SCAM_ALMA), as later checks do (SCAM_NEW_DOMAIN: a link's domain is days old; SCAM_SIG_BAD: a broken
 * signature).
 *
 * Every rule that fires adds a reason (a bit, a code for the app and a weight). The weights add up to a score: 4 or more
 * is "danger" (Mail blocks the message's links and attachments until the person presses Show Anyway), 3 "caution" (a
 * banner, nothing blocked), less is nothing. A sender that passes SPF, DKIM and DMARC for its own domain, with no reason
 * against it and a domain the person already knows for it, is "verified".
 *
 * Authentication-Results: only the provider's own field counts. Reading top down, the fields above the first Received
 * whose "by" clause names a host (and that Received itself) were written by the person's provider, since nothing can be
 * added above them after delivery; the topmost Authentication-Results among them counts only when its authserv-id is
 * exactly that host, or exactly the known authserv-id of the account's provider (a short fixed table by IMAP server,
 * e.g. imap.gmail.com → mx.google.com). Every field below came with the message and is ignored (a sender can write
 * anything there). RFC 8601 §5 also has the receiving server delete fields with its own authserv-id. When nothing
 * matches, authentication is "unknown": no reason, no badge. */
#ifndef LORD_MAIL_SCAM_H
#define LORD_MAIL_SCAM_H

#include <stddef.h>
#include <stdint.h>

#include "../doc/wire.h"

enum {
    SCAM_BRAND = 1u << 0,           /* the display name names a brand; the address is not the brand's */
    SCAM_NAME_EMAIL = 1u << 1,      /* the display name holds another domain's address ("support@paypal.com" <x@evil>) */
    SCAM_USUAL_DOMAIN = 1u << 2,    /* this name always wrote from another domain */
    SCAM_SPF = 1u << 3,
    SCAM_DKIM = 1u << 4,
    SCAM_DMARC = 1u << 5,
    SCAM_LOOKALIKE = 1u << 6,       /* the sender's domain imitates a brand's or one the person knows */
    SCAM_PUNYCODE = 1u << 7,        /* the sender's domain mixes alphabets (xn--) */
    SCAM_REPLYTO = 1u << 8,         /* replies go to another domain */
    SCAM_REPLYTO_FREE = 1u << 9,    /* … to a free mailbox */
    SCAM_LINKS = 1u << 10,          /* links whose text names another site (html.c) */
    SCAM_LINK_LOOKALIKE = 1u << 11, /* a link to a domain imitating a brand's or a known one */
    SCAM_ATT_RISKY = 1u << 12,      /* .html, .svg, programs, scripts, disk images */
    SCAM_ATT_MACRO = 1u << 13,      /* Office files with macros */
    SCAM_ATT_DOUBLE = 1u << 14,     /* "invoice.pdf.exe", or a right-to-left override in the name */
    SCAM_ATT_ARCHIVE = 1u << 15,    /* an archive with a program inside */
    SCAM_URGENT = 1u << 16,         /* urgency or a threat with a request for data or money */
    SCAM_FIRST = 1u << 17,          /* the first message ever from this address */
    SCAM_NEW_DOMAIN = 1u << 18,     /* (optional lookup) a link's domain was registered days ago */
    SCAM_SIG_BAD = 1u << 19,        /* a signature that does not verify */
    SCAM_ALMA = 1u << 20,           /* stage 4: Alma's judgement */
};
#define SCAM_NREASONS 21

enum { SCAM_AUTH_NONE = 0, SCAM_AUTH_PASS, SCAM_AUTH_FAIL, SCAM_AUTH_SOFTFAIL, SCAM_AUTH_OTHER };
#define SCAM_DKIM_MAX 8
typedef struct {
    int found;                      /* a trusted field was there */
    int spf, dkim, dmarc;           /* SCAM_AUTH_*; dkim: PASS when any signature passed, FAIL when all failed */
    char authserv[128];
    char spf_domain[128];           /* smtp.mailfrom's domain */
    char dkim_pass[SCAM_DKIM_MAX][128];   /* the domains (header.d / header.i) of the signatures that passed */
    int ndkim_pass;
} ScamAuth;

typedef struct {
    const char *hdr; size_t hlen;   /* the message's header block */
    const char *acct_host;          /* the account's IMAP server */
    const char *from_name, *from_email;
    const char *const *reply_to; int nreply_to;
    const char *subject;            /* decoded */
    const char *text; size_t tlen;  /* the body as text (only the first 64 KiB are read) */
    int link_warn;                  /* deceptive links (HtmlStats.warn) */
    const char *const *link_hosts; int nlink_hosts;
    const char *const *att_names; int natt;
    const char *const *inner_names; int ninner;   /* file names inside attached archives */
    /* the person's history (lord-maild reads it from the mail cache; the tests fill it in) */
    int sender_known;               /* in Contacts, written to, or answered */
    int sender_seen;                /* other messages from this address */
    int brand_learned;              /* the brand's mail usually comes from this domain (scam_brand_match) */
    const char *usual_domain;       /* this display name usually writes from that other domain ("" or NULL: no) */
    const char *const *familiar; int nfamiliar;   /* registrable domains the person corresponds with */
} ScamIn;

typedef struct {
    uint32_t reasons;
    int score, level;               /* level: 0 nothing, 1 caution, 2 danger */
    int verified;
    ScamAuth auth;
    char brand[48];                 /* the brand named (folded) */
    char domain[128];               /* the sender's registrable domain */
    char like[128];                 /* the domain it imitates */
    char usual[128];
    char reply[128];                /* the Reply-To domain */
    char att[160];                  /* the first risky attachment */
    char young[128];                /* a domain registered days ago (SCAM_NEW_DOMAIN; the caller fills it) */
} ScamOut;

void scam_check(const ScamIn *in, ScamOut *out);
/* adds a reason with its own weight (or weight < 0: the reason's default) and recomputes the level */
void scam_add(ScamOut *out, uint32_t reason, int weight);
/* ,"safety":{"level":"danger"|"caution"|"none","score":N,"reasons":["brand",…],"verified":bool,"auth":{…},…} */
void scam_json(JBuf *b, const ScamOut *o);
const char *scam_code(uint32_t reason);

/* The trusted Authentication-Results of a header block (see above). 1 when one was found. */
int  scam_auth(const char *hdr, size_t hlen, const char *acct_host, ScamAuth *out);
/* One Authentication-Results value; 0 when it has no authserv-id. */
int  scam_auth_parse(const char *value, ScamAuth *out);
/* the host a Received field's "by" clause names (lower case), or "" (none, an address literal) */
void scam_received_by(const char *value, char *out, size_t cap);

/* The brand a display name names (an index), or -1; is a registrable domain this brand's own? */
int  scam_brand_match(const char *display_name);
int  scam_brand_domain(int brand, const char *base);

/* Text folded for matching: lower case ASCII; accents, full-width letters and the Cyrillic/Greek letters that look like
 * Latin ones become those letters; invisible characters go; anything else becomes a space. *mixed (optional) is set when
 * the text mixed Latin with Cyrillic or Greek letters. */
void scam_fold(const char *in, char *out, size_t cap, int *mixed);
/* A host with its xn-- labels decoded (RFC 3492) and folded as above. */
void scam_host_skeleton(const char *host, char *out, size_t cap, int *mixed);
/* Does `dom` (registrable) look like `real` (registrable) without being it? */
int  scam_lookalike(const char *dom, const char *real);

/* The names in a ZIP archive (its central directory), at most `max`; how many were passed to cb. */
int  scam_zip_names(const unsigned char *d, size_t n, int max, void (*cb)(void *u, const char *name), void *u);

#endif
