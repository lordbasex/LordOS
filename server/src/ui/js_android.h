/* js_android.h — lord.android: files from LordOS to Android apps (js_android.c, droid/droidshare.h). */
#ifndef LORD_JS_ANDROID_H
#define LORD_JS_ANDROID_H
#include "quickjs.h"
void js_android_register(JSContext *c, JSValue lord);
#endif
