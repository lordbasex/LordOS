// quickparts.js — the Insert group's file (quickpartsmodel.js has the rules): the saved quick parts and the emoji used
// lately. Like templates.json (store.js): isolated, ribbon-insert.json in Mail's own data folder; in a test scene, the
// session's settings under `mailRibbonInsert`. Display content only: no security meaning, nothing another program reads.
import { useStore } from '@lordos/sdk';
import { fileStore } from './store.js';
import { normalizeInsert } from './quickpartsmodel.js';

export const insertStore = fileStore('ribbon-insert.json', 'mailRibbonInsert', normalizeInsert);
export const useInsertStore = () => useStore(insertStore);
