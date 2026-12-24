// pre.js — goes before the theme bundle in tests/app_scene_headless.sh passwords_lostkey_scene (a test tool, never
// shipped): a made-up vault (no lord-vault, nothing of the person's), and which text each node shows.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; if (typeof real !== 'function') return; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  globalThis.__appScene = { texts, parent };
  if (lord.apps) lord.apps.launchPackage = () => false;      // Passwords in this process, over the made-up vault
  const DAY = 86400, now = Math.floor(Date.now() / 1000);
  const key = (id, name, kind, lost, fp) => ({ id, cat: 'mailkeys', title: `${name} — ${kind === 'smime' ? 'S/MIME' : 'OpenPGP'}`, sub: `${name.toLowerCase().split(' ')[0]}@example.test`, modified: now, created: now, ...(lost ? { keyLost: true } : {}),
    x: { mk: { kind, id: fp, email: `${name.toLowerCase().split(' ')[0]}@example.test`, created: now - 40 * DAY, expires: now + 325 * DAY, revoked: false } },
    f: [{ k: 'account', t: 'email', v: `${name.toLowerCase().split(' ')[0]}@example.test` }, { k: 'mk_kind', t: 'text', v: kind === 'smime' ? 'S/MIME' : 'OpenPGP' }, { k: 'mk_fingerprint', t: 'text', v: fp },
      { k: 'public_key', t: 'multiline', v: 'PUBLIC' }, { k: 'private_key', t: 'hidden', has: !lost }] });
  const all = [key('00000000000000000000000000000001', 'Ana Demo', 'pgp', true, '7A3F 91C2 0B44 5D1E 9F60  1C2D 3E4F 5A6B 7C8D 9E0F'), key('00000000000000000000000000000002', 'Ana Demo', 'smime', true, 'B1C2D3E4F5061728394A5B6C7D8E9F00'),
    key('00000000000000000000000000000003', 'Trabajo Demo', 'pgp', false, '10B2 33C4 55D6 77E8 99FA  0A1B 2C3D 4E5F 6071 8293')];
  const out = [];
  const answer = (op, q) => op === 'status' ? { ok: true, main: { exists: true, unlocked: true, count: all.length, slots: [{ id: '1', type: 'password' }] }, login: { exists: true, unlocked: true, slots: [] } }
    : op === 'list' ? { ok: true, meta: {}, cats: [], tags: [], entries: q.v === 'login' ? [] : all.map(({ f, x, ...e }) => e) }
    : op === 'get' ? { ok: true, entry: all.find((e) => e.id === q.id) } : op === 'report' ? { ok: true, weak: [], reused: [], old: [] } : { ok: true };
  let id = 0;
  const vault = { available: () => true, request: (j) => { const q = JSON.parse(j); out.push({ id: ++id, kind: 'rep', data: answer(q.op, q) }); return id; },
    poll: () => (out.length ? JSON.stringify(out.splice(0)) : null), pending: () => out.length, lock: () => {}, fidoDevices: () => [], fidoAttach: () => ({ ok: false }), promptDone: () => {} };
  try { Object.defineProperty(lord, 'vault', { value: vault, configurable: true, writable: true }); } catch (e) { lord.vault = vault; }
})();
