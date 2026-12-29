// pre.js — goes before the theme bundle in tests/app_scene_headless.sh passwords_browserext_scene (a test tool, never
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
  const now = Math.floor(Date.now() / 1000), DAY = 86400;
  const V = globalThis.__fakeVault = { reqs: [], main: null, answers: {} };       // driver.js sets what the vault says
  const E = (id, title, sub, cat, extra) => ({ id, title, sub, cat, modified: now, created: now, ...extra });
  V.items = [E('00000000000000000000000000000001', 'Banco Demo', 'ana', 'finance', { fav: true }), E('00000000000000000000000000000002', 'Correo de trabajo', 'ana@example.test', 'email', { totp: true }),
    E('00000000000000000000000000000003', 'Tienda Demo', 'ana@example.test', 'internet'), E('00000000000000000000000000000004', 'Wi-Fi de casa', 'CasaDemo', 'wifi')];
  const full = (e) => ({ ...e, pwch: now - 20 * DAY, f: [{ k: 'username', t: 'text', v: e.sub }, { k: 'password', t: 'hidden', has: true }, { k: 'url', t: 'url', v: 'https://demo.example' }], tags: [], att: [],
    hist: [{ t: now - DAY, title: e.title, f: [{ k: 'username', t: 'text', v: 'ana.nueva@example.test' }, { k: 'password', t: 'hidden', has: true }, { k: 'url', t: 'url', v: 'https://demo.example' }] }] });
  const out = [];
  const answer = (op, q) => op in V.answers ? (typeof V.answers[op] === 'function' ? V.answers[op](q) : V.answers[op])
    : op === 'status' ? { ok: true, main: V.main, login: { exists: true, unlocked: true, slots: [] } }
    : op === 'list' ? { ok: true, meta: { kdbxOffer: 0 }, cats: [], tags: [], entries: q.v === 'login' ? [] : V.items }
    : op === 'get' ? { ok: true, entry: full(V.items.find((e) => e.id === q.id)) } : op === 'report' ? { ok: true, weak: [], reused: [], old: [] } : { ok: true };
  let id = 0, token = 40;
  const place = (kind, a, b) => (V.placeError ? { error: V.placeError } : kind === 'suggested' ? { token: ++token, folder: `~/${a}`, name: b, removable: false, fat: false } : { token: ++token, folder: 'PENDRIVE/claves', name: a || 'mis-claves.kdbx', removable: true, fat: true });
  const vault = { appMode: true, place, available: () => true, request: (j) => { const q = JSON.parse(j); V.reqs.push(q); const d = answer(q.op, q); ++id; if (d) out.push({ id, kind: 'rep', data: d }); else V.held = id; return id; },
    event: (e) => out.push({ id: 0, kind: 'evt', data: e }), poll: () => (out.length ? JSON.stringify(out.splice(0)) : null), pending: () => out.length, lock: () => {}, fidoDevices: () => [], fidoAttach: () => ({ ok: true, name: 'Llave Demo' }), promptDone: () => {} };
  vault.answer = (d) => out.push({ id: V.held, kind: 'rep', data: d });
  // LordOS's extension in the browsers, as sec/brokerext.c says it: the rows, and what was asked
  V.ext = { asked: [], rows: [], next: null };
  vault.browserExt = (id, on) => {
    if (!id) return { rows: V.ext.rows.map((x) => ({ ...x })) };
    V.ext.asked.push(`${id} ${on ? 'on' : 'off'}`);
    const bad = V.ext.next; V.ext.next = null;
    if (bad) return bad;
    V.ext.rows.find((x) => x.id === id).state = on ? 'on' : 'off';
    return { ok: true };
  };
  // the browsers linked, as sec/brokervaults.c says them: what they are called, and which program each is
  V.links = []; V.badLinks = false;
  vault.vaults = (verb, ...a) => {
    if (verb === 'list') return { max: 16, save: 0, vaults: [{ no: 0, title: 'Home', color: '#0a84ff', icon: 'person', file: 'Passwords.kdbx', folder: '~/Passwords', open: true }] };
    if (V.badLinks && ['links', 'unlink'].includes(verb)) return { error: 'unreadable' };
    if (verb === 'links') return { links: V.links.map((l) => ({ ...l })) };
    if (verb === 'unlink') { V.links = V.links.filter((l) => l.id !== a[0]); return { ok: true }; }
    return { error: 'bad-request' };
  };
  V.vault = vault;
  try { Object.defineProperty(lord, 'vault', { value: vault, configurable: true, writable: true }); } catch (e) { lord.vault = vault; }
})();
