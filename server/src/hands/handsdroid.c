/* handsdroid.c — Hands in Android apps: package classes, the windows allowed while open, the picture check
 * (handsdroid.h) */
#include "handsdroid.h"

#include <stdio.h>
#include <string.h>

/* one row per package; a name that ends in "." covers every package under it */
static const struct { const char *pkg; int cls; } LIST[] = {
    /* Android's own screens */
    { "com.android.settings", HDR_PERSON }, { "com.android.settings.", HDR_PERSON }, { "com.android.tv.settings", HDR_PERSON },
    { "org.lineageos.lineageparts", HDR_PERSON }, { "org.lineageos.setupwizard", HDR_PERSON }, { "com.google.android.setupwizard", HDR_PERSON },
    { "com.android.provision", HDR_PERSON }, { "com.android.managedprovisioning", HDR_PERSON },
    { "com.android.systemui", HDR_PERSON }, { "com.android.systemui.", HDR_PERSON }, { "com.android.launcher3", HDR_PERSON },
    { "org.lordos.home", HDR_PERSON },
    { "com.android.permissioncontroller", HDR_PERSON }, { "com.google.android.permissioncontroller", HDR_PERSON },
    { "com.android.packageinstaller", HDR_PERSON }, { "com.google.android.packageinstaller", HDR_PERSON },
    { "com.android.intentresolver", HDR_PERSON },
    { "com.android.credentialmanager", HDR_PERSON }, { "com.android.keychain", HDR_PERSON }, { "com.android.certinstaller", HDR_PERSON },
    { "com.android.vpndialogs", HDR_PERSON }, { "com.android.companiondevicemanager", HDR_PERSON },
    { "com.android.devicelockcontroller", HDR_PERSON }, { "com.android.healthconnect.controller", HDR_PERSON },
    { "com.android.phone", HDR_PERSON }, { "com.android.server.telecom", HDR_PERSON }, { "com.android.emergency", HDR_PERSON },
    { "com.android.bluetooth", HDR_PERSON }, { "com.android.nfc", HDR_PERSON }, { "com.android.shell", HDR_PERSON },
    { "com.android.storagemanager", HDR_PERSON },
    /* Google's and microG's sign-in and services (microG takes Google's names) */
    { "com.google.android.gms", HDR_PERSON }, { "com.google.android.gms.", HDR_PERSON }, { "com.google.android.gsf", HDR_PERSON },
    { "com.google.android.gsf.login", HDR_PERSON }, { "org.microg.", HDR_PERSON }, { "app.revanced.android.gms", HDR_PERSON },
    /* command lines, remote shells, tools that run code or drive the device */
    { "com.termux", HDR_CODE }, { "com.termux.", HDR_CODE }, { "com.android.virtualization.terminal", HDR_CODE },
    { "jackpal.androidterm", HDR_CODE }, { "yarolegovich.materialterminal", HDR_CODE }, { "green_green_avk.anotherterm", HDR_CODE },
    { "com.spartacusrex.spartacuside", HDR_CODE }, { "org.connectbot", HDR_CODE }, { "com.server.auditor.ssh.client", HDR_CODE },
    { "com.sonelli.juicessh", HDR_CODE }, { "com.offsec.", HDR_CODE }, { "tech.ula", HDR_CODE }, { "ru.iiec.pydroid3", HDR_CODE },
    { "com.foxdebug.acode", HDR_CODE }, { "com.draco.ladb", HDR_CODE }, { "moe.shizuku.", HDR_CODE },
    { "net.dinglisch.android.taskerm", HDR_CODE }, { "com.llamalab.automate", HDR_CODE }, { "com.topjohnwu.magisk", HDR_CODE },
    { "me.weishu.kernelsu", HDR_CODE },
    /* stores and file managers: they install apps */
    { "com.android.vending", HDR_INSTALL }, { "org.fdroid.", HDR_INSTALL }, { "com.aurora.", HDR_INSTALL }, { "com.looker.droidify", HDR_INSTALL },
    { "com.machiav3lli.fdroid", HDR_INSTALL }, { "dev.imranr.", HDR_INSTALL }, { "app.accrescent.client", HDR_INSTALL },
    { "app.grapheneos.apps", HDR_INSTALL }, { "com.apkmirror.", HDR_INSTALL }, { "com.apkpure.", HDR_INSTALL }, { "com.uptodown", HDR_INSTALL },
    { "com.uptodown.", HDR_INSTALL }, { "cm.aptoide.pt", HDR_INSTALL }, { "com.amazon.venezia", HDR_INSTALL }, { "com.huawei.appmarket", HDR_INSTALL },
    { "io.github.muntashirakon.appmanager", HDR_INSTALL }, { "com.android.documentsui", HDR_INSTALL },
    { "com.google.android.documentsui", HDR_INSTALL }, { "com.google.android.apps.nbu.files", HDR_INSTALL }, { "me.zhanghai.android.files", HDR_INSTALL },
    { "com.ghisler.android.totalcommander", HDR_INSTALL }, { "pl.solidexplorer2", HDR_INSTALL }, { "com.mixplorer", HDR_INSTALL },
    { "com.mixplorer.", HDR_INSTALL }, { "com.lonelycatgames.xplore", HDR_INSTALL }, { "com.amaze.filemanager", HDR_INSTALL },
    { "com.simplemobiletools.filemanager", HDR_INSTALL }, { "com.simplemobiletools.filemanager.", HDR_INSTALL },
    { "org.fossify.filemanager", HDR_INSTALL }, { "com.cxinventor.file.explorer", HDR_INSTALL },
};

int hdr_pkg_ok(const char *p) {
    size_t n = p ? strlen(p) : 0;
    if (n < 3 || n > HDR_PKG_MAX) return 0;
    int dots = 0, start = 1;
    for (size_t i = 0; i < n; i++) {
        char c = p[i];
        int al = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (c == '.') { if (start) return 0; dots++; start = 1; continue; }
        if (start ? !al : !(al || c == '_' || (c >= '0' && c <= '9'))) return 0;
        start = 0;
    }
    return dots > 0 && !start;
}

int hdr_class(const char *pkg) {
    if (!hdr_pkg_ok(pkg)) return HDR_PERSON;                    /* not a package's name: nobody's app */
    char low[HDR_PKG_MAX + 1];
    size_t n = strlen(pkg);
    for (size_t i = 0; i <= n; i++) low[i] = (char)(pkg[i] >= 'A' && pkg[i] <= 'Z' ? pkg[i] + 32 : pkg[i]);
    for (size_t i = 0; i < sizeof LIST / sizeof LIST[0]; i++) {
        size_t l = strlen(LIST[i].pkg);
        if (LIST[i].pkg[l - 1] == '.' ? !strncmp(low, LIST[i].pkg, l) : !strcmp(low, LIST[i].pkg)) return LIST[i].cls;
    }
    return HDR_APP;
}

void hdr_clear(HdrTable *t) { memset(t, 0, sizeof *t); }
void hdr_drop_conn(HdrTable *t, unsigned conn) {
    for (int i = 0; i < HDR_OPEN; i++) if (t->o[i].on && t->o[i].conn == conn) memset(&t->o[i], 0, sizeof t->o[i]);
}
int hdr_put(HdrTable *t, unsigned conn, const char *pkg, int win, int yes, int ask, double now) {
    if (!conn || win <= 0 || !hdr_pkg_ok(pkg)) return -1;
    HdrOpen *e = NULL;
    for (int i = 0; i < HDR_OPEN && !e; i++) if (t->o[i].on && t->o[i].conn == conn && t->o[i].win == win) e = &t->o[i];
    for (int i = 0; i < HDR_OPEN && !e; i++) if (!t->o[i].on || (t->o[i].no && now >= t->o[i].until)) e = &t->o[i];
    if (!e) {
        /* full: the oldest goes (its window asks again) */
        memmove(&t->o[0], &t->o[1], sizeof t->o[0] * (HDR_OPEN - 1));
        e = &t->o[HDR_OPEN - 1];
    }
    memset(e, 0, sizeof *e);
    e->on = 1;
    e->no = !yes;
    e->ask = !!ask;
    e->win = win;
    e->conn = conn;
    e->until = now + HDR_REFUSED_MS;
    snprintf(e->pkg, sizeof e->pkg, "%s", pkg);
    return 0;
}
int hdr_find(const HdrTable *t, unsigned conn, const char *pkg, int win, int *ask, double now) {
    if (!conn || win <= 0 || !pkg) return 0;
    for (int i = 0; i < HDR_OPEN; i++) {
        const HdrOpen *e = &t->o[i];
        if (!e->on || e->conn != conn || e->win != win || strcmp(e->pkg, pkg)) continue;
        if (e->no) return now < e->until ? -1 : 0;
        if (ask) *ask = e->ask;
        return 1;
    }
    return 0;
}

/* The bounds were measured on real Android windows (docs/HANDS.md "Android apps"): a blinking caret and a changed digit
 * of a clock pass; a label that became another, a dialog, a sheet or a button that came up do not */
int hdr_same_picture(const uint8_t *a, const uint8_t *b, int w, int h, double cx, double cy, double r) {
    if (!a || !b || w < 1 || h < 1) return 0;
    int x0 = 0, y0 = 0, x1 = w, y1 = h, tile = HDR_TILE_ALL;
    if (r > 0) {
        if (!(cx > -1e6 && cx < 1e6 && cy > -1e6 && cy < 1e6)) return 0;
        x0 = (int)(cx - r); x1 = (int)(cx + r) + 1; y0 = (int)(cy - r); y1 = (int)(cy + r) + 1;
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 > w) x1 = w;
        if (y1 > h) y1 = h;
        if (x0 >= x1 || y0 >= y1) return 0;
        tile = HDR_TILE_POINT;
    }
    long n = (long)(x1 - x0) * (y1 - y0), diff = 0;
    for (int ty = y0; ty < y1; ty += tile)
        for (int tx = x0; tx < x1; tx += tile) {
            int in = 0, ch = 0;
            for (int y = ty; y < y1 && y < ty + tile; y++)
                for (int x = tx; x < x1 && x < tx + tile; x++, in++) {
                    const uint8_t *p = a + ((size_t)y * (size_t)w + (size_t)x) * 3, *q = b + ((size_t)y * (size_t)w + (size_t)x) * 3;
                    for (int c = 0; c < 3; c++) if (p[c] > q[c] + 24 || q[c] > p[c] + 24) { ch++; break; }
                }
            if (ch * 2 > in && in * 4 >= tile * tile) return 0;                          /* a small solid thing that came or went */
            diff += ch;
        }
    return diff * (r > 0 ? HDR_PART_POINT : HDR_PART_ALL) <= n;
}
