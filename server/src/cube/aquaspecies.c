/* aquaspecies.c — every model of the pack with our behaviour for it; see aquaspecies.h. */
#include "aquaspecies.h"

/*                     file              len    cruise school depth band agility bottom   hue  reef */
const AqFishKind aq_fish_kinds[] = {
    { "Clownfish",      { 0.070f, 0.085f, 0.75f, -0.2f, 0.8f, 1.2f, 0 }, 0.07f, 1 },
    { "ZebraClownFish", { 0.070f, 0.085f, 0.75f, -0.1f, 0.8f, 1.2f, 0 }, 0.10f, 1 },
    { "BlueTang",       { 0.090f, 0.120f, 0.70f,  0.2f, 0.9f, 1.1f, 0 }, 0.62f, 1 },
    { "YellowTang",     { 0.085f, 0.115f, 0.70f,  0.1f, 0.9f, 1.1f, 0 }, 0.15f, 1 },
    { "Tang",           { 0.085f, 0.115f, 0.70f,  0.0f, 0.9f, 1.1f, 0 }, 0.55f, 1 },
    { "Tetra",          { 0.050f, 0.110f, 0.95f,  0.3f, 0.6f, 1.5f, 0 }, 0.50f, 1 },
    { "CardinalFish",   { 0.055f, 0.100f, 0.90f,  0.1f, 0.6f, 1.4f, 0 }, 0.98f, 1 },
    { "RoyalGramma",    { 0.055f, 0.090f, 0.60f, -0.4f, 0.6f, 1.3f, 0 }, 0.80f, 1 },
    { "MandarinFish",   { 0.055f, 0.060f, 0.20f, -0.7f, 0.4f, 1.0f, 0 }, 0.08f, 1 },
    { "ButterflyFish",  { 0.080f, 0.095f, 0.55f,  0.0f, 0.9f, 1.0f, 0 }, 0.14f, 1 },
    { "MoorishIdol",    { 0.085f, 0.095f, 0.50f,  0.2f, 0.9f, 1.0f, 0 }, 0.13f, 1 },
    { "Betta",          { 0.065f, 0.060f, 0.00f,  0.5f, 0.6f, 0.8f, 0 }, 0.95f, 1 },
    { "Goldfish",       { 0.075f, 0.075f, 0.50f,  0.2f, 1.0f, 0.9f, 0 }, 0.08f, 1 },
    { "BlueGoldfish",   { 0.075f, 0.075f, 0.50f,  0.2f, 1.0f, 0.9f, 0 }, 0.60f, 1 },
    { "Koi",            { 0.110f, 0.090f, 0.40f,  0.4f, 0.8f, 0.8f, 0 }, 0.05f, 1 },
    { "FlowerHorn",     { 0.095f, 0.080f, 0.00f, -0.1f, 0.9f, 0.9f, 0 }, 0.00f, 1 },
    { "Cowfish",        { 0.070f, 0.055f, 0.00f, -0.3f, 0.7f, 0.7f, 0 }, 0.16f, 1 },
    { "Puffer",         { 0.075f, 0.055f, 0.00f, -0.2f, 0.8f, 0.7f, 0 }, 0.12f, 1 },
    { "ParrotFish",     { 0.110f, 0.100f, 0.30f, -0.3f, 0.8f, 0.9f, 0 }, 0.45f, 1 },
    { "Lionfish",       { 0.100f, 0.060f, 0.00f, -0.4f, 0.6f, 0.7f, 0 }, 0.02f, 1 },
    { "BlackLionFish",  { 0.100f, 0.060f, 0.00f, -0.4f, 0.6f, 0.7f, 0 }, 0.75f, 0 },
    { "CoralGrouper",   { 0.120f, 0.075f, 0.00f, -0.5f, 0.6f, 0.7f, 0 }, 0.01f, 1 },
    { "RedSnapper",     { 0.115f, 0.100f, 0.45f, -0.1f, 0.8f, 0.9f, 0 }, 0.00f, 0 },
    { "Humphead",       { 0.160f, 0.070f, 0.00f,  0.0f, 0.8f, 0.6f, 0 }, 0.40f, 0 },
    { "Piranha",        { 0.085f, 0.115f, 0.85f,  0.0f, 0.8f, 1.3f, 0 }, 0.02f, 0 },
    { "ArmoredCatfish", { 0.090f, 0.045f, 0.00f, -1.0f, 0.1f, 0.7f, 1 }, 0.10f, 1 },
    { "Flatfish",       { 0.100f, 0.040f, 0.00f, -1.0f, 0.05f, 0.6f, 1 }, 0.09f, 0 },
    { "Turbot",         { 0.100f, 0.040f, 0.00f, -1.0f, 0.05f, 0.6f, 1 }, 0.08f, 0 },
    { "Anglerfish",     { 0.090f, 0.040f, 0.00f, -0.8f, 0.2f, 0.6f, 1 }, 0.70f, 0 },
    { "Blobfish",       { 0.080f, 0.035f, 0.00f, -0.9f, 0.2f, 0.5f, 1 }, 0.93f, 0 },
    { "Sunfish",        { 0.180f, 0.055f, 0.00f,  0.3f, 0.6f, 0.5f, 0 }, 0.58f, 0 },
    { "Tuna",           { 0.170f, 0.160f, 0.60f,  0.2f, 0.7f, 0.8f, 0 }, 0.60f, 0 },
    { "Swordfish",      { 0.200f, 0.150f, 0.00f,  0.1f, 0.7f, 0.7f, 0 }, 0.62f, 0 },
    { "Shark",          { 0.220f, 0.120f, 0.00f,  0.0f, 0.8f, 0.6f, 0 }, 0.57f, 0 },
    { "GoblinShark",    { 0.200f, 0.090f, 0.00f, -0.4f, 0.7f, 0.6f, 0 }, 0.97f, 0 },
};
const int aq_fish_nkinds = (int)(sizeof aq_fish_kinds / sizeof aq_fish_kinds[0]);

/* Not fish: lures rest on the sand; one rod lies on the floor as a sunken decoration; the worm is the food the
 * fish chase when the person feeds them; the boat floats over the water surface (seen from below when the cube
 * tilts up); a dock's posts come down into one corner. */
const AqPropKind aq_prop_kinds[] = {
    { "Lure_1", AQ_PROP_LURE, 0.05f }, { "Lure_2", AQ_PROP_LURE, 0.05f }, { "Lure_3", AQ_PROP_LURE, 0.05f },
    { "Lure_4", AQ_PROP_LURE, 0.05f }, { "Lure_5", AQ_PROP_LURE, 0.05f }, { "Lure_6", AQ_PROP_LURE, 0.05f },
    { "FishingRod_Lvl1", AQ_PROP_ROD, 0.9f }, { "FishingRod_Lvl2", AQ_PROP_ROD, 0.9f },
    { "FishingRod_Lvl3", AQ_PROP_ROD, 0.9f }, { "FishingRod_Lvl4", AQ_PROP_ROD, 0.9f },
    { "FishingRod_Lvl5", AQ_PROP_ROD, 0.9f },
    { "Worm", AQ_PROP_FOOD, 0.018f },
    { "Boat", AQ_PROP_BOAT, 0.5f },
    { "Dock_Long", AQ_PROP_DOCK, 1.2f }, { "Dock_Long_NoRope", AQ_PROP_DOCK, 1.2f },
    { "Dock_Stairs", AQ_PROP_DOCK, 0.5f }, { "Dock_Wide", AQ_PROP_DOCK, 1.2f },
};
const int aq_prop_nkinds = (int)(sizeof aq_prop_kinds / sizeof aq_prop_kinds[0]);

static uint32_t xs(uint32_t *s) { uint32_t x = *s ? *s : 1; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return *s = x; }

int aq_species_mix(int nfish, uint32_t seed, int *pick, int max) {
    /* a reef mix: shuffle the reef species, then schools first so the small fish read as schools; one big fish
     * from the rest when there are 30 fish or more */
    int reef[64], nr = 0, big[64], nb = 0;
    for (int i = 0; i < aq_fish_nkinds && i < 64; i++) {
        if (aq_fish_kinds[i].reef) reef[nr++] = i; else big[nb++] = i;
    }
    uint32_t s = seed ? seed : 7;
    for (int i = nr - 1; i > 0; i--) { int j = (int)(xs(&s) % (uint32_t)(i + 1)); int t = reef[i]; reef[i] = reef[j]; reef[j] = t; }
    int n = 0;
    for (int pass = 0; pass < 2 && n < max; pass++)
        for (int i = 0; i < nr && n < max; i++) {
            int school = aq_fish_kinds[reef[i]].sim.school > 0.5f;
            if (school == (pass == 0)) pick[n++] = reef[i];
        }
    if (nfish >= 30 && nb && n < max) {
        int b = big[xs(&s) % (uint32_t)nb];
        /* the big one goes early so it is part of the population even when nfish is near 30 */
        for (int i = n; i > 2; i--) pick[i] = pick[i - 1];
        pick[n < 2 ? n : 2] = b;
        n++;
    }
    return n;
}
