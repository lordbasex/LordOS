/* webpw.h — lord-server's end of the browser connector of Passwords (docs/PASSWORDS-BROWSER.md; approved by the maintainer
 * 2026-12-28, A2 and A5): $XDG_RUNTIME_DIR/lordos-passwords.sock, one question and one answer for each connection of
 * lord-pwproxy, and LordOS's own prompts.
 *
 * Who is calling is looked at in every connection (wppeer.h); what is asked is one of a closed list (wpwire.h); how often, in
 * wpgate.h; which vault each browser uses, in wplinks.h: it is asked of that one and no other; what it was allowed and the logins are
 * that lord-vault's (vault/webfill.h). Nothing here waits: it
 * runs in the main loop. A password being saved is in a peer's question until it is answered, and wiped; one being filled is
 * written in the connection by lord-vault, and never is here; one being copied goes from lord-vault to the session's
 * clipboard, and never to the browser. No log line has anything a browser or lord-vault said. */
#ifndef LORD_WEBPW_H
#define LORD_WEBPW_H

#include <poll.h>
#include <stddef.h>
#include <stdint.h>

#define WEBPW_PEERS 8
#define WEBPW_AGENT_S 3.0
#define WEBPW_FDS (WEBPW_PEERS + 2)

typedef struct {
    int  (*agent)(void);                /* the last input was an AI agent's, or it is being delivered now (hands.h) */
    /* the same, or an agent's input less than WEBPW_AGENT_S ago, whatever the person pressed since: a browser takes a moment
     * between a click and its question, and never says whose click it was. For what a browser asks, not for an answer */
    int  (*lately)(void);
    int  (*pressed)(void);              /* the person clicked or typed in the last seconds: they are waiting for an answer */
    /* {"ev":"sheet"}: what webpw_sheet says changed; {"ev":"open","browser":…,"origin":…}: open Passwords, to unlock it for
     * that browser (origin: what it says, when it says one) or, with no browser, because it was asked for;
     * vault: its number, which Passwords' window opens at; vaults: which one, when there are several; {"ev":"opened"}: it is open now;
     * {"ev":"agent","browser":…}: nothing was given because of an agent's input, and the person may be waiting for it */
    void (*event)(const char *json);
    /* a secret for the session's clipboard: out of its history, and taken out after secs (sec/brokersrv.c). text is len bytes */
    void (*copy)(const char *text, size_t len, int secs);
    /* that browser has LordOS's extension, put there from Passwords (wpext.h). Without it every question gets "off": one that is
     * still open after it was taken away, or that has it from somewhere else, is given nothing. NULL: a test */
    int  (*on)(const char *browser);
    void (*changed)(void);              /* the browsers that are linked, for Passwords' page. NULL: a test */
} WebpwHooks;

int  webpw_start(const WebpwHooks *h);  /* only in a session's lord-server. 0, or -1: no connector */
int  webpw_pollfds(struct pollfd *p, int max);
void webpw_dispatch(const struct pollfd *p, int n);
int  webpw_timeout_ms(void);
/* an answer of lord-vault's (vclient.h, private): 1 when it was for here */
int  webpw_reply(uint32_t id, char *rep, size_t len);

/* The question on the screen, for the prompt (sdk/webpwprompt.jsx), as JSON, or "" when there is none:
 *   {"n":7,"kind":"pair","browser":"Firefox","name":"Firefox 2","code":"123456","seconds":120}   name: what it is going to be called
 *   {"n":7,"kind":"choose","browser":…,"name":…,"last":1}   which vault it is going to use, when there are several
 *   {"n":8,"kind":"pick","browser":…,"origin":…,"what":"login"|"code","each":…,"logins":[{id,title,user,host,kind,code}…],
 *    "near":{title,host}}
 *   {"n":9,"kind":"save","browser":…,"origin":…,"user":…,"status":"new"|"same"|"changed","matches":[{…,rev,cat}…],
 *    "cats":[{id,name,icon,color,parent}…]}   the person's own categories: the browser hears nothing of them
 * and, when Passwords has more than one vault, "vaults":[{no,title,color,icon,where,open}…]: in "choose" all of them, in "pair" the one
 * that was chosen. */
const char *webpw_sheet(void);
/* The person's answer: n, the number of the question it is for; "cancel", "pick" (id, always), "save" (id and rev, or "" for a
 * new one and cat, the category it goes to: "" is "internet", and so is one the vault doesn't have), "never",
 * "vault" (the one chosen). 0; -1: not that question any more, too soon after it appeared (500 ms), or an agent's */
int  webpw_answer(unsigned n, const char *what, const char *id, const char *rev, int always, const char *cat, int vault);

/* For Passwords' page (sec/brokervaults.c), with any vault locked. {"links":[{id,name,program,vault,created,end}…]} (malloc): program:
 * which browser it is ("chromium", "google-chrome", "firefox-esr"), whatever it is called, or "" when it isn't known yet; vault -1 and end:
 * it is no longer linked: "gone" (its vault hasn't it), "other" (the first vault is another one now), "removed" (its vault was taken out of
 * the list), until it is unlinked too. NULL: they can't be read */
char *webpw_links(void);
int   webpw_unlink(const char *id);                 /* 0: from now on it gets nothing; -1: nothing changed */
int   webpw_rename(const char *id, const char *name);

#endif
