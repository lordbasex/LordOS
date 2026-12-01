/* dictate.h — dictation in lord-server (docs/VOICE.md "Dictation"; the microphone for dictation was approved by the
 * maintainer on 2026-11-30): the microphone is open only between start and stop (or cancel, or STT_MAX_SECONDS),
 * owned by lord-server (media/maudio.c, as every recording), never handed to an app. What it hears is kept in
 * lord-server's memory at 16 kHz, then lord-stt (sttrun.c) turns it into text on a worker thread, and the audio is wiped.
 * One dictation at a time, for one owner: the session (DICTATE_SESSION) or an isolated system app's broker connection.
 * The caller checks the microphone permission and that no AI agent owns the input before dictate_start. */
#ifndef LORD_STT_DICTATE_H
#define LORD_STT_DICTATE_H

#define DICTATE_SESSION 1000            /* the desktop's own JS (js_voice.c); broker connections are 0..31 */

/* the helper and at least one model are installed */
int  dictate_available(void);
/* the models installed, as a JSON array of ids ("whisper-small", …) */
char *dictate_models_json(void);

/* Opens the microphone for owner. app: the permission's app id (its name in the microphone's stream), pkg: 1 for an
 * isolated app (its own firewall restrictions, restrict_blocks_pkg), 0 for the desktop's ("lordos"). lang: "auto" or
 * Whisper's code. on_mic(app, on) is called when the microphone opens and closes (the privacy indicator).
 * 0, or -1 with *code an errors.json code (voice.dictateBusy, voice.dictateNoModel, rec.noMicrophone, …). */
int  dictate_start(int owner, const char *app, int pkg, const char *lang, void (*on_mic)(const char *app, int on), const char **code);
/* Closes the microphone and starts turning what was heard into text. 0, or -1 (not owner's, not listening). */
int  dictate_stop(int owner);
/* Closes the microphone, drops what was heard and any text not taken. */
void dictate_cancel(int owner);
/* {"state":"idle|listening|transcribing|done|error","seconds":S,"level":0-100,"error":"code"} for owner (another
 * owner's dictation reads as "busy"); malloc'd */
char *dictate_state_json(int owner);
/* {"text":"…","lang":"es"} once when done, else NULL; malloc'd. The text is wiped from lord-server's memory. */
char *dictate_take(int owner);
/* a broker connection closed, or the session went away: its dictation is cancelled */
void dictate_owner_gone(int owner);

/* main loop (media_reap): moves what the microphone wrote into the buffer, stops at the limit or a restriction */
void dictate_tick(void);
double dictate_timeout(void);           /* ms until the next tick is needed, -1 with nothing to do */

#endif
