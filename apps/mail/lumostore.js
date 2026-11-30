// lumostore.js — Lumo in Mail's own file (lumomodel.js normalizeLumo): lumo.json in Mail's data folder, like prefs.json.
// Choices and the person's own-language copies of the replies Lumo translated (never sent, never read by another program).
import { useStore } from '@lordos/sdk';
import { fileStore } from './store.js';
import { normalizeLumo, ownCopies } from './lumomodel.js';

export const mailLumo = fileStore('lumo.json', 'mailLumo', normalizeLumo);
export const useMailLumo = () => useStore(mailLumo);
export const setLumoPref = (k, v) => mailLumo.set((x) => normalizeLumo({ ...x, [k]: v }));
export const keepOwnCopy = (id, entry) => mailLumo.set((x) => ({ ...x, own: ownCopies(x.own, id, entry) }));
