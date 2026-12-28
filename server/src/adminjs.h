/* adminjs.h — the admin actions lord.admin.request (ui/js_sys.c) never sends for JavaScript (no other dependency, for the
 * tests). */
#ifndef LORD_ADMINJS_H
#define LORD_ADMINJS_H

/* The actions lord.admin.request never sends for JavaScript (1 = refused): user-verify (only lord.hands.confirmPassword,
 * js_hands.c) and the Store's android-app-install / android-app-remove (only the Store's own jobs, droidstore/asjobs.c
 * through js_androidstore.c, after the APK was checked against the signed index and a real person clicked); android-adb
 * (only lord.android.adbOn / adbOff, js_droidsys.c: the password comes from a secret field, never from JavaScript);
 * safe-open, safe-close, safe-freeze and safe-thaw (only lord-server's own code, safe/safe.c: the key's pipe, and the file
 * lord-vault read) */
static inline int admin_js_refused(const char *action) {
    static const char *const no[] = { "user-verify", "android-app-install", "android-app-remove", "android-adb", "safe-open", "safe-close", "safe-freeze", "safe-thaw", NULL };
    for (int i = 0; no[i]; i++) {
        const char *a = action, *b = no[i];
        while (*a && *a == *b) { a++; b++; }
        if (*a == *b) return 1;
    }
    return 0;
}

#endif
