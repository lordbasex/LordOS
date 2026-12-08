// androidlook.js — the desktop's look as Android should follow it (decision B, 2026-12-08): dark or light and the accent
// colour, set by the theme when it tells Linux apps (sdk/theme.js syncPortal) and read by sdk/androidsys.js, which sends
// them with the language, region and time zone to the person's running Android (lord.android.applySettings).
import { createStore } from './store.js';

export const androidLook = createStore({ dark: true, accent: '' });

export function setAndroidLook(dark, accent) {
  const a = /^#[0-9a-f]{6}$/i.test(accent || '') ? accent.slice(1).toLowerCase() : '';
  const cur = androidLook.get();
  if (cur.dark !== !!dark || cur.accent !== a) androidLook.set({ dark: !!dark, accent: a });
}
