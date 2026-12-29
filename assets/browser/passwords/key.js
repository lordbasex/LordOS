// key.js — this browser's key: what tells LordOS that the person allowed it (docs/PASSWORDS-BROWSER.md, "Allowing a browser").
// It is the only thing the extension keeps, in the extension's own database, which no page and no content script can open (the
// browser's storage for extensions, by default, can be read from the content scripts). It is not a password: LordOS gives
// nothing for it alone.
const open = () => new Promise((ok, no) => {
  const r = indexedDB.open('lordos', 1);
  r.onupgradeneeded = () => r.result.createObjectStore('own');
  r.onsuccess = () => ok(r.result);
  r.onerror = () => no(r.error);
});
async function use(mode, what) {
  const db = await open();
  try {
    return await new Promise((ok, no) => {
      const t = db.transaction('own', mode);
      const r = what(t.objectStore('own'));
      t.oncomplete = () => ok(r.result);
      t.onerror = t.onabort = () => no(t.error);
    });
  } finally { db.close(); }
}

const isKey = (k) => typeof k === 'string' && /^[0-9a-f]{64}$/.test(k);
export async function getKey() { try { const k = await use('readonly', (s) => s.get('key')); return isKey(k) ? k : null; } catch { return null; } }
export async function setKey(k) { if (!isKey(k)) throw new Error('key'); await use('readwrite', (s) => s.put(k, 'key')); }
