/* resolve.h — what has to be installed, upgraded or removed to satisfy a request (like
 * apt's resolver, but simpler: greedy, with bounded backtracking over alternatives). */
#ifndef LORD_PKG_RESOLVE_H
#define LORD_PKG_RESOLVE_H

#include "idx.h"
#include "status.h"

enum { PA_INSTALL = 1, PA_UPGRADE, PA_REMOVE };

typedef struct {
    int action;
    const char *name, *version, *old_version;   /* version: the one that remains (install/upgrade) */
    long rec;                           /* index record to download, or -1 */
    int requested;                      /* requested by the user (not a dependency) */
    int orphan;                         /* dependency left unused (reason "auto") */
    char reason[200];                   /* why (dependency of…, conflict with…) */
} PlanItem;

typedef struct {
    PlanItem *items;
    int n;
    char held[32][64];                  /* upgrades that can't be done now */
    char held_why[32][240];             /* why each one is held: an errors.json line ("pkg.dependencyUninstallable …") */
    int nheld;
    uint64_t download;                  /* bytes to download */
    int64_t isize_delta;                /* KB by which what's installed changes */
    int ok;
    char err[512];
} Plan;

typedef struct {
    int recommends;                     /* also install the recommends */
    int allow_remove;                   /* may remove packages to resolve conflicts */
    int cascade;                        /* when removing, also remove what depends on it */
    int upgrade_all;                    /* upgrade everything upgradable */
    int orphans;                        /* also remove what was installed as a dependency and is no longer needed */
    const char *const *autos;           /* those installed as a dependency (/var/lib/lordos/pkg/auto) */
    int nautos;
    const char *running;                /* the kernel in use; NULL: uname. Its packages aren't orphans (resolve.c) */
    long boot_mb;                       /* free MB in /boot, for the kernels that are kept; 0: looked at there */
    const char *root;                   /* tests: where /boot and /lib/modules are; NULL: the system's */
    const char *fw_root;                /* NULL: this computer's firmware (efi32.h); the tests: a made-up one */
} PlanOpts;

/* install/remove: names (of real packages, or virtual ones for install). */
int  plan_make(const Idx *x, const Status *st, const char *const *install, int ni,
               const char *const *remove, int nr, const PlanOpts *o, Plan *out);
void plan_free(Plan *p);

/* A .deb file from outside the sources goes to dpkg without the resolver seeing what it conflicts with, and dpkg would
 * remove the installed package in its favour. On a 64-bit computer with a 32-bit EFI (fw_root as in PlanOpts): does the
 * file clash with the installed grub-efi-ia32, in either direction? 0 on every other computer, and for that package's own
 * file. provides, conflicts and breaks: the file's fields, or NULL. */
int  plan_file_hits_ia32_boot(const Status *st, const char *fw_root, const char *name, const char *version,
                              const char *provides, const char *conflicts, const char *breaks);

/* What Store → Updates lists: every installed package with a newer candidate, in dpkg's order. held: Update all can't do
 * it now (#674: a lordos-themes published before the lordos it needs, for this architecture), and why says it with an
 * errors.json line. When Update all itself can't be planned nothing is marked: its own error says why. One plan of
 * everything, only when something is newer. The strings belong to st and x. 0 ok, -1 no memory. */
typedef struct {
    const StPkg *p;
    long cand;
    int held;
    char why[240];
} Upgrade;
int  upgrades_list(const Idx *x, const Status *st, Upgrade **out, int *n);

/* Order for dpkg: indexes of items (install/upgrade) in dependency order, split into
 * batches: each batch is installed with one dpkg --install (a Pre-Depends cuts the batch). group[i]
 * is the batch of the i-th one. Returns the count, or -1. */
int  plan_order(const Idx *x, const Plan *p, int *order, int *group);

/* Candidate version of a package (index record), or -1. inst: the installed one (may be NULL). */
long pkg_candidate(const Idx *x, const char *name, size_t n, const StPkg *inst);

#endif
