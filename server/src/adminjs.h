/* adminjs.h — the admin actions lord.admin.request (ui/js_sys.c) never sends for JavaScript (nothing of ours, for the
 * tests). */
#ifndef LORD_ADMINJS_H
#define LORD_ADMINJS_H

#include <string.h>

/* The actions lord.admin.request never sends for JavaScript (1 = refused): user-verify (only lord.hands.confirmPassword,
 * js_hands.c) and the Store's android-app-install / android-app-remove (only the Store's own jobs, droidstore/asjobs.c
 * through js_androidstore.c, after the APK was checked against the signed index and a real person clicked); android-adb
 * (only lord.android.adbOn / adbOff, js_droidsys.c: the password comes from a secret field, never from JavaScript); and every
 * action of a safe, by how its name begins, so that a new one can't be forgotten here (only lord-server's own code, safe/: the key's pipe, and the
 * file lord-vault read) */
static inline int admin_js_refused(const char *action) {
    static const char *const no[] = { "user-verify", "android-app-install", "android-app-remove", "android-adb", NULL };
    if (action[0] == 's' && action[1] == 'a' && action[2] == 'f' && action[3] == 'e' && action[4] == '-') return 1;
    for (int i = 0; no[i]; i++) {
        const char *a = action, *b = no[i];
        while (*a && *a == *b) { a++; b++; }
        if (*a == *b) return 1;
    }
    return 0;
}

/* The same by what it is asked for: "the whole screen without asking" of share-grant is lord.perms.set's alone (js_sec.c),
 * which knows whose click it is. */
static inline int admin_js_refused_arg(const char *action, const char *arg) { return !strcmp(action, "share-grant") && strstr(arg, "screen-whole") != NULL; }

#endif
