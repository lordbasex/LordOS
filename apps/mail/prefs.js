// prefs.js — Mail's own view file (prefsmodel.js has the rules). Isolated, Mail keeps it in its data folder
// (~/.local/share/lordos/appdata/mail/prefs.json, lord.fs, the only folder it may write); run inside the theme's process
// (a test scene, or when the app host is missing) it lives in the session's settings under `mailView` instead. Display
// choices only: no security meaning, nothing another program reads.
import { createStore, useStore, isolatedPim, settings } from '@lordos/sdk';
import { normalizePrefs, setPref, setDue, setSize } from './prefsmodel.js';

const FILE = 'prefs.json';

function read() {
  try {
    if (isolatedPim()) return normalizePrefs(JSON.parse(lord.fs.read(FILE)));
    return normalizePrefs(settings.get().mailView);
  } catch (e) { return normalizePrefs(null); }
}

export const mailPrefs = createStore(read());

let timer = 0;
mailPrefs.subscribe(() => {
  clearTimeout(timer);
  timer = setTimeout(() => {
    const p = mailPrefs.get();
    try {
      if (isolatedPim()) lord.fs.write(FILE, JSON.stringify(p, null, 1));
      else settings.set((s) => ({ ...s, mailView: p }));
    } catch (e) { /* the disk is full or read-only: the choice lasts this session */ }
  }, 400);
});

export const useMailPrefs = () => useStore(mailPrefs);
export const setMailPref = (key, value) => mailPrefs.set((p) => setPref(p, key, value));
export const setMailDue = (key, ms) => mailPrefs.set((p) => setDue(p, key, ms));
export const setMailSize = (kind, cls, v) => mailPrefs.set((p) => setSize(p, kind, cls, v));
