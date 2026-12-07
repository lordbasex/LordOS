/* sndcard.h — the sound cards of a PulseAudio-protocol server (GET_CARD_INFO replies), used by
 * snd.c. A Bluetooth headset (issue #78) is one card with several profiles: high fidelity playback
 * (A2DP or LE Audio, output only) and headset mode (HSP/HFP, a low-quality output plus the
 * microphone). A built-in or USB card (issue #332) has one profile per way of using it: analog
 * stereo, each HDMI output, duplex, "pro-audio" (raw channels, no jack detection) and "off". Which
 * one is active decides whether its output sounds at all, so LordOS keeps every card with its
 * profiles and can change the profile (SET_CARD_PROFILE), only to one of the card's own list.
 * Separate from snd.c so tests/sound_test.c can check the parser and the list without a server. */
#ifndef LORD_SNDCARD_H
#define LORD_SNDCARD_H

#include "pulse.h"

#define SND_MAX_PROFILES 64             /* a card with five HDMI outputs lists about fifty */
#define SND_MAX_CARDS 16

typedef struct {
    char name[96], desc[128];
    uint32_t sinks, sources, priority;
    int available;                      /* the server's "available": 0 only when it says it is not */
} SndProfile;

typedef struct {
    uint32_t index;
    char name[128], desc[128], api[16], bus[16];
    int nprofiles;
    SndProfile profiles[SND_MAX_PROFILES];
    char active[96];
} SndCard;

/* One card of a GET_CARD_INFO(_LIST) reply, for protocol version 29..33 (the profile's
 * "available" from v29, ports from v26, their latency offset from v27; snd.c speaks 32).
 * Returns 0 if it was read whole; t->err otherwise. Profiles past SND_MAX_PROFILES are read
 * and dropped. */
int snd_card_parse(TsIn *t, SndCard *c);

/* A Bluetooth card: device.api "bluez5" or device.bus "bluetooth" in its properties. */
int snd_card_is_bluetooth(const SndCard *c);

/* The profile by name, or NULL. */
const SndProfile *snd_card_profile(const SndCard *c, const char *name);

/* The cards of the state: every card the server lists, Bluetooth or not, up to SND_MAX_CARDS. */
typedef struct { SndCard c[SND_MAX_CARDS]; int n; } SndCardList;

void snd_cards_upsert(SndCardList *l, const SndCard *c);        /* added, or replaced by its index */
void snd_cards_remove(SndCardList *l, uint32_t index);
const SndCard *snd_cards_find(const SndCardList *l, uint32_t index);

/* Whether SET_CARD_PROFILE may be sent: the card is in the list and the profile is one of that
 * card's own, by its exact name (never another card's, never a name the server did not give). */
int snd_cards_can_set(const SndCardList *l, uint32_t card, const char *profile);

/* (Hands, review 2026-12-05) 1 when that profile of that card has any input (source) and is not the card's active one:
 * switching to it brings up a microphone or another capture source (a headset's headset mode, a card turned on with
 * its input, the same number of inputs from another device). Counts are not compared: a profile's capture set can't be
 * told from them. 0 for a profile with outputs only, "off", the active profile again, and a card or profile the list
 * doesn't have (it can't be set). */
int snd_cards_adds_inputs(const SndCardList *l, uint32_t card, const char *profile);

/* 1 when a level change turns a capture on: every channel is silent now (cur, ch channels) and one of the new values
 * (v, n; fewer values repeat the last, as snd_set_volume) is heard (at least the smallest step above 0). NULL or no
 * channels: 0 (snd_set_volume refuses those anyway). */
int snd_vol_from_zero(const uint32_t *cur, int ch, const double *v, int n);

#endif
