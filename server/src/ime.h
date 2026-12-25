/* ime.h — input methods for Korean, Japanese and Chinese (see ime.c). */
#ifndef LORD_IME_H
#define LORD_IME_H

#include <stddef.h>

#include "keyboard.h"

#define IME_MAX_CAND 64
#define IME_PAGE 9

typedef struct {
    char preedit[512];          /* text being composed (UTF-8), "" if none */
    int ncand, sel;             /* candidates and the chosen one */
    char cand[IME_MAX_CAND][96];
    int converting;             /* Japanese: showing the conversion */
    int focus_begin, focus_end; /* bytes of the focused segment within preedit (Japanese) */
} ImeState;

/* "" (none), "hangul", "kana", "pinyin". 0 ok; 1 ok but without dictionary (kana without
 * skkdic: only hiragana/katakana; pinyin without dictionary is useless); -1 unknown. */
int  ime_set(const char *name);
const char *ime_current(void);
/* A text field or a terminal has focus: otherwise keys pass through unchanged. */
void ime_context(int on);
/* What the words chosen before do in the field with focus (Japanese; imelearn.h). Off until somebody says otherwise, and
 * off again when the field loses the focus. */
enum { IME_LEARN_OFF,       /* the dictionary's order, nothing remembered */
       IME_LEARN_USE,       /* offered first, nothing remembered: a field that holds something private */
       IME_LEARN_SESSION,   /* remembered until the session ends, never written */
       IME_LEARN_KEEP };
void ime_learn(int mode);
/* Asked each time a word is committed: the most that may be done with it now (IME_LEARN_*). What the field said when it took
 * the focus may be old: a safe opened since, or a program that now asks for a password. */
void ime_learn_limit(int (*now)(void));
/* The next key isn't the person's (an AI agent's): nothing of the text it is part of is remembered. */
void ime_agent_key(void);
/* Processes a key. Returns 1 if it consumed it. commit: finished text to deliver. */
int  ime_key(const KeyInfo *k, char *commit, size_t size);
void ime_reset(void);                       /* discards the composition */
const ImeState *ime_state(void);
int  ime_changed(void);                     /* the state changed since the last query */
const char *ime_dict_path(void);            /* loaded dictionary ("" if none) */

/* What was wrong with a dictionary file of the engine in use (GitHub #646): the first one that wasn't used, or not
 * whole. The next file (the computer's) takes the place of one that is too big or bad. */
enum { IME_DICT_OK,
       IME_DICT_BIG,        /* over 64 MB: not used */
       IME_DICT_BAD,        /* can't be read, isn't an SKK dictionary in EUC-JP or a Rime one, or no memory: not used */
       IME_DICT_ORDER };    /* SKK entries out of order or repeated: used, but the search misses some */
int  ime_dict_problem(const char **file);   /* one of the above; file: its path, "" if none */

#endif
