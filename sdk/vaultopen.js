// vaultopen.js — a .kdbx opened from outside Passwords (docs/PASSWORDS-VAULTS.md 11, V7): a double click, Open With, xdg-open.
// lord-server says what the file is (lord.vault.offer, the shell's only) and Passwords asks the person; nothing is added here, and
// Passwords is never given the path. Refused to an AI agent's input: then nothing opens.
import { wm } from './windows.js';

export const isVaultFile = (name) => /\.kdbx?$/i.test(String(name || ''));
const recent = [];                             // the last ones: two opened at once, or while Passwords starts, all reach it (api.js tells them apart)
let seq = 0;
export function openVaultFile(path) {
  if (typeof lord === 'undefined' || typeof lord.vault?.offer !== 'function') return false;
  let offer;
  try { offer = lord.vault.offer(String(path)); } catch (e) { return false; }
  const now = Date.now();
  recent.push({ at: now, offer: { ...offer, nonce: `${now}-${++seq}` } });
  while (recent.length > 5 || now - recent[0].at > 30000) recent.shift();
  return wm.open('passwords', { args: { offers: recent.map((r) => r.offer) } });
}
