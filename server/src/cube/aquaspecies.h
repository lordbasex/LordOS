/* aquaspecies.h — the fish and props of the Cube aquarium: Quaternius's "Animated Cute Fish Pack" (CC0), every
 * model of it, with our behaviour per species (aquasim.h) and where each prop goes. assets/aquarium/<file>.glb. */
#ifndef LORD_CUBE_AQUASPECIES_H
#define LORD_CUBE_AQUASPECIES_H

#include "aquasim.h"

typedef struct {
    const char *file;       /* assets/aquarium/<file>.glb */
    AqSpecies sim;
    float hue;              /* the procedural stand-in's body colour (0..1), used while the model is missing */
    int reef;               /* 1: in the default reef mix */
} AqFishKind;

enum { AQ_PROP_LURE, AQ_PROP_ROD, AQ_PROP_FOOD, AQ_PROP_BOAT, AQ_PROP_DOCK };

typedef struct {
    const char *file;
    int kind;               /* AQ_PROP_* */
    float len;              /* its longest side in tank units once placed */
} AqPropKind;

extern const AqFishKind aq_fish_kinds[];
extern const int aq_fish_nkinds;
extern const AqPropKind aq_prop_kinds[];
extern const int aq_prop_nkinds;

/* The species shown for nfish fish: a deterministic mix (schools of small reef fish, a few loners, at most one
 * big fish), written to pick (max entries). Returns the count. */
int aq_species_mix(int nfish, uint32_t seed, int *pick, int max);

#endif
