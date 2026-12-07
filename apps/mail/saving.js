// saving.js — the one way Mail's Settings window saves the accounts file (savemodel.js has the logic). A save that
// lord-server refuses (an AI agent's input, hands.refused) or that fails is said in the window's status line
// (Settings.jsx SaveNotice) and answers false, so a form keeps what was typed and a switch stays where it was.
import { createStore, mailConfig, mailAccounts, errorText } from '@lordos/sdk';
import { trySave, isRefused } from './savemodel.js';

// { text, refused }: what the last save said, '' after one that went well
export const saveNotice = createStore({ text: '', refused: false });
export const clearSaveNotice = () => saveNotice.set({ text: '', refused: false });
const report = (e) => saveNotice.set(e ? { text: errorText(e) || String(e.code || e.message || e), refused: isRefused(e) } : { text: '', refused: false });

export const saved = (fn) => trySave(fn, report);
// fn: the file as it is → the file to save
export const saveCfg = (fn) => saved(() => mailConfig.save(fn(mailConfig.get())));
export const updateAccount = (id, patch) => saved(() => mailAccounts.update(id, patch));
