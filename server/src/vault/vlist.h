/* vlist.h — the person's list of Passwords vaults (docs/PASSWORDS-VAULTS.md, 4 and 9; AGENTS.md "Several vaults", V1 and V3):
 * reading and writing its text, and what to do at the start when it and the record of the principal vault ("place") don't
 * agree. Pure: vplace.c has the files, the threads and the protection.
 *
 * ~/.local/share/lordos/vault/vaults exists only from the second vault on. The first one is the principal, number 0, whose place is
 * in "place" and is written here too, only to compare. It holds no secret: a name, a colour and an icon to know each by while it is
 * locked, and where its file is.
 *
 *   lordos-vaults 1
 *   next 3
 *   save 0
 *   gone Work            (only until the person has seen it: the one that left the list by itself, vlist_settle)
 *   vault 0
 *   name Personal
 *   …
 *   end
 *
 * It is read whole or not at all: a text without its "end", or with anything that isn't as this writes it, is no list. A word that
 * this version doesn't know is passed over, so that going back from a later one doesn't lose the list. */
#ifndef LORD_VAULT_VLIST_H
#define LORD_VAULT_VLIST_H

#include <limits.h>
#include <stddef.h>

#define VLIST_MAX 16                     /* vaults in the list */
#define VLIST_NAME 121                   /* bytes of a name, with its 0 */
#define VLIST_TEXT (VLIST_MAX * (2 * PATH_MAX + 512) + 256)

typedef struct {
    unsigned no;                         /* 0: the principal; the others' never repeats while its folder is there */
    char name[VLIST_NAME], color[8], icon[16];
    int typed;                           /* the name was typed here when it was added: what the file says doesn't change it */
    long long used;                      /* when it was opened last, in seconds */
    char kind[8], path[PATH_MAX], disk[PATH_MAX], vault[33];
    int in;                              /* that identity is the one in the file: it doesn't change any more */
           /* path "": the .lvault of always, in LordOS's folder */
} VItem;
typedef struct { int n; unsigned next, save; VItem v[VLIST_MAX]; char gone[VLIST_NAME]; } VList;      /* save: where the last sign-in was saved from outside Passwords. gone: what is still to be told */

int  vlist_parse(VList *l, const char *text, size_t n);      /* 0, or -1 and l is empty */
int  vlist_text(const VList *l, char *out, size_t cap);      /* its length, or -1 */
VItem *vlist_find(VList *l, unsigned no);
void vlist_drop(VList *l, unsigned no);

/* A name as it may be shown: no control character, none that turns the text round, no spaces at the ends, whole letters, at most
 * VLIST_NAME - 1 bytes. 0 when nothing is left of it */
int  vlist_name(const char *in, char out[VLIST_NAME]);
int  vlist_clean(const char *in, char *out, size_t cap);     /* the same for any text, at most cap - 1 bytes */
int  vlist_color_ok(const char *s);                          /* "#rrggbb" */
int  vlist_icon_ok(const char *s);
const char *vlist_icon_or(const char *s);                    /* s, or the default */
const char *vlist_color_for(int i);                          /* a colour for the vault at that place of the list */
void vlist_name_of_file(const char *path, char out[VLIST_NAME]);     /* "Trabajo" of /x/Trabajo.kdbx */

/* At the start, before any lord-vault: "place" (now, and old: the one from before a conversion) against the list.
 *   VLS_RIGHT   it is the principal: the list follows it (moved, converted)
 *               converted: only when "place" has the mark of it (made). Without the mark nothing tells a conversion from another vault that was
 *               opened from the .lvault, so both are in the list
 *   VLS_BACK    an earlier version made it another vault ("Open Another…"): "place" goes back to the principal's file, that is
 *               v[0]; and the one it had is *other, an item of the list, there already or new
 *   VLS_SWAP    "place" is a .lvault, which can only be the principal: it is v[0] now, and the principal of before is *other
 * def_there: the .lvault of always exists. *other: its place in the list, or -1 (there was no room for it). A new one's number is only a proposal: whether
 * that folder is another's is seen in the disk (vplace.c folders_right). One that leaves the list is told: l->gone. */
enum { VLS_RIGHT, VLS_BACK, VLS_SWAP };
typedef struct { const char *kind, *path, *disk, *vault; int made; } VPlaceIs;      /* made: of now, that it was made from old (vplace.c converted) */
int  vlist_settle(VList *l, const VPlaceIs *now, const VPlaceIs *old, const char *def, int def_there, int *other);

#endif
