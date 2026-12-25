/* imelearn.h — the words the person chose when converting Japanese (GitHub #537), so ime.c can offer them first.
 *
 * One entry per reading: its key and the word last chosen for it, at most IMEL_MAX, the least recently used leaving first.
 * Only choices that differ from the dictionary's first candidate come here, never text typed and not converted.
 * They are in ~/.local/share/lordos/ime/learned (0600; on lord.fs's deny list, fsprotect.h, and out of Backups), written
 * on bgsave.c's worker. A word read back from it is only ever looked for among the dictionary's candidates (ime.c): a file
 * changed by something else can order them otherwise, never add one.
 * An entry can be of this session only (keep 0): used like the others, never written. Main thread only. */
#ifndef LORD_IMELEARN_H
#define LORD_IMELEARN_H

#define IMEL_MAX 4096
#define IMEL_KEY 72                     /* bytes with the final 0: 23 kana; a longer reading isn't remembered */
#define IMEL_WORD 96

const char *imelearn_get(const char *key);                          /* the word, or NULL */
void imelearn_put(const char *key, const char *word, int keep);
void imelearn_drop(const char *key);                                /* back to the dictionary's order */
void imelearn_forget(void);                                         /* all of them, in memory and on the disk */
int  imelearn_count(void);

#endif
