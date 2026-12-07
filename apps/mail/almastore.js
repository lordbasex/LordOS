// almastore.js — Alma in Mail's own file (almamodel.js normalizeAlma): alma.json in Mail's data folder, like prefs.json.
// Choices and the person's own-language copies of the replies Alma translated (never sent, never read by another program).
import { useStore } from '@lordos/sdk';
import { fileStore } from './store.js';
import { normalizeAlma, ownCopies, teachFocus } from './almamodel.js';
import { logActivity } from './commandmodel.js';

export const mailAlma = fileStore('alma.json', 'mailAlma', normalizeAlma);
export const useMailAlma = () => useStore(mailAlma);
export const setAlmaPref = (k, v) => mailAlma.set((x) => normalizeAlma({ ...x, [k]: v }));
export const keepOwnCopy = (id, entry) => mailAlma.set((x) => ({ ...x, own: ownCopies(x.own, id, entry) }));
export const teachFocused = (email, focused) => mailAlma.set((x) => teachFocus(x, email, focused));
export const addActivity = (entry) => mailAlma.set((x) => ({ ...x, activity: logActivity(x.activity, entry) }));
export const markUndone = (at) => mailAlma.set((x) => ({ ...x, activity: (x.activity || []).map((e) => (e.at === at ? { ...e, undone: true } : e)) }));
