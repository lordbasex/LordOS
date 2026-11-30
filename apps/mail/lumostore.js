// lumostore.js — Lumo in Mail's own file (lumomodel.js normalizeLumo): lumo.json in Mail's data folder, like prefs.json.
// Choices and the person's own-language copies of the replies Lumo translated (never sent, never read by another program).
import { useStore } from '@lordos/sdk';
import { fileStore } from './store.js';
import { normalizeLumo, ownCopies, teachFocus } from './lumomodel.js';
import { logActivity } from './commandmodel.js';

export const mailLumo = fileStore('lumo.json', 'mailLumo', normalizeLumo);
export const useMailLumo = () => useStore(mailLumo);
export const setLumoPref = (k, v) => mailLumo.set((x) => normalizeLumo({ ...x, [k]: v }));
export const keepOwnCopy = (id, entry) => mailLumo.set((x) => ({ ...x, own: ownCopies(x.own, id, entry) }));
export const teachFocused = (email, focused) => mailLumo.set((x) => teachFocus(x, email, focused));
export const addActivity = (entry) => mailLumo.set((x) => ({ ...x, activity: logActivity(x.activity, entry) }));
export const markUndone = (at) => mailLumo.set((x) => ({ ...x, activity: (x.activity || []).map((e) => (e.at === at ? { ...e, undone: true } : e)) }));
