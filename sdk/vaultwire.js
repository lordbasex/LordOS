// vaultwire.js — who each answer of lord.vault.poll is for (vault.js). Pure: server/tests/vaultwire_test.mjs.
// Each of the person's open vaults has a process of its own, and one of them may be reading a file made to do harm: what it says
// is only about its own vault. C puts the vault's number on each message (server/src/ui/vaultch.c), and here an answer is taken only
// from the vault that was asked.
export function createWire(log = () => {}) {
  const waiting = new Map();        // id → { resolve, reject, vault }
  const listeners = new Set();
  const fail = (w, code, data) => w.reject(Object.assign(new Error(code), { code, data }));
  const tell = (ev, vault) => { for (const fn of listeners) { try { fn(ev, vault); } catch (e) { log(`vault: ${e.message}`); } } };
  const one = (m) => {
    const vault = m.vault || 0, d = m.data || {};
    if (m.kind === 'vaults') { tell({ ev: 'vaults', list: d }, 0); return; }       // lord-server's word, never a vault's
    if (m.kind === 'key') { tell({ ev: 'key' }, 0); return; }                       // a security key came or went: lord-server's word too
    if (m.kind === 'came') { tell({ ev: 'came', place: d }, 0); return; }            // a vault brought from an account, or why not
    if (m.kind === 'evt') {
      if (d.ev === 'vaults' || d.ev === 'key' || d.ev === 'came') return;
      tell(d, vault);
      if (d.ev === 'crash') for (const [id, w] of [...waiting]) if (w.vault === vault) { waiting.delete(id); fail(w, 'crash'); }
      return;
    }
    const w = m.kind === 'rep' ? waiting.get(m.id) : null;
    if (!w || w.vault !== vault) return;
    waiting.delete(m.id);
    if (d.error) fail(w, String(d.error), d); else w.resolve(d);
  };
  return {
    listeners,
    wait: (id, vault = 0) => new Promise((resolve, reject) => waiting.set(id, { resolve, reject, vault })),
    take: (list) => { for (const m of Array.isArray(list) ? list : []) if (m && typeof m === 'object') one(m); },
    busy: () => waiting.size > 0,
  };
}
