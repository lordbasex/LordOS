// vaultopen.js — a .kdbx opened from outside Passwords (docs/PASSWORDS-VAULTS.md 11, V7): a double click, Open With, xdg-open.
// lord-server says what the file is (lord.vault.offer, the shell's only) and Passwords asks the person; nothing is added here, and
// Passwords is never given the path. Refused to an AI agent's input: then nothing opens.
import { wm } from './windows.js';

export const isVaultFile = (name) => /\.kdbx?$/i.test(String(name || ''));
export function openVaultFile(path) {
  if (typeof lord === 'undefined' || typeof lord.vault?.offer !== 'function') return false;
  let offer;
  try { offer = lord.vault.offer(String(path)); } catch (e) { return false; }
  return wm.open('passwords', { args: { offer: { ...offer, nonce: Date.now() } } });
}
