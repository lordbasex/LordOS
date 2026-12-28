/* textlang.h — which language a text is written in, on this computer and without a model (docs/AI.md "Writing", #677).
 *
 * Writing's actions that keep a text's language name it to the model, and the engine compares the answer's with it: a
 * small model answered English texts in Spanish. It only has to be right when it answers: a text it can't tell (a word
 * or two, a list of names, two languages about even) is NULL, and nothing is named or compared then. */
#ifndef LORD_LLM_TEXTLANG_H
#define LORD_LLM_TEXTLANG_H

/* one of writing.c's language codes ("en", "es", "pt", "zh-Hans"…; Spanish is always "es"), or NULL */
const char *textlang_of(const char *utf8);

/* the likeliest one of a text too short to be sure of ("Meeting moved to Monday"), or NULL
 * with none of its words known. Languages about even: the more used one. Only to choose the examples */
const char *textlang_guess(const char *utf8);

/* the answer is in another language than the text: only when both are known and differ. Languages this can take for one
 * another in a short text (Indonesian and Malay; Russian, Ukrainian and Bulgarian; the two Chinese scripts…) never do. */
int textlang_changed(const char *text, const char *answer);

#endif
