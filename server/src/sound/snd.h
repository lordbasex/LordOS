/* snd.h — LordOS sound: our own PipeWire client over the PulseAudio protocol that
 * pipewire-pulse serves (see snd.c and docs/SOUND.md). Runs inside lord-server, as the
 * session user. */
#ifndef LORD_SND_H
#define LORD_SND_H

#include <stdint.h>

enum { SND_SINK, SND_SOURCE, SND_INPUT, SND_OUTPUT };   /* output, input, app playing, app recording */

int  snd_start(void);                   /* after dropping privileges; retries by itself if there's no server */
void snd_stop(void);
int  snd_fd(void);                      /* for poll (the socket, or a timer while reconnecting) */
void snd_dispatch(void);

/* Events for JS: "state" (something changed; json = the full state, like snd_state_json) and
 * "peak" ({"source":n,"level":x}, 25 per second while the meter is on). */
typedef void (*SndEventFn)(const char *type, const char *json);
void snd_events(SndEventFn fn);
/* the apps playing (not corked) or recording now: each stream's application.process.id, as the app itself said it
 * (an app in another pid namespace, WebKit's sandboxed web process or a Flatpak, gives its own namespace's number;
 * pipewire.sec.pid is no help: through pipewire-pulse it is pipewire-pulse's own pid), and whether its program is a
 * WebKit web process. For wl/wlreclaim.c. How many were written. */
typedef struct { unsigned pid; int webkit; } SndBusy;
int snd_busy(SndBusy *out, int max);

char *snd_state_json(void);             /* malloc; see docs/SOUND.md for the shape */

/* Commands. They return 0 if sent (the result shows up in the next "state"). */
int snd_set_volume(int kind, uint32_t index, const double *v, int n);   /* 1.0 = 100 % per channel */
int snd_set_level(int kind, uint32_t index, double level);              /* the highest ends up at level, keeping the balance */
int snd_set_mute(int kind, uint32_t index, int mute);
int snd_set_default(int kind, const char *name);                        /* SND_SINK or SND_SOURCE */
/* is the output (SND_SINK) or input (SND_SOURCE) of that name there now: 1 yes, 0 no, -1 not known (not connected) */
int snd_device_present(int kind, const char *name);
/* 1 when the source NAME exists and is an input (a microphone), not the monitor of an output; 0 otherwise */
int snd_source_is_input(const char *name);
int snd_index_is_input(uint32_t source);                                /* the same, by its index in the state */
/* the microphone a recording opens: WANTED while it is an input that is there now, else "" (the system's default). An
 * unknown name, a monitor (what this computer plays, which the microphone permission doesn't cover) and an unknown
 * state (not connected) all give the default: every "source" of lord.media goes through it, and Machines' microphone */
const char *snd_mic_source(const char *wanted);
int snd_set_port(int kind, uint32_t index, const char *port);           /* SND_SINK or SND_SOURCE */
/* Android's recordings (application.id "org.lordos.android", which lord-droid's sound relay sets itself): fn is asked when
 * one begins or goes on again; 1 mutes it until it ends or stops (the person's own unmute wins) */
void snd_on_android_recording(int (*fn)(int known));
/* the person mutes or unmutes that recording in LordOS: from here on it is as they say (never for an agent's input) */
void snd_android_person(uint32_t index);
/* 1 while an Android app records with sound (not one that is muted as an agent's) */
int snd_android_records(void);
int snd_move(int kind, uint32_t index, uint32_t device);                /* SND_INPUT → output, SND_OUTPUT → input */
int snd_set_profile(uint32_t card, const char *profile);
/* (Hands) what js_sound.c asks before a change an agent's input must not make: the profile brings up inputs the card's
 * active one has not (sndcard.h snd_cards_adds_inputs); the new level makes a silent device or stream heard (kind,
 * index as snd_set_volume; snd_vol_from_zero) */
int snd_profile_adds_inputs(uint32_t card, const char *profile);
int snd_level_from_zero(int kind, uint32_t index, const double *v, int n);                /* a card's profile, one of its own (state "cards") */
int snd_meter(uint32_t source);         /* peak meter of an input; 0xffffffff turns it off */
/* The capture indicator: LordOS listens to a microphone itself (the level meter, the sound wave widget). */
void snd_own_mic_refresh(void);
int snd_play(const char *name);
/* A theme's sound scheme (0.8.9.6.2, docs/THEMES-GUIDE.md "Style packs"): "startup", "notify", "error" or "emptyTrash"
 * played as up to SND_SCHEME_NOTES plain notes (freq in Hz, 60–5000, or 0 for a rest; ms 10–1000 each, at most
 * SND_SCHEME_MAX_MS in all), synthesized like LordOS's own sounds. n = 0 puts LordOS's sound back ("startup" and
 * "emptyTrash" have none of their own). -1 for a bad name or note. "startup" plays at most once per lord-server. */
#define SND_SCHEME_NOTES 8
#define SND_SCHEME_MAX_MS 2500
int snd_set_scheme(const char *name, const float *freq, const float *ms, int n);
/* The sound wave widget's spectrum (spectrum.h): kind SND_SINK (the desktop: what an output plays),
 * SND_INPUT (one app playing, by its index) or SND_SOURCE (a microphone); index 0xffffffff = the
 * default output or input. kind -1 turns it off. The state says what is on ("spectrum"). */
int snd_spectrum(int kind, uint32_t index);
struct Spectrum;
const struct Spectrum *snd_spectrum_now(void);         /* system sound: "pop", "notify", "error"; the notification sounds to choose: "chime", "ping", "drop" */

#endif
