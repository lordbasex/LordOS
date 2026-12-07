/* aquacomm.h — a community theme's own aquarium models (docs/CUBE.md "Community models"; AGENTS.md "lord-model").
 *
 * A community theme whose theme.json "supports" lists "cube" may ship assets/aquarium/<name>.glb (themestore.c stored
 * their bytes; nothing in lord-server parsed them). When such a theme runs, the aquarium asks here first: each model
 * the theme ships under a name the aquarium reads is handed, as a read-only descriptor, to the sandboxed helper
 * lord-model (modelhost.c, the same limits, sandbox and timeout as for any community model), and only the decoded,
 * re-validated blob comes back. A model that is missing, refused by lord-model, too slow, or past the budget is skipped
 * and logged: the aquarium then draws LordOS's own signed model of that kind (or its stand-in). Nothing here crashes on a
 * hostile file: the worst a theme can do is spend the budget once per theme start, when the cube first needs a model
 * (the aquarium passes AQUA_COMM_BUDGET_MS, 1 s, below the stall watchdog; AQUACOMM_BUDGET_MS when a caller gives none).
 *
 * Files are opened under the per-user themes folder (js_theme.c jst_root: owned by this user, not writable by group or
 * others) with O_NOFOLLOW at every level: <id>/assets/aquarium/<name>.glb, a regular file of at most TS_FILE_MAX bytes.
 * Main thread only. */
#ifndef LORD_CUBE_AQUACOMM_H
#define LORD_CUBE_AQUACOMM_H

#include "gltf.h"

#define AQUACOMM_BUDGET_MS 3000         /* default: every lord-model run of one theme start together, wall clock */
#define AQUACOMM_NAMES_MAX 64           /* names the aquarium may ask for (35 fish + 17 props today) */

/* The theme now running: a community theme's id under themes_root (the per-user folder), or NULL / "" for one of
 * LordOS's own. Models are used only when <id>/theme.json lists "cube" in "supports". Every call with a community id,
 * and the switch back to an official theme, starts a new generation: the cache is emptied. */
void     aquacomm_set_theme(const char *themes_root, const char *id);
/* 1 while a community theme that supports the cube runs */
int      aquacomm_active(void);
/* 1 while a community style's models are still to be read (aquacomm_prefetch has not run for it yet) */
int      aquacomm_pending(void);
/* changes whenever the models in use may change (the aquarium drops what it built from the old ones) */
unsigned aquacomm_generation(void);
/* Once per generation: lord-model on each of names the theme ships (at most LORDMODEL_JOBS_MAX at a time, all within
 * budget_ms). Returns the models now ready. Later calls in the same generation do nothing and return the same. */
int      aquacomm_prefetch(const char *const *names, int n, int budget_ms);
/* Moves the theme's model for name into out (the caller gltf_frees it): 0; -1 when there is none (not shipped, refused,
 * not ready, or already taken). out is zeroed on -1. */
int      aquacomm_take(const char *name, GltfModel *out);
/* counters of the current generation (tests, the log) */
typedef struct { int shipped, ok, refused, skipped; } AquaCommStats;
void     aquacomm_stats(AquaCommStats *s);

#endif
